#include "microsoftauth.h"

#include <QJsonDocument>
#include <QJsonArray>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrlQuery>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

namespace
{
constexpr auto RefreshTokenKey = "account/microsoft/refresh_token";
constexpr auto EntitlementsUrl =
    "https://api.minecraftservices.com/entitlements/mcstore";
constexpr auto ProfileUrl = "https://api.minecraftservices.com/minecraft/profile";

QString responseError(const QJsonObject &response, int statusCode)
{
    const QString description =
        response.value("error_description").toString().trimmed();
    if (!description.isEmpty())
        return description;

    const QString message = response.value("errorMessage").toString().trimmed();
    if (!message.isEmpty())
        return message;

    const QString error = response.value("error").toString().trimmed();
    if (!error.isEmpty())
        return error;

    if (statusCode > 0)
        return QString("Serwer zwrócił kod HTTP %1.").arg(statusCode);
    return "Brak odpowiedzi serwera. Sprawdź połączenie internetowe.";
}

QString xboxUserHash(const QJsonObject &response)
{
    const QJsonArray claims =
        response.value("DisplayClaims").toObject().value("xui").toArray();
    if (claims.isEmpty())
        return {};
    return claims.first().toObject().value("uhs").toString();
}

QString xboxUserId(const QJsonObject &response)
{
    const QJsonArray claims =
        response.value("DisplayClaims").toObject().value("xui").toArray();
    if (claims.isEmpty())
        return {};
    return claims.first().toObject().value("xid").toString();
}
}

MicrosoftAuth::MicrosoftAuth(QObject *parent)
    : QObject(parent)
{
    pollTimer.setSingleShot(true);
    connect(&pollTimer, &QTimer::timeout,
            this, &MicrosoftAuth::pollForMicrosoftToken);
}

bool MicrosoftAuth::isAuthenticated() const
{
    return authenticatedState;
}

QString MicrosoftAuth::playerName() const
{
    return minecraftPlayerName;
}

QString MicrosoftAuth::playerUuid() const
{
    return minecraftPlayerUuid;
}

QString MicrosoftAuth::xboxUserId() const
{
    return xboxUserIdValue;
}

QString MicrosoftAuth::minecraftAccessToken() const
{
    return minecraftToken;
}

void MicrosoftAuth::beginSignIn()
{
    if (authenticatedState) {
        emit failed("Konto Microsoft jest już zalogowane.");
        return;
    }
    ++authenticationGeneration;
    restoring = false;
    pollTimer.stop();
    requestDeviceCode();
}

void MicrosoftAuth::cancelSignIn()
{
    if (deviceCode.isEmpty())
        return;
    ++authenticationGeneration;
    pollTimer.stop();
    deviceCode.clear();
    userCode.clear();
    microsoftAccessToken.clear();
    emit signedOut();
    emit statusChanged("Logowanie Microsoft anulowane.");
}

void MicrosoftAuth::restoreSession()
{
    if (authenticatedState)
        return;

    const QString token = savedRefreshToken();
    if (token.isEmpty()) {
        emit signedOut();
        return;
    }

    ++authenticationGeneration;
    restoring = true;
    emit statusChanged("Odnawianie sesji Microsoft...");
    exchangeRefreshToken(token);
}

void MicrosoftAuth::signOut()
{
    ++authenticationGeneration;
    pollTimer.stop();
    deviceCode.clear();
    userCode.clear();
    microsoftAccessToken.clear();
    refreshToken.clear();
    xblToken.clear();
    xstsToken.clear();
    xboxUserHash.clear();
    xboxUserIdValue.clear();
    minecraftToken.clear();
    minecraftPlayerName.clear();
    minecraftPlayerUuid.clear();
    authenticatedState = false;
    restoring = false;
    clearSavedRefreshToken();
    emit signedOut();
    emit statusChanged("Wylogowano z konta Microsoft.");
}

