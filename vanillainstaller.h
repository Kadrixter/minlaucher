#pragma once

#include <QObject>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QQueue>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <QVector>
#include <functional>
#include <memory>

class QCryptographicHash;
class QFile;
class QNetworkReply;

class VanillaInstaller : public QObject
{
    Q_OBJECT

public:
    VanillaInstaller(QString gameDirectory,
                     QString version,
                     QString versionUrl,
                     QString playerName,
                     QString playerUuid,
                     QString xboxUserId,
                     QString accessToken,
                     bool microsoftAccount,
                     int ramGb,
                     bool useFabric,
                     QString modpackPath,
                     QObject *parent = nullptr);
    ~VanillaInstaller() override;

    void start();
    void installPerformanceMods(bool install);
    // Szybki start: gdy ta sama konfiguracja była w pełni sprawdzona
    // niedawno, pomijamy sieć (Fabric, Modrinth) i liczenie sum plików.
    void setPerformanceModsEnabled(bool enabled);
    void setForceFullCheck(bool force);
    bool usedQuickLaunch() const { return quickLaunched; }
    static void invalidateQuickLaunch(const QString &gameDirectory);

signals:
    void progressChanged(const QString &message);
    void downloadProgressChanged(int completed, int total);
    void failed(const QString &message);
    void fabricReady();
    void modsUpdated(const QStringList &mods);
    void modsSkipped(const QStringList &mods);
    void readyToLaunch(const QString &program,
                       const QStringList &arguments,
                       const QString &workingDirectory);

private:
    struct Download
    {
        QUrl url;
        QString path;
        QByteArray sha1;
        qint64 size = -1;
    };

    struct ActiveDownload
    {
        Download download;
        QFile *file = nullptr;
        std::shared_ptr<QCryptographicHash> hash;
    };

    struct HashCacheEntry
    {
        qint64 size = -1;
        qint64 modified = 0;
        QByteArray sha1;
    };

    QString gameDirectory;
    QString version;
    QString selectedGameVersion;
    QString versionUrl;
    QString playerName;
    QString playerUuid;
    QString xboxUserId;
    QString accessToken;
    bool microsoftAccount;
    int ramGb;
    bool useFabric;
    QString modpackPath;
    QByteArray modpackSha1;
    QString modpackFabricLoaderVersion;
    QJsonObject modpackManifest;
    QString versionDirectory;
    QString versionJsonPath;
    QString clientJarPath;
    QString nativesDirectory;
    QString assetsRoot;
    QString assetsIndexName;
    QString gameAssetsPath;
    QJsonObject versionMetadata;
    QNetworkAccessManager network;
    QQueue<Download> pendingDownloads;
    QHash<QNetworkReply *, ActiveDownload> activeDownloads;
    QSet<QString> queuedPaths;
    std::function<void()> downloadsFinished;
    int completedDownloads = 0;
    int totalDownloads = 0;
    bool hasFailed = false;
    bool awaitingModChoice = false;
    bool modChoiceMade = false;
    bool performanceModsNeedUpdate = false;
    QString fabricLoaderVersion;
    QStringList updatedMods;
    QStringList skippedMods;
    QStringList selectedModFiles;
    QStringList modpackFilePaths;
    QSet<QString> processedModProjects;
    QQueue<QJsonObject> pendingModDependencies;
    QVector<Download> performanceDownloads;
    int requestedModIndex = 0;
    QHash<QString, HashCacheEntry> hashCache;
    bool hashCacheLoaded = false;
    bool hashCacheDirty = false;
    bool performanceModsEnabled = true;
    bool forceFullCheck = false;
    bool quickLaunched = false;
    bool usesNativeArchives = false;
    mutable int javaMajorVersion = 0;
    qint64 downloadedBytes = 0;
    // Ustawione tylko przy pobieraniu Javy: postęp liczony w bajtach.
    QString downloadLabel;
    qint64 downloadTotalBytes = 0;
    bool javaInstallAttempted = false;
    QElapsedTimer downloadClock;
    QElapsedTimer progressThrottle;

    void fetchJson(const QUrl &url,
                   std::function<void(const QJsonObject &)> callback,
                   const QString &offlineFallbackPath = QString());
    void fetchJsonDocument(const QUrl &url,
                           std::function<void(const QJsonDocument &)> callback,
                           const QString &offlineFallbackPath = QString());
    void prepareFabric(const QJsonObject &metadata);
    bool loadModpackManifest();
    void prepareVersion(const QJsonObject &metadata);
    void prepareLibraries();
    void prepareAssets();
    void downloadAssetsFromIndex(const QJsonObject &assetIndex);
    void finishInstallation();
    void runDownloads(QVector<Download> downloads,
                      std::function<void()> callback);
    void startPendingDownloads();
    void handleDownloadFinished(QNetworkReply *reply);
    void fail(const QString &message);
    bool addDownload(QVector<Download> &downloads,
                     const QJsonObject &file,
                     const QString &fallbackPath = QString());
    bool isRuleAllowed(const QJsonArray &rules) const;
    QString expandVariables(QString value,
                            const QString &classpath = QString()) const;
    QString javaExecutable(int requiredMajorVersion) const;
    QString bundledJavaExecutable(int majorVersion) const;
    void installJava(int majorVersion, std::function<void()> callback);
    void downloadJavaFiles(int majorVersion,
                           const QJsonObject &files,
                           std::function<void()> callback);
    QString buildClasspath() const;
    QStringList requiredLibraryFiles(const QJsonObject &metadata) const;
    bool tryQuickLaunch();
    void rememberQuickLaunch();
    QString quickLaunchKey() const;
    static QString quickLaunchPath(const QString &gameDirectory);
    QStringList buildArguments(const QString &classpath) const;
    void extractNatives(const QVector<QString> &archives);
    void prepareVirtualAssets(const QJsonObject &assetIndex);
    void resolvePerformanceMods();
    void installModrinthPack();
    bool applyModrinthOverrides();
    bool syncPerformanceModFiles(const QStringList &activeFiles,
                                 const QStringList &keepExistingFiles = {});
    void resolveNextRequestedMod();
    void resolveModDependencies(const QJsonArray &dependencies);
    void resolveNextModDependency();
    bool addModrinthVersion(const QJsonObject &modVersion,
                            const QString &label,
                            bool reportMissing);
    void finishModInstallation();
    QString hashCachePath() const;
    void loadHashCache();
    void saveHashCache();
    QByteArray cachedSha1(const QString &path);
    void rememberSha1(const QString &path, const QByteArray &sha1);
    void reportDownloadProgress(bool force);

    static QByteArray sha1ForFile(const QString &path);
    static QString offlineUuid(const QString &name);
};
