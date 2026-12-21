#include "updater.h"

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QVersionNumber>

namespace
{
const char *ReleasesUrl =
    "https://api.github.com/repos/Kadrixter/minlaucher/releases/latest";
constexpr int FirstCheckDelayMs = 8 * 1000;
constexpr int CheckIntervalMs = 3 * 60 * 60 * 1000;
constexpr int WaitRetryMs = 15 * 1000;

#ifdef Q_OS_WIN
const char *AssetSuffix = "-Setup.exe";
#else
const char *AssetSuffix = ".AppImage";
#endif

QNetworkRequest githubRequest(const QUrl &url)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Minlaucher-Updater"));
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(60 * 1000);
    return request;
}
}

Updater::Updater(QNetworkAccessManager *network, QWidget *window)
    : QObject(window), network(network), window(window)
{
}

void Updater::start()
{
    QTimer::singleShot(FirstCheckDelayMs, this, [this]() {
        if (autoCheck)
            check();
    });
    checkTimer = new QTimer(this);
    checkTimer->setInterval(CheckIntervalMs);
    connect(checkTimer, &QTimer::timeout, this, [this]() {
        if (autoCheck)
            check();
    });
    checkTimer->start();
}

void Updater::setAutoCheck(bool enabled)
{
    autoCheck = enabled;
}

void Updater::checkNow()
{
    if (busy) {
        if (dialog) {
            dialog->show();
            dialog->raise();
        }
        emit manualResult(QString("Aktualizacja do %1 już się pobiera.")
                              .arg(newVersion));
        return;
    }
    manualCheck = true;
    check();
}

void Updater::check()
{
    if (busy || checkReply)
        return;
    checkReply = network->get(githubRequest(QUrl(QString::fromLatin1(ReleasesUrl))));
    QNetworkReply *reply = checkReply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply]() { handleCheckReply(reply); });
}

void Updater::handleCheckReply(QNetworkReply *reply)
{
    reply->deleteLater();
    const bool manual = manualCheck;
    manualCheck = false;
    const auto report = [this, manual](const QString &message) {
        if (manual)
            emit manualResult(message);
    };
    // Brak internetu albo limit API: po cichu, spróbujemy za 3 godziny.
    if (reply->error() != QNetworkReply::NoError) {
        report("Nie udało się połączyć z GitHubem. Sprawdź internet "
               "i spróbuj za chwilę.");
        return;
    }

    const QJsonObject release = QJsonDocument::fromJson(reply->readAll()).object();
    if (release.value("draft").toBool() || release.value("prerelease").toBool()) {
        report("Masz najnowszą wersję :]");
        return;
    }
    QString tag = release.value("tag_name").toString();
    if (tag.startsWith('v') || tag.startsWith('V'))
        tag.remove(0, 1);
    const QVersionNumber remote = QVersionNumber::fromString(tag);
    const QVersionNumber local =
        QVersionNumber::fromString(QCoreApplication::applicationVersion());
    if (remote.isNull() || QVersionNumber::compare(remote, local) <= 0) {
        report(QString("Masz najnowszą wersję (%1) :]").arg(local.toString()));
        return;
    }

    QString assetUrl;
    QString assetName;
    for (const QJsonValue &value : release.value("assets").toArray()) {
        const QJsonObject asset = value.toObject();
        const QString name = asset.value("name").toString();
        if (name.endsWith(QLatin1String(AssetSuffix), Qt::CaseInsensitive)) {
            assetUrl = asset.value("browser_download_url").toString();
            assetName = name;
            break;
        }
    }
    if (assetUrl.isEmpty()) {
        report(QString("Wersja %1 jeszcze się buduje, spróbuj za kilka minut.")
                   .arg(remote.toString()));
        return;
    }

    busy = true;
    newVersion = remote.toString();
    report(QString("Jest wersja %1, pobieram...").arg(newVersion));
    showDialog();
    download(assetUrl, assetName);
}

void Updater::showDialog()
{
    dialog = new QDialog(window);
    dialog->setWindowTitle("Aktualizacja Minlaunchera");
    dialog->setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    dialog->setMinimumWidth(380);
    auto *layout = new QVBoxLayout(dialog);
    auto *title = new QLabel(
        QString("<b>Jest nowa wersja Minlaunchera: %1</b><br>Masz teraz: %2")
            .arg(newVersion, QCoreApplication::applicationVersion()),
        dialog);
    dialogLabel = new QLabel("Pobieram aktualizację...", dialog);
    dialogLabel->setWordWrap(true);
    dialogProgress = new QProgressBar(dialog);
    dialogProgress->setRange(0, 0);
    auto *hideButton = new QPushButton("Schowaj", dialog);
    connect(hideButton, &QPushButton::clicked, dialog, &QDialog::hide);
    layout->addWidget(title);
    layout->addWidget(dialogLabel);
    layout->addWidget(dialogProgress);
    layout->addWidget(hideButton, 0, Qt::AlignRight);
    dialog->show();
    dialog->raise();
}