void MicrosoftAuth::requestDeviceCode()
{
    emit statusChanged("Łączenie z serwerem logowania Microsoft...");
    postForm(QUrl(QString::fromLatin1(OAuthBase) + "devicecode"),
             {{"client_id", QString::fromLatin1(ClientId)},
              {"scope", QString::fromLatin1(OAuthScope)}},
             [this](const QJsonObject &response, int statusCode) {
        deviceCode = response.value("device_code").toString();
        userCode = response.value("user_code").toString();
        const QString verificationUrl =
            response.value("verification_uri").toString();
        const int expiresIn = response.value("expires_in").toInt();
        pollIntervalSeconds =
            qMax(1, response.value("interval").toInt(5));

        if (statusCode < 200 || statusCode >= 300 || deviceCode.isEmpty() ||
            userCode.isEmpty() || !QUrl(verificationUrl).isValid() ||
            expiresIn <= 0) {
            failAuthentication(
                "Nie udało się rozpocząć logowania Microsoft. " +
                responseError(response, statusCode));
            return;
        }

        remainingDeviceCodeSeconds = expiresIn;
        emit statusChanged(
            "Otwórz stronę Microsoft i wpisz wyświetlony kod logowania.");
        pollTimer.start(pollIntervalSeconds * 1000);
        emit deviceCodeReady(verificationUrl, userCode);
    });
}

void MicrosoftAuth::pollForMicrosoftToken()
{
    if (deviceCode.isEmpty())
        return;
    if (remainingDeviceCodeSeconds <= 0) {
        failAuthentication(
            "Kod logowania wygasł. Rozpocznij logowanie ponownie.");
        return;
    }
    remainingDeviceCodeSeconds -= pollIntervalSeconds;

    postForm(QUrl(QString::fromLatin1(OAuthBase) + "token"),
             {{"grant_type", "urn:ietf:params:oauth:grant-type:device_code"},
              {"client_id", QString::fromLatin1(ClientId)},
              {"device_code", deviceCode}},
             [this](const QJsonObject &response, int statusCode) {
        if (statusCode >= 200 && statusCode < 300 &&
            !response.value("access_token").toString().isEmpty()) {
            deviceCode.clear();
            finishOAuthToken(response);
            return;
        }

        const QString error = response.value("error").toString();
        if (error == "authorization_pending") {
            pollTimer.start(pollIntervalSeconds * 1000);
            return;
        }
        if (error == "slow_down") {
            pollIntervalSeconds += 5;
            pollTimer.start(pollIntervalSeconds * 1000);
            return;
        }
        if (error == "authorization_declined" || error == "access_denied") {
            failAuthentication("Logowanie Microsoft zostało anulowane.");
            return;
        }
        if (error == "expired_token") {
            failAuthentication(
                "Kod logowania wygasł. Rozpocznij logowanie ponownie.");
            return;
        }

        failAuthentication("Nie udało się zalogować do Microsoft: " +
                           responseError(response, statusCode));
    });
}

void MicrosoftAuth::exchangeRefreshToken(const QString &token)
{
    postForm(QUrl(QString::fromLatin1(OAuthBase) + "token"),
             {{"client_id", QString::fromLatin1(ClientId)},
              {"grant_type", "refresh_token"},
              {"refresh_token", token},
              {"scope", QString::fromLatin1(OAuthScope)}},
             [this](const QJsonObject &response, int statusCode) {
        if (statusCode < 200 || statusCode >= 300 ||
            response.value("access_token").toString().isEmpty()) {
            if (restoring) {
                clearSavedRefreshToken();
                restoring = false;
                emit signedOut();
                emit statusChanged(
                    "Zapisana sesja Microsoft wygasła. Zaloguj się ponownie.");
                return;
            }
            failAuthentication("Nie udało się odnowić sesji Microsoft: " +
                               responseError(response, statusCode));
            return;
        }
        finishOAuthToken(response);
    });
}

void MicrosoftAuth::finishOAuthToken(const QJsonObject &response)
{
    microsoftAccessToken = response.value("access_token").toString();
    const QString newRefreshToken = response.value("refresh_token").toString();
    if (!newRefreshToken.isEmpty()) {
        refreshToken = newRefreshToken;
#ifdef Q_OS_WIN
        if (!saveRefreshToken(refreshToken)) {
            failAuthentication(
                "Nie można bezpiecznie zapisać sesji Microsoft. "
                "Sprawdź uprawnienia do folderu danych Minlaucher.");
            return;
        }
#endif
    }
    if (microsoftAccessToken.isEmpty()) {
        failAuthentication("Microsoft nie zwrócił tokenu dostępu.");
        return;
    }

    emit statusChanged("Uwierzytelnianie konta Xbox...");
    authenticateWithXboxLive();
}

