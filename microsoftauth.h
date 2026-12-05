#pragma once

#include <QObject>
#include <QNetworkAccessManager>
#include <QJsonObject>
#include <QMap>
#include <QUrl>
#include <QTimer>
#include <functional>

class QNetworkReply;

class MicrosoftAuth : public QObject
{
    Q_OBJECT

public:
    explicit MicrosoftAuth(QObject *parent = nullptr);

    void beginSignIn();
    void cancelSignIn();
    void restoreSession();
    void signOut();

    bool isAuthenticated() const;
    QString playerName() const;
    QString playerUuid() const;
    QString xboxUserId() const;
    QString minecraftAccessToken() const;

signals:
    void statusChanged(const QString &message);
    void deviceCodeReady(const QString &verificationUrl,
                         const QString &userCode);
    void authenticated(const QString &playerName);
    void signedOut();
    void failed(const QString &message);

private:
    static constexpr const char *ClientId =
        "fec42a0d-c7e1-4eef-a376-0f55597d8b75";
    static constexpr const char *OAuthBase =
        "https://login.microsoftonline.com/consumers/oauth2/v2.0/";
    static constexpr const char *OAuthScope =
        "XboxLive.signin offline_access";

    QNetworkAccessManager network;
    QTimer pollTimer;
    QString deviceCode;
    QString userCode;
    QString microsoftAccessToken;
    QString refreshToken;
    QString xblToken;
    QString xstsToken;
    QString xboxUserHash;
    QString xboxUserIdValue;
    QString minecraftToken;
    QString minecraftPlayerName;
    QString minecraftPlayerUuid;
    int pollIntervalSeconds = 5;
    int remainingDeviceCodeSeconds = 0;
    bool restoring = false;
    bool authenticatedState = false;
    quint64 authenticationGeneration = 0;

    void requestDeviceCode();
    void pollForMicrosoftToken();
    void exchangeRefreshToken(const QString &token);
    void authenticateWithXboxLive();
    void authorizeWithXsts();
    void authenticateWithMinecraft();
    void validateMinecraftEntitlement();
    void loadMinecraftProfile();
    void completeSignIn(const QJsonObject &profile);

    void postForm(const QUrl &url,
                  const QMap<QString, QString> &form,
                  std::function<void(const QJsonObject &, int)> callback);
    void postJson(const QUrl &url,
                  const QJsonObject &body,
                  std::function<void(const QJsonObject &, int)> callback);
    void getJson(const QUrl &url,
                 const QString &bearer,
                 std::function<void(const QJsonObject &, int)> callback);
    void finishOAuthToken(const QJsonObject &response);
    void failAuthentication(const QString &message);
    QString savedRefreshToken() const;
    bool saveRefreshToken(const QString &token);
    void clearSavedRefreshToken();
    static QByteArray protectSecret(const QByteArray &plainText);
    static QByteArray unprotectSecret(const QByteArray &cipherText);
    static QString normalizedUuid(QString uuid);
};