void Updater::download(const QString &url, const QString &fileName)
{
    const QString dir = QDir(QStandardPaths::writableLocation(
                                 QStandardPaths::TempLocation))
                            .filePath("minlaucher-update");
    QDir().mkpath(dir);
    downloadedPath = QDir(dir).filePath(fileName);
    downloadFile = new QFile(downloadedPath + ".part", this);
    if (!downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fail("Nie mogę zapisać pliku aktualizacji.");
        return;
    }

    QNetworkRequest request = githubRequest(QUrl(url));
    request.setRawHeader("Accept", "application/octet-stream");
    request.setTransferTimeout(5 * 60 * 1000);
    downloadReply = network->get(request);
    connect(downloadReply, &QNetworkReply::readyRead, this, [this]() {
        if (downloadReply && downloadFile)
            downloadFile->write(downloadReply->readAll());
    });
    connect(downloadReply, &QNetworkReply::downloadProgress, this,
            [this](qint64 received, qint64 total) {
                if (!dialogProgress || total <= 0)
                    return;
                dialogProgress->setRange(0, 1000);
                dialogProgress->setValue(int(received * 1000 / total));
                dialogLabel->setText(QString("Pobieram aktualizację... %1 / %2 MB")
                                         .arg(received / 1048576.0, 0, 'f', 1)
                                         .arg(total / 1048576.0, 0, 'f', 1));
            });
    connect(downloadReply, &QNetworkReply::finished, this,
            &Updater::downloadFinished);
}

void Updater::downloadFinished()
{
    QNetworkReply *reply = downloadReply;
    reply->deleteLater();
    downloadFile->write(reply->readAll());
    downloadFile->close();
    if (reply->error() != QNetworkReply::NoError || downloadFile->size() < 1024) {
        downloadFile->remove();
        fail("Nie udało się pobrać aktualizacji. Spróbuję ponownie później.");
        return;
    }
    QFile::remove(downloadedPath);
    if (!downloadFile->rename(downloadedPath)) {
        fail("Nie mogę przygotować pliku aktualizacji.");
        return;
    }
    dialogProgress->setRange(0, 1);
    dialogProgress->setValue(1);
    installWhenPossible();
}

void Updater::installWhenPossible()
{
    if (canRestartNow && !canRestartNow()) {
        dialogLabel->setText("Pobrane :] Zainstaluję, gdy zamkniesz grę "
                             "i launcher skończy pobierać pliki.");
        if (!waitTimer) {
            waitTimer = new QTimer(this);
            waitTimer->setInterval(WaitRetryMs);
            connect(waitTimer, &QTimer::timeout, this, [this]() {
                if (!canRestartNow || canRestartNow()) {
                    waitTimer->stop();
                    installWhenPossible();
                }
            });
        }
        waitTimer->start();
        return;
    }
    dialogLabel->setText("Instaluję i uruchamiam Minlaunchera ponownie...");
    dialog->show();
    dialog->raise();
    QTimer::singleShot(1200, this, &Updater::install);
}

void Updater::install()
{
#ifdef Q_OS_WIN
    // Instalator Inno Setup: cicho, bez okienek; po instalacji sam odpala
    // launchera (wpis [Run] z Check: WizardSilent).
    const bool started = QProcess::startDetached(
        downloadedPath,
        {"/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-",
         "/CLOSEAPPLICATIONS"});
#else
    // AppImage: podmieniamy plik, z którego launcher został uruchomiony.
    bool started = false;
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty()) {
        QFile::remove(appImage + ".old");
        QFile::rename(appImage, appImage + ".old");
        if (QFile::copy(downloadedPath, appImage)) {
            QFile::setPermissions(appImage, QFile::permissions(appImage) |
                                                QFileDevice::ExeOwner |
                                                QFileDevice::ExeUser);
            QFile::remove(appImage + ".old");
            started = QProcess::startDetached(appImage, {});
        } else {
            QFile::rename(appImage + ".old", appImage);
        }
    }
#endif
    if (!started) {
        fail("Nie udało się uruchomić instalatora aktualizacji.");
        return;
    }
    if (beforeQuit)
        beforeQuit();
    QApplication::exit(0);
}

void Updater::fail(const QString &message)
{
    busy = false;
    if (dialogLabel)
        dialogLabel->setText(message);
    if (dialogProgress)
        dialogProgress->hide();
    if (dialog)
        QTimer::singleShot(6000, dialog, &QDialog::deleteLater);
    dialog = nullptr;
    dialogLabel = nullptr;
    dialogProgress = nullptr;
}