void MicrosoftAuth::authenticateWithXboxLive()
{
    const QJsonObject body{
        {"Properties",
         QJsonObject{{"AuthMethod", "RPS"},
                     {"SiteName", "user.auth.xboxlive.com"},
                     {"RpsTicket", "d=" + microsoftAccessToken}}},
        {"RelyingParty", "http://auth.xboxlive.com"},
        {"TokenType", "JWT"}
    };
    postJson(QUrl("https://user.auth.xboxlive.com/user/authenticate"),
             body, [this](const QJsonObject &response, int statusCode) {
        xblToken = response.value("Token").toString();
        xboxUserHash = ::xboxUserHash(response);
        xboxUserIdValue = ::xboxUserId(response);
        if (statusCode < 200 || statusCode >= 300 || xblToken.isEmpty() ||
            xboxUserHash.isEmpty()) {
            failAuthentication(
                "Logowanie Xbox Live nie powiodło się: " +
                responseError(response, statusCode));
            return;
        }
        authorizeWithXsts();
    });
}

void MicrosoftAuth::authorizeWithXsts()
{
    emit statusChanged("Weryfikowanie konta Xbox...");
    const QJsonObject body{
        {"Properties", QJsonObject{{"SandboxId", "RETAIL"},
                                   {"UserTokens", QJsonArray{xblToken}}}},
        {"RelyingParty", "rp://api.minecraftservices.com/"},
        {"TokenType", "JWT"}
    };
    postJson(QUrl("https://xsts.auth.xboxlive.com/xsts/authorize"),
             body, [this](const QJsonObject &response, int statusCode) {
        xstsToken = response.value("Token").toString();
        xboxUserHash = ::xboxUserHash(response);
        xboxUserIdValue = ::xboxUserId(response);
        if (statusCode < 200 || statusCode >= 300 || xstsToken.isEmpty() ||
            xboxUserHash.isEmpty()) {
            const int xerr =
                response.value("XErr").toVariant().toULongLong();
            QString reason = responseError(response, statusCode);
            if (xerr == 2148916233ULL)
                reason = "Konto Microsoft nie ma profilu Xbox. "
                         "Utwórz profil Xbox i spróbuj ponownie.";
            else if (xerr == 2148916238ULL)
                reason = "Konto Xbox jest zablokowane z powodu ograniczeń "
                         "wiekowych lub kontroli rodzicielskiej.";
            failAuthentication("Weryfikacja Xbox nie powiodła się: " + reason);
            return;
        }
        authenticateWithMinecraft();
    });
}

void MicrosoftAuth::authenticateWithMinecraft()
{
    emit statusChanged("Łączenie konta Xbox z Minecraft...");
    const QJsonObject body{
        {"identityToken", "XBL3.0 x=" + xboxUserHash + ";" + xstsToken}
    };
    postJson(QUrl("https://api.minecraftservices.com/authentication/login_with_xbox"),
             body, [this](const QJsonObject &response, int statusCode) {
        minecraftToken = response.value("access_token").toString();
        if (statusCode < 200 || statusCode >= 300 ||
            minecraftToken.isEmpty()) {
            const QString error =
                response.value("errorMessage").toString();
            if (error.contains("Invalid app registration",
                               Qt::CaseInsensitive)) {
                failAuthentication(
                    "Minecraft Services odrzuciło rejestrację aplikacji "
                    "Minlaucher. Nowe aplikacje korzystające z Java Edition "
                    "Game Service API muszą zostać ręcznie zatwierdzone "
                    "przez Mojang. Zgłoś aplikację do weryfikacji tutaj:\n"
                    "https://aka.ms/mce-reviewappid\n\n"
                    "Po zatwierdzeniu spróbuj zalogować się ponownie. "
                    "To ograniczenie po stronie usługi Minecraft, a nie "
                    "błąd kodu logowania ani ustawień Twojego konta.");
                return;
            }
            failAuthentication(
                "Nie udało się uwierzytelnić w Minecraft Services: " +
                responseError(response, statusCode));
            return;
        }
        validateMinecraftEntitlement();
    });
}

void MicrosoftAuth::validateMinecraftEntitlement()
{
    emit statusChanged("Sprawdzanie, czy konto posiada Minecraft Java...");
    getJson(QUrl(QString::fromLatin1(EntitlementsUrl)), minecraftToken,
            [this](const QJsonObject &response, int statusCode) {
        if (statusCode < 200 || statusCode >= 300) {
            failAuthentication(
                "Nie można sprawdzić uprawnień do gry: " +
                responseError(response, statusCode));
            return;
        }
        const QJsonArray items = response.value("items").toArray();
        bool ownsJavaEdition = false;
        for (const QJsonValue &value : items) {
            const QString name = value.toObject().value("name").toString();
            ownsJavaEdition |= name == "game_minecraft" ||
                               name == "product_minecraft";
        }
        if (!ownsJavaEdition) {
            failAuthentication(
                "To konto Microsoft nie ma licencji Minecraft: Java Edition.");
            return;
        }
        loadMinecraftProfile();
    });
}

void MicrosoftAuth::loadMinecraftProfile()
{
    emit statusChanged("Pobieranie profilu gracza Minecraft...");
    getJson(QUrl(QString::fromLatin1(ProfileUrl)), minecraftToken,
            [this](const QJsonObject &profile, int statusCode) {
        if (statusCode < 200 || statusCode >= 300 ||
            profile.value("name").toString().isEmpty() ||
            profile.value("id").toString().isEmpty()) {
            failAuthentication(
                "Nie znaleziono profilu Java Edition dla tego konta: " +
                responseError(profile, statusCode));
            return;
        }
        completeSignIn(profile);
    });
}

void MicrosoftAuth::completeSignIn(const QJsonObject &profile)
{
    minecraftPlayerName = profile.value("name").toString();
    minecraftPlayerUuid = normalizedUuid(profile.value("id").toString());
    if (minecraftPlayerUuid.size() != 32) {
        failAuthentication("Minecraft zwrócił nieprawidłowy identyfikator UUID.");
        return;
    }
    authenticatedState = true;
    restoring = false;
    deviceCode.clear();
    emit authenticated(minecraftPlayerName);
    emit statusChanged("Zalogowano jako " + minecraftPlayerName + ".");
}

void MicrosoftAuth::postForm(
    const QUrl &url,
    const QMap<QString, QString> &form,
    std::function<void(const QJsonObject &, int)> callback)
{
    QUrlQuery query;
    for (auto it = form.constBegin(); it != form.constEnd(); ++it)
        query.addQueryItem(it.key(), it.value());

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      "application/x-www-form-urlencoded");
    request.setHeader(QNetworkRequest::UserAgentHeader, "Minlaucher/1.0");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply =
        network.post(request, query.toString(QUrl::FullyEncoded).toUtf8());
    const quint64 generation = authenticationGeneration;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, generation, callback = std::move(callback)]() {
        const int statusCode =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QJsonParseError parseError;
        const QJsonDocument document =
            QJsonDocument::fromJson(reply->readAll(), &parseError);
        const QJsonObject response =
            parseError.error == QJsonParseError::NoError && document.isObject()
                ? document.object()
                : QJsonObject{};
        reply->deleteLater();
        if (generation != authenticationGeneration)
            return;
        callback(response, statusCode);
    });
}

void MicrosoftAuth::postJson(
    const QUrl &url,
    const QJsonObject &body,
    std::function<void(const QJsonObject &, int)> callback)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "Minlaucher/1.0");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply =
        network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    const quint64 generation = authenticationGeneration;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, generation, callback = std::move(callback)]() {
        const int statusCode =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QJsonParseError parseError;
        const QJsonDocument document =
            QJsonDocument::fromJson(reply->readAll(), &parseError);
        const QJsonObject response =
            parseError.error == QJsonParseError::NoError && document.isObject()
                ? document.object()
                : QJsonObject{};
        reply->deleteLater();
        if (generation != authenticationGeneration)
            return;
        callback(response, statusCode);
    });
}

void MicrosoftAuth::getJson(
    const QUrl &url,
    const QString &bearer,
    std::function<void(const QJsonObject &, int)> callback)
{
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", "Bearer " + bearer.toUtf8());
    request.setHeader(QNetworkRequest::UserAgentHeader, "Minlaucher/1.0");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = network.get(request);
    const quint64 generation = authenticationGeneration;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, generation, callback = std::move(callback)]() {
        const int statusCode =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QJsonParseError parseError;
        const QJsonDocument document =
            QJsonDocument::fromJson(reply->readAll(), &parseError);
        const QJsonObject response =
            parseError.error == QJsonParseError::NoError && document.isObject()
                ? document.object()
                : QJsonObject{};
        reply->deleteLater();
        if (generation != authenticationGeneration)
            return;
        callback(response, statusCode);
    });
}

void MicrosoftAuth::failAuthentication(const QString &message)
{
    ++authenticationGeneration;
    pollTimer.stop();
    deviceCode.clear();
    userCode.clear();
    microsoftAccessToken.clear();
    xblToken.clear();
    xstsToken.clear();
    xboxUserHash.clear();
    xboxUserIdValue.clear();
    minecraftToken.clear();
    authenticatedState = false;

    if (restoring) {
        clearSavedRefreshToken();
        restoring = false;
        emit signedOut();
    } else if (!minecraftToken.isEmpty() || !xblToken.isEmpty()) {
        clearSavedRefreshToken();
    }
    emit statusChanged(message);
    emit failed(message);
}

QString MicrosoftAuth::savedRefreshToken() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       "Minlaucher", "Minlaucher");
    const QByteArray encrypted =
        QByteArray::fromBase64(settings.value(RefreshTokenKey).toByteArray());
    if (encrypted.isEmpty())
        return {};
    const QByteArray decrypted = unprotectSecret(encrypted);
    return QString::fromUtf8(decrypted);
}

bool MicrosoftAuth::saveRefreshToken(const QString &token)
{
    const QByteArray encrypted = protectSecret(token.toUtf8());
    if (encrypted.isEmpty())
        return false;
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       "Minlaucher", "Minlaucher");
    settings.setValue(RefreshTokenKey, encrypted.toBase64());
    settings.sync();
    return settings.status() == QSettings::NoError;
}

void MicrosoftAuth::clearSavedRefreshToken()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       "Minlaucher", "Minlaucher");
    settings.remove(RefreshTokenKey);
    settings.sync();
}

QByteArray MicrosoftAuth::protectSecret(const QByteArray &plainText)
{
#ifdef Q_OS_WIN
    DATA_BLOB input{};
    input.pbData = reinterpret_cast<BYTE *>(
        const_cast<char *>(plainText.constData()));
    input.cbData = static_cast<DWORD>(plainText.size());
    DATA_BLOB output{};
    if (!CryptProtectData(&input, L"Minlaucher Microsoft session", nullptr,
                          nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                          &output)) {
        return {};
    }
    const QByteArray result(reinterpret_cast<const char *>(output.pbData),
                            static_cast<qsizetype>(output.cbData));
    LocalFree(output.pbData);
    return result;
#else
    Q_UNUSED(plainText);
    return {};
#endif
}

QByteArray MicrosoftAuth::unprotectSecret(const QByteArray &cipherText)
{
#ifdef Q_OS_WIN
    DATA_BLOB input{};
    input.pbData = reinterpret_cast<BYTE *>(
        const_cast<char *>(cipherText.constData()));
    input.cbData = static_cast<DWORD>(cipherText.size());
    DATA_BLOB output{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &output)) {
        return {};
    }
    const QByteArray result(reinterpret_cast<const char *>(output.pbData),
                            static_cast<qsizetype>(output.cbData));
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return result;
#else
    Q_UNUSED(cipherText);
    return {};
#endif
}

QString MicrosoftAuth::normalizedUuid(QString uuid)
{
    uuid.remove('-');
    return uuid.toLower();
}
