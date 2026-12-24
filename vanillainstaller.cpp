#include "vanillainstaller.h"
#include "performance.h"
#include "usermods.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>
#include <utility>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
constexpr int MaxConcurrentDownloads = 16;
constexpr qint64 ProgressIntervalMs = 120;

struct PerformanceMod
{
    QString name;
    QString slug;
};

const QVector<PerformanceMod> &performanceMods()
{
    static const QVector<PerformanceMod> mods{
        {"Sodium", "sodium"},
        {"Lithium", "lithium"},
        {"FerriteCore", "ferrite-core"},
        {"Entity Culling", "entityculling"},
        {"ModernFix", "modernfix"},
        {"ImmediatelyFast", "immediatelyfast"},
        {"Krypton", "krypton"},
        {"ScalableLux", "scalablelux"},
        {"More Culling", "moreculling"},
        {"BadOptimizations", "badoptimizations"},
        {"Entity Model Features", "entity-model-features"},
        {"Entity Texture Features", "entitytexturefeatures"},
        {"3D Skin Layers", "3dskinlayers"},
        {"AppleSkin", "appleskin"},
        {"Chat Animation", "chatanimation"},
        {"Clumps", "clumps"},
        {"Cloth Config API", "cloth-config"},
        {"Falling Leaves", "fallingleaves"},
        {"Iris Shaders", "iris"},
        {"Wavey Capes", "wavey-capes"},
        {"Mouse Tweaks", "mouse-tweaks"},
        {"Zoomify", "zoomify"}
    };
    return mods;
}

QString safeRelativePath(const QString &path)
{
    const QString cleaned = QDir::cleanPath(path);
    if (cleaned.isEmpty() || cleaned == "." || QDir::isAbsolutePath(cleaned) ||
        cleaned == ".." || cleaned.startsWith("../") ||
        cleaned.contains(':')) {
        return {};
    }
    return cleaned;
}

QString osName()
{
#ifdef Q_OS_WIN
    return "windows";
#elif defined(Q_OS_MACOS)
    return "osx";
#elif defined(Q_OS_LINUX)
    return "linux";
#else
    return {};
#endif
}

QString osArchitecture()
{
    return QSysInfo::currentCpuArchitecture();
}

QString majorJavaVersion(const QString &versionText)
{
    static const QRegularExpression expression(
        R"((?:version\s+")((?:1\.)?\d+))",
        QRegularExpression::CaseInsensitiveOption);
    const auto match = expression.match(versionText);
    if (!match.hasMatch())
        return {};

    QString major = match.captured(1);
    if (major.startsWith("1."))
        major.remove(0, 2);
    return major;
}
}

VanillaInstaller::VanillaInstaller(QString gameDirectory,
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
                                   QObject *parent)
    : QObject(parent),
      gameDirectory(std::move(gameDirectory)),
      version(std::move(version)),
      selectedGameVersion(this->version),
      versionUrl(std::move(versionUrl)),
      playerName(std::move(playerName)),
      playerUuid(std::move(playerUuid)),
      xboxUserId(std::move(xboxUserId)),
      accessToken(std::move(accessToken)),
      microsoftAccount(microsoftAccount),
      ramGb(ramGb),
      useFabric(useFabric),
      modpackPath(std::move(modpackPath)),
      versionDirectory(QDir(this->gameDirectory).filePath(
          "versions/" + this->version)),
      versionJsonPath(QDir(versionDirectory).filePath(this->version + ".json")),
      clientJarPath(QDir(versionDirectory).filePath(this->version + ".jar")),
      nativesDirectory(QDir(versionDirectory).filePath(this->version + "-natives")),
      assetsRoot(QDir(this->gameDirectory).filePath("assets"))
{
}

VanillaInstaller::~VanillaInstaller()
{
    saveHashCache();
}

void VanillaInstaller::start()
{
    if (useFabric && !modpackPath.isEmpty() && !loadModpackManifest())
        return;
    if (tryQuickLaunch())
        return;

    emit progressChanged("Pobieranie metadanych wersji " + version + "...");
    // Bez Fabric metadane wersji są zapisywane lokalnie, więc przy braku
    // internetu można uruchomić już zainstalowaną wersję.
    fetchJson(QUrl(versionUrl), [this](const QJsonObject &metadata) {
        if (metadata.value("id").toString() != selectedGameVersion) {
            fail("Pobrane metadane nie pasują do wybranej wersji.");
            return;
        }
        if (useFabric)
            prepareFabric(metadata);
        else
            prepareVersion(metadata);
    }, useFabric ? QString() : versionJsonPath);
}

void VanillaInstaller::fetchJson(
    const QUrl &url,
    std::function<void(const QJsonObject &)> callback,
    const QString &offlineFallbackPath)
{
    fetchJsonDocument(url, [this, callback = std::move(callback)](
                               const QJsonDocument &document) {
        if (!document.isObject()) {
            fail("Serwer zwrócił nieprawidłowe metadane.");
            return;
        }
        callback(document.object());
    }, offlineFallbackPath);
}

void VanillaInstaller::fetchJsonDocument(
    const QUrl &url,
    std::function<void(const QJsonDocument &)> callback,
    const QString &offlineFallbackPath)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "MiniLauncher/1.0");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(20000);
    QNetworkReply *reply = network.get(request);

    connect(reply, &QNetworkReply::finished, this,
            [this, reply, callback = std::move(callback),
             offlineFallbackPath]() {
        if (hasFailed) {
            reply->deleteLater();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            const QString error = reply->errorString();
            reply->deleteLater();
            if (!offlineFallbackPath.isEmpty()) {
                QFile cached(offlineFallbackPath);
                if (cached.open(QIODevice::ReadOnly)) {
                    QJsonParseError cachedError;
                    const QJsonDocument cachedDocument =
                        QJsonDocument::fromJson(cached.readAll(), &cachedError);
                    if (cachedError.error == QJsonParseError::NoError &&
                        (cachedDocument.isObject() || cachedDocument.isArray())) {
                        emit progressChanged(
                            "Brak połączenia — używam zapisanych metadanych "
                            "(tryb offline)...");
                        callback(cachedDocument);
                        return;
                    }
                }
            }
            fail("Nie udało się pobrać metadanych: " + error);
            return;
        }

        QJsonParseError parseError;
        const QJsonDocument document =
            QJsonDocument::fromJson(reply->readAll(), &parseError);
        reply->deleteLater();
        if (parseError.error != QJsonParseError::NoError ||
            (!document.isObject() && !document.isArray())) {
            fail("Serwer zwrócił nieprawidłowe dane JSON.");
            return;
        }
        callback(document);
    });
}

void VanillaInstaller::prepareFabric(const QJsonObject &metadata)
{
    emit progressChanged("Sprawdzanie aktualizacji Fabric...");
    const QUrl loaderListUrl(
        "https://meta.fabricmc.net/v2/versions/loader/" +
        selectedGameVersion);
    fetchJsonDocument(loaderListUrl, [this, metadata](const QJsonDocument &doc) {
        if (!doc.isArray() || doc.array().isEmpty()) {
            fail("Fabric nie udostępnia loadera dla Minecrafta " +
                 selectedGameVersion + ".");
            return;
        }

        QString loaderVersion = modpackFabricLoaderVersion;
        if (loaderVersion.isEmpty()) {
            for (const QJsonValue &value : doc.array()) {
                const QJsonObject loader =
                    value.toObject().value("loader").toObject();
                if (loader.value("stable").toBool()) {
                    loaderVersion = loader.value("version").toString();
                    break;
                }
            }
            if (loaderVersion.isEmpty()) {
                const QJsonObject first =
                    doc.array().first().toObject().value("loader").toObject();
                loaderVersion = first.value("version").toString();
            }
        }
        if (loaderVersion.isEmpty()) {
            fail("Nie udało się ustalić wersji Fabric.");
            return;
        }

        fabricLoaderVersion = loaderVersion;
        emit progressChanged("Sprawdzanie instalacji Fabric " +
                             loaderVersion + "...");
        const QUrl profileUrl(
            "https://meta.fabricmc.net/v2/versions/loader/" +
            selectedGameVersion + "/" + loaderVersion + "/profile/json");
        fetchJson(profileUrl, [this, metadata](const QJsonObject &profile) {
            if (profile.value("inheritsFrom").toString() != selectedGameVersion ||
                profile.value("mainClass").toString().isEmpty()) {
                fail("Profil Fabric nie pasuje do wybranej wersji Minecrafta.");
                return;
            }

            QJsonObject combined = metadata;
            const QString runtimeId =
                profile.value("id").toString().isEmpty()
                    ? "fabric-loader-" + fabricLoaderVersion + "-" +
                          selectedGameVersion
                    : profile.value("id").toString();
            combined.insert("id", runtimeId);
            combined.insert("inheritsFrom", selectedGameVersion);
            combined.insert("mainClass", profile.value("mainClass"));

            QJsonArray libraries = metadata.value("libraries").toArray();
            for (const QJsonValue &value : profile.value("libraries").toArray()) {
                QJsonObject library = value.toObject();
                const QString name = library.value("name").toString();
                const QStringList coordinates = name.split(':');
                if (coordinates.size() < 3) {
                    fail("Profil Fabric zawiera nieprawidłową bibliotekę.");
                    return;
                }

                const QString classifier =
                    coordinates.size() >= 4 ? "-" + coordinates.at(3) : "";
                QString group = coordinates.at(0);
                group.replace('.', '/');
                const QString artifactPath =
                    group + "/" + coordinates.at(1) + "/" + coordinates.at(2) +
                    "/" + coordinates.at(1) + "-" + coordinates.at(2) +
                    classifier + ".jar";
                QJsonObject artifact{
                    {"path", artifactPath},
                    {"url", library.value("url").toString() + artifactPath},
                    {"size", library.value("size")},
                    {"sha1", library.value("sha1")}
                };
                QJsonObject downloads = library.value("downloads").toObject();
                downloads.insert("artifact", artifact);
                library.insert("downloads", downloads);
                libraries.append(library);
            }
            combined.insert("libraries", libraries);

            const QJsonObject baseArguments =
                metadata.value("arguments").toObject();
            const QJsonObject fabricArguments =
                profile.value("arguments").toObject();
            if (!fabricArguments.isEmpty()) {
                QJsonObject arguments = baseArguments;
                for (const QString &key : {QString("jvm"), QString("game")}) {
                    QJsonArray values = baseArguments.value(key).toArray();
                    for (const QJsonValue &value :
                         fabricArguments.value(key).toArray()) {
                        values.append(value);
                    }
                    if (!values.isEmpty())
                        arguments.insert(key, values);
                }
                combined.insert("arguments", arguments);
            }

            version = runtimeId;
            versionDirectory =
                QDir(gameDirectory).filePath("versions/" + version);
            versionJsonPath =
                QDir(versionDirectory).filePath(version + ".json");
            clientJarPath =
                QDir(versionDirectory).filePath(version + ".jar");
            nativesDirectory =
                QDir(versionDirectory).filePath(version + "-natives");
            prepareVersion(combined);
        });
    });
}

bool VanillaInstaller::loadModpackManifest()
{
    if (!QFileInfo(modpackPath).isFile()) {
        fail("Nie znaleziono wybranej paczki Modrinth:\n" + modpackPath);
        return false;
    }
    modpackSha1 = cachedSha1(modpackPath);
    if (modpackSha1.isEmpty()) {
        fail("Nie można odczytać pliku paczki Modrinth.");
        return false;
    }

    QProcess process;
    process.start("tar", {"-xOf", modpackPath, "modrinth.index.json"});
    if (!process.waitForStarted(5000) || !process.waitForFinished(30000) ||
        process.exitStatus() != QProcess::NormalExit ||
        process.exitCode() != 0) {
        const QString details =
            QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        fail("Nie można odczytać manifestu paczki Modrinth." +
             (details.isEmpty() ? QString() : "\n" + details));
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(process.readAllStandardOutput(), &parseError);
    if (parseError.error != QJsonParseError::NoError ||
        !document.isObject()) {
        fail("Manifest paczki Modrinth jest nieprawidłowy.");
        return false;
    }

    modpackManifest = document.object();
    if (modpackManifest.value("formatVersion").toInt() != 1) {
        fail("Ta wersja formatu paczki Modrinth nie jest obsługiwana.");
        return false;
    }

    const QJsonObject dependencies =
        modpackManifest.value("dependencies").toObject();
    if (dependencies.value("minecraft").toString() != selectedGameVersion) {
        fail("Paczka wymaga Minecrafta " +
             dependencies.value("minecraft").toString() +
             ", a wybrana wersja to " + selectedGameVersion + ".");
        return false;
    }
    modpackFabricLoaderVersion =
        dependencies.value("fabric-loader").toString();
    if (modpackFabricLoaderVersion.isEmpty()) {
        fail("Wybrana paczka nie zawiera zależności Fabric Loader.");
        return false;
    }
    if (!modpackManifest.value("files").isArray()) {
        fail("Manifest paczki nie zawiera listy plików.");
        return false;
    }
    return true;
}

void VanillaInstaller::prepareVersion(const QJsonObject &metadata)
{
    if (metadata.value("id").toString() != version) {
        fail("Metadane nie pasują do instalowanej wersji.");
        return;
    }

    versionMetadata = metadata;
    const int requiredJava = metadata.value("javaVersion").toObject()
                                 .value("majorVersion").toInt(8);
    if (javaExecutable(requiredJava).isEmpty()) {
        installJava(requiredJava, [this, metadata]() {
            prepareVersion(metadata);
        });
        return;
    }

    if (!QDir().mkpath(versionDirectory) ||
        !QDir().mkpath(QDir(gameDirectory).filePath("libraries")) ||
        !QDir().mkpath(nativesDirectory) ||
        !QDir().mkpath(QDir(assetsRoot).filePath("indexes")) ||
        !QDir().mkpath(QDir(assetsRoot).filePath("objects"))) {
        fail("Nie można utworzyć katalogów gry. Sprawdź uprawnienia do folderu gry.");
        return;
    }

    QSaveFile metadataFile(versionJsonPath);
    if (!metadataFile.open(QIODevice::WriteOnly) ||
        metadataFile.write(QJsonDocument(metadata).toJson()) < 0 ||
        !metadataFile.commit()) {
        fail("Nie można zapisać metadanych wersji: " + metadataFile.errorString());
        return;
    }

    prepareLibraries();
}

bool VanillaInstaller::isRuleAllowed(const QJsonArray &rules) const
{
    if (rules.isEmpty())
        return true;

    bool allowed = false;
    for (const QJsonValue &ruleValue : rules) {
        const QJsonObject rule = ruleValue.toObject();
        const QJsonObject os = rule.value("os").toObject();
        bool matches = true;

        const QString requiredOs = os.value("name").toString();
        if (!requiredOs.isEmpty() && requiredOs != osName())
            matches = false;

        const QString requiredArch = os.value("arch").toString();
        if (!requiredArch.isEmpty() &&
            !QRegularExpression(requiredArch).match(osArchitecture()).hasMatch()) {
            matches = false;
        }

        const QString requiredVersion = os.value("version").toString();
        if (!requiredVersion.isEmpty()) {
            const QString systemVersion = QSysInfo::productVersion();
            if (!QRegularExpression(requiredVersion).match(systemVersion).hasMatch())
                matches = false;
        }

        const QJsonObject features = rule.value("features").toObject();
        for (auto it = features.constBegin(); it != features.constEnd(); ++it) {
            if (it.value().toBool())
                matches = false;
        }

        if (matches)
            allowed = rule.value("action").toString() == "allow";
    }
    return allowed;
}

bool VanillaInstaller::addDownload(QVector<Download> &downloads,
                                   const QJsonObject &file,
                                   const QString &fallbackPath)
{
    const QUrl url(file.value("url").toString());
    QString relativePath = file.value("path").toString();
    if (relativePath.isEmpty())
        relativePath = fallbackPath;
    relativePath = safeRelativePath(relativePath);

    if (!url.isValid() || url.scheme() != "https" || relativePath.isEmpty()) {
        fail("Metadane zawierają nieprawidłowy adres lub ścieżkę pliku.");
        return false;
    }

    const QString destination = QDir(gameDirectory).filePath(relativePath);
    const QByteArray hash = file.value("sha1").toString().toLatin1();
    const qint64 size = file.value("size").toVariant().toLongLong();

    const QFileInfo existing(destination);
    if (existing.exists()) {
        const bool sizeMatches = size <= 0 || existing.size() == size;
        // Obiekty assetów mają w nazwie własny hash (adresowanie treścią),
        // więc — jak oficjalny launcher — sprawdzamy dla nich tylko rozmiar.
        // Dzięki temu kolejne uruchomienia nie liczą SHA-1 dla tysięcy plików.
        const bool contentAddressed =
            relativePath.startsWith("assets/objects/") && size > 0 &&
            existing.fileName().compare(QString::fromLatin1(hash),
                                        Qt::CaseInsensitive) == 0;
        if (sizeMatches && (hash.isEmpty() || contentAddressed))
            return true;
        if (sizeMatches && cachedSha1(destination) == hash.toLower())
            return true;
    }

    if (queuedPaths.contains(destination))
        return true;
    queuedPaths.insert(destination);
    downloads.push_back({url, destination, hash.toLower(), size});
    return true;
}

void VanillaInstaller::prepareLibraries()
{
    queuedPaths.clear();
    QVector<Download> downloads;
    QVector<QString> nativeArchives;

    const QJsonArray libraries = versionMetadata.value("libraries").toArray();
    for (const QJsonValue &libraryValue : libraries) {
        const QJsonObject library = libraryValue.toObject();
        if (!isRuleAllowed(library.value("rules").toArray()))
            continue;

        const QJsonObject downloadInfo = library.value("downloads").toObject();
        const QJsonObject artifact = downloadInfo.value("artifact").toObject();
        if (!artifact.isEmpty()) {
            if (!addDownload(downloads, artifact))
                return;
        }

        const QString nativeTemplate =
            library.value("natives").toObject().value(osName()).toString();
        if (!nativeTemplate.isEmpty()) {
            const QString architecture =
                QSysInfo::WordSize == 64 ? "64" : "32";
            QString classifier = nativeTemplate;
            classifier.replace("${arch}", architecture);
            const QJsonObject native =
                downloadInfo.value("classifiers").toObject().value(classifier)
                    .toObject();
            if (!native.isEmpty()) {
                if (!addDownload(downloads, native))
                    return;
                QString path = native.value("path").toString();
                if (path.isEmpty()) {
                    const QString name = library.value("name").toString();
                    const QStringList parts = name.split(':');
                    if (parts.size() >= 3) {
                        QString group = parts.at(0);
                        group.replace('.', '/');
                        path = "libraries/" + group +
                               "/" + parts.at(1) + "/" + parts.at(2) + "/" +
                               parts.at(1) + "-" + parts.at(2) + "-" +
                               classifier + ".jar";
                    }
                }
                path = safeRelativePath(path);
                if (path.isEmpty()) {
                    fail("Metadane natywnej biblioteki zawierają błędną ścieżkę.");
                    return;
                }
                nativeArchives.push_back(QDir(gameDirectory).filePath(path));
            }
        }
    }

    const QJsonObject client =
        versionMetadata.value("downloads").toObject().value("client").toObject();
    if (client.isEmpty() || !addDownload(
            downloads, client, "versions/" + version + "/" + version + ".jar")) {
        if (!hasFailed)
            fail("Metadane wersji nie zawierają pliku klienta Minecrafta.");
        return;
    }

    usesNativeArchives = !nativeArchives.isEmpty();
    runDownloads(std::move(downloads),
                 [this, nativeArchives = std::move(nativeArchives)]() {
        extractNatives(nativeArchives);
        if (!hasFailed)
            prepareAssets();
    });
}

void VanillaInstaller::extractNatives(const QVector<QString> &archives)
{
    if (!QDir().mkpath(nativesDirectory)) {
        fail("Nie można utworzyć katalogu bibliotek natywnych.");
        return;
    }

    // Rozpakowywanie przy każdym uruchomieniu blokowało launcher na kilka
    // sekund. Zapisujemy "odcisk" archiwów i pomijamy pracę, gdy się nie zmienił.
    QStringList signatureParts;
    for (const QString &archive : archives) {
        const QFileInfo info(archive);
        signatureParts << info.fileName() + ":" + QString::number(info.size()) +
                              ":" +
                              QString::number(
                                  info.lastModified().toMSecsSinceEpoch());
    }
    const QByteArray signature = signatureParts.join('\n').toUtf8();
    const QString markerPath =
        QDir(nativesDirectory).filePath(".minlaucher-natives");
    {
        QFile marker(markerPath);
        if (!archives.isEmpty() && marker.open(QIODevice::ReadOnly) &&
            marker.readAll() == signature) {
            return;
        }
    }

    for (const QString &archive : archives) {
        QProcess process;
        process.start("tar", {"-xf", archive, "-C", nativesDirectory,
                              "--exclude=META-INF"});
        if (!process.waitForStarted() || !process.waitForFinished(-1) ||
            process.exitStatus() != QProcess::NormalExit ||
            process.exitCode() != 0) {
            const QString details =
                QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
            fail("Nie można rozpakować bibliotek Minecrafta." +
                 (details.isEmpty() ? QString() : "\n" + details));
            return;
        }
    }

    if (!archives.isEmpty()) {
        QSaveFile marker(markerPath);
        if (marker.open(QIODevice::WriteOnly)) {
            marker.write(signature);
            marker.commit();
        }
    }
}

void VanillaInstaller::prepareAssets()
{
    const QJsonObject assetIndex =
        versionMetadata.value("assetIndex").toObject();
    assetsIndexName = assetIndex.value("id").toString();
    const QUrl indexUrl(assetIndex.value("url").toString());
    if (assetsIndexName.isEmpty() || !indexUrl.isValid() ||
        indexUrl.scheme() != "https") {
        fail("Metadane wersji nie zawierają prawidłowego indeksu assetów.");
        return;
    }

    const QString indexPath = QDir(assetsRoot).filePath(
        "indexes/" + assetsIndexName + ".json");
    const QByteArray indexSha1 = assetIndex.value("sha1").toString().toLatin1();
    if (QFileInfo::exists(indexPath) &&
        (indexSha1.isEmpty() || cachedSha1(indexPath) == indexSha1.toLower())) {
        QFile file(indexPath);
        if (!file.open(QIODevice::ReadOnly)) {
            fail("Nie można odczytać indeksu assetów: " + file.errorString());
            return;
        }
        QJsonParseError parseError;
        const QJsonDocument document =
            QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error == QJsonParseError::NoError && document.isObject()) {
            downloadAssetsFromIndex(document.object());
            return;
        }
    }

    emit progressChanged("Pobieranie indeksu assetów...");
    QNetworkRequest request(indexUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader, "MiniLauncher/1.0");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, indexPath, indexSha1]() {
        if (hasFailed) {
            reply->deleteLater();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            const QString error = reply->errorString();
            reply->deleteLater();
            fail("Nie udało się pobrać indeksu assetów: " + error);
            return;
        }

        const QByteArray data = reply->readAll();
        reply->deleteLater();
        if (!indexSha1.isEmpty() &&
            QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex() !=
                indexSha1.toLower()) {
            fail("Pobrany indeks assetów ma nieprawidłową sumę kontrolną.");
            return;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            fail("Pobrany indeks assetów jest nieprawidłowy.");
            return;
        }

        QSaveFile file(indexPath);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() ||
            !file.commit()) {
            fail("Nie można zapisać indeksu assetów: " + file.errorString());
            return;
        }

        downloadAssetsFromIndex(document.object());
    });
}

void VanillaInstaller::downloadAssetsFromIndex(const QJsonObject &assetIndex)
{
    queuedPaths.clear();
    QVector<Download> downloads;
    const QJsonObject objects = assetIndex.value("objects").toObject();
    for (auto it = objects.constBegin(); it != objects.constEnd(); ++it) {
        const QString hash = it.value().toObject().value("hash").toString();
        if (hash.size() != 40) {
            fail("Indeks assetów zawiera nieprawidłowy hash.");
            return;
        }
        const QString relative = "assets/objects/" + hash.left(2) + "/" + hash;
        const QJsonObject item{
            {"url", "https://resources.download.minecraft.net/" +
                        hash.left(2) + "/" + hash},
            {"path", relative},
            {"sha1", hash},
            {"size", it.value().toObject().value("size")}
        };
        if (!addDownload(downloads, item))
            return;
    }

    runDownloads(std::move(downloads), [this, assetIndex]() {
        prepareVirtualAssets(assetIndex);
        if (!hasFailed)
            finishInstallation();
    });
}

void VanillaInstaller::prepareVirtualAssets(const QJsonObject &assetIndex)
{
    const bool virtualAssets =
        versionMetadata.value("assets").toString() == "legacy" ||
        assetIndex.value("virtual").toBool();
    const bool mapToResources = assetIndex.value("map_to_resources").toBool();
    if (!virtualAssets && !mapToResources) {
        gameAssetsPath = assetsRoot;
        return;
    }

    const QString targetRoot = QDir(assetsRoot).filePath(
        virtualAssets ? "virtual/" + assetsIndexName : "resources");
    if (!QDir().mkpath(targetRoot)) {
        fail("Nie można utworzyć katalogu assetów zgodnego ze starą wersją.");
        return;
    }

    const QJsonObject objects = assetIndex.value("objects").toObject();
    for (auto it = objects.constBegin(); it != objects.constEnd(); ++it) {
        const QString hash = it.value().toObject().value("hash").toString();
        const QString relative = safeRelativePath(it.key());
        if (hash.size() != 40 || relative.isEmpty()) {
            fail("Indeks zawiera nieprawidłową ścieżkę assetu.");
            return;
        }

        const QString source = QDir(assetsRoot).filePath(
            "objects/" + hash.left(2) + "/" + hash);
        const QString target = QDir(targetRoot).filePath(relative);
        if (QFileInfo::exists(target))
            continue;
        if (!QDir().mkpath(QFileInfo(target).absolutePath()) ||
            !QFile::copy(source, target)) {
            fail("Nie można przygotować pliku assetu: " + relative);
            return;
        }
    }
    gameAssetsPath = targetRoot;
}

void VanillaInstaller::runDownloads(
    QVector<Download> downloads,
    std::function<void()> callback)
{
    if (hasFailed)
        return;
    pendingDownloads.clear();
    completedDownloads = 0;
    totalDownloads = downloads.size();
    downloadedBytes = 0;
    downloadClock.start();
    progressThrottle.invalidate();
    downloadsFinished = std::move(callback);

    for (const Download &download : downloads)
        pendingDownloads.enqueue(download);

    if (totalDownloads == 0) {
        emit downloadProgressChanged(1, 1);
        emit progressChanged("Pliki wersji są już pobrane. Przygotowywanie...");
        saveHashCache();
        auto finished = std::move(downloadsFinished);
        finished();
        return;
    }
    reportDownloadProgress(true);
    startPendingDownloads();
}

void VanillaInstaller::startPendingDownloads()
{
    while (!hasFailed && activeDownloads.size() < MaxConcurrentDownloads &&
           !pendingDownloads.isEmpty()) {
        const Download download = pendingDownloads.dequeue();
        if (!QDir().mkpath(QFileInfo(download.path).absolutePath())) {
            fail("Nie można utworzyć katalogu: " +
                 QFileInfo(download.path).absolutePath());
            return;
        }

        auto *file = new QFile(download.path + ".part", this);
        if (!file->open(QIODevice::WriteOnly)) {
            const QString error = file->errorString();
            file->deleteLater();
            fail("Nie można zapisać pobieranego pliku: " + error);
            return;
        }

        QNetworkRequest request(download.url);
        request.setHeader(QNetworkRequest::UserAgentHeader, "MiniLauncher/1.0");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(30000);
        QNetworkReply *reply = network.get(request);
        activeDownloads.insert(
            reply, {download, file,
                    std::make_shared<QCryptographicHash>(
                        QCryptographicHash::Sha1)});
        connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
            auto it = activeDownloads.find(reply);
            if (it == activeDownloads.end() || hasFailed)
                return;
            const QByteArray data = reply->readAll();
            if (it->file->write(data) != data.size()) {
                fail("Błąd zapisu pobieranego pliku: " +
                     it->file->errorString());
                return;
            }
            // Hash liczony w locie — nie trzeba ponownie czytać pliku z dysku.
            it->hash->addData(data);
            downloadedBytes += data.size();
            reportDownloadProgress(false);
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            handleDownloadFinished(reply);
        });
    }
}

void VanillaInstaller::handleDownloadFinished(QNetworkReply *reply)
{
    auto it = activeDownloads.find(reply);
    if (it == activeDownloads.end()) {
        reply->deleteLater();
        return;
    }

    const Download download = it->download;
    QFile *file = it->file;
    const std::shared_ptr<QCryptographicHash> hash = it->hash;
    activeDownloads.erase(it);

    if (hasFailed) {
        file->close();
        file->remove();
        file->deleteLater();
        reply->deleteLater();
        return;
    }
    if (reply->error() != QNetworkReply::NoError) {
        const QString error = reply->errorString();
        file->close();
        file->remove();
        file->deleteLater();
        reply->deleteLater();
        fail("Nie udało się pobrać " + QFileInfo(download.path).fileName() +
             ": " + error);
        return;
    }

    const QByteArray remaining = reply->readAll();
    hash->addData(remaining);
    downloadedBytes += remaining.size();
    if (!remaining.isEmpty() && file->write(remaining) != remaining.size()) {
        const QString error = file->errorString();
        file->close();
        file->remove();
        file->deleteLater();
        reply->deleteLater();
        fail("Błąd zapisu pobieranego pliku: " + error);
        return;
    }

    file->flush();
    file->close();
    file->deleteLater();
    reply->deleteLater();

    const QFileInfo partial(download.path + ".part");
    const QByteArray downloadedSha1 = hash->result().toHex();
    if ((download.size > 0 && partial.size() != download.size) ||
        (!download.sha1.isEmpty() && downloadedSha1 != download.sha1)) {
        QFile::remove(partial.filePath());
        fail("Pobrany plik jest uszkodzony: " +
             QFileInfo(download.path).fileName());
        return;
    }

    QFile::remove(download.path);
    if (!QFile::rename(partial.filePath(), download.path)) {
        QFile::remove(partial.filePath());
        fail("Nie można przenieść pobranego pliku do: " + download.path);
        return;
    }

    // Assety weryfikujemy po rozmiarze, więc nie zaśmiecamy nimi cache.
    if (!download.path.contains("/assets/objects/"))
        rememberSha1(download.path, downloadedSha1);

    ++completedDownloads;
    const bool allDone = pendingDownloads.isEmpty() && activeDownloads.isEmpty();
    reportDownloadProgress(allDone);
    if (allDone) {
        saveHashCache();
        auto finished = std::move(downloadsFinished);
        finished();
        return;
    }
    startPendingDownloads();
}

void VanillaInstaller::fail(const QString &message)
{
    if (hasFailed)
        return;
    hasFailed = true;
    pendingDownloads.clear();
    for (auto it = activeDownloads.begin(); it != activeDownloads.end(); ++it)
        it.key()->abort();
    emit failed(message);
}

QString VanillaInstaller::javaExecutable(int requiredMajorVersion) const
{
    const QString bundled = bundledJavaExecutable(requiredMajorVersion);
    if (!bundled.isEmpty()) {
        javaMajorVersion = requiredMajorVersion;
        return bundled;
    }

    QStringList candidates;
    const QString javaHome = qEnvironmentVariable("JAVA_HOME");
    if (!javaHome.isEmpty()) {
#ifdef Q_OS_WIN
        candidates << QDir(javaHome).filePath("bin/java.exe")
                   << QDir(javaHome).filePath("bin/javaw.exe");
#else
        candidates << QDir(javaHome).filePath("bin/java");
#endif
    }
    const QString onPath = QStandardPaths::findExecutable("java");
    if (!onPath.isEmpty()) {
        candidates << onPath;
#ifdef Q_OS_WIN
        const QString javaw = QDir(QFileInfo(onPath).absolutePath())
                                  .filePath("javaw.exe");
        candidates << javaw;
#endif
    }

    QSet<QString> checked;
    for (const QString &candidate : candidates) {
        const QString canonical = QFileInfo(candidate).absoluteFilePath();
        if (checked.contains(canonical) ||
            !QFileInfo(canonical).isExecutable())
            continue;
        checked.insert(canonical);

        QProcess process;
        process.start(canonical, {"-version"});
        if (!process.waitForStarted(2000) || !process.waitForFinished(3000))
            continue;
        const QString output =
            QString::fromLocal8Bit(process.readAllStandardError()) + "\n" +
            QString::fromLocal8Bit(process.readAllStandardOutput());
        bool ok = false;
        const int major = majorJavaVersion(output).toInt(&ok);
        if (ok && major >= requiredMajorVersion) {
            javaMajorVersion = major;
#ifdef Q_OS_WIN
            const QString javaw = QDir(QFileInfo(canonical).absolutePath())
                                      .filePath("javaw.exe");
            if (QFileInfo(javaw).isExecutable())
                return javaw;
#endif
            return canonical;
        }
    }
    return {};
}

QStringList VanillaInstaller::requiredLibraryFiles(
    const QJsonObject &metadata) const
{
    QStringList entries;
    QSet<QString> uniqueEntries;
    const QJsonArray libraries = metadata.value("libraries").toArray();
    for (const QJsonValue &libraryValue : libraries) {
        const QJsonObject library = libraryValue.toObject();
        if (!isRuleAllowed(library.value("rules").toArray()))
            continue;
        const QJsonObject artifact =
            library.value("downloads").toObject().value("artifact").toObject();
        QString path = safeRelativePath(artifact.value("path").toString());
        if (path.isEmpty()) {
            const QStringList parts = library.value("name").toString().split(':');
            if (parts.size() >= 3) {
                QString group = parts.at(0);
                group.replace('.', '/');
                const QString classifier =
                    parts.size() >= 4 ? "-" + parts.at(3) : QString();
                path = "libraries/" + group + "/" +
                       parts.at(1) + "/" + parts.at(2) + "/" + parts.at(1) +
                       "-" + parts.at(2) + classifier + ".jar";
            }
        }
        if (path.isEmpty())
            continue;
        const QString fullPath = QDir(gameDirectory).filePath(path);
        if (!uniqueEntries.contains(fullPath)) {
            entries << fullPath;
            uniqueEntries.insert(fullPath);
        }
    }
    return entries;
}

QString VanillaInstaller::buildClasspath() const
{
    QStringList entries;
    for (const QString &path : requiredLibraryFiles(versionMetadata)) {
        if (QFileInfo::exists(path))
            entries << path;
    }
    entries << clientJarPath;
#ifdef Q_OS_WIN
    return entries.join(';');
#else
    return entries.join(':');
#endif
}

QString VanillaInstaller::expandVariables(QString value,
                                          const QString &classpath) const
{
    const QString uuid =
        microsoftAccount ? playerUuid : offlineUuid(playerName);
    const QHash<QString, QString> variables{
        {"${auth_player_name}", playerName},
        {"${version_name}", version},
        {"${game_directory}", QDir::toNativeSeparators(gameDirectory)},
        {"${assets_root}", QDir::toNativeSeparators(assetsRoot)},
        {"${assets_index_name}", assetsIndexName},
        {"${auth_uuid}", uuid},
        {"${auth_access_token}", microsoftAccount ? accessToken : "0"},
        {"${clientid}", ""},
        {"${auth_xuid}", microsoftAccount ? xboxUserId : ""},
        {"${user_type}", microsoftAccount ? "msa" : "legacy"},
        {"${user_properties}", "{}"},
        {"${version_type}", versionMetadata.value("type").toString("release")},
        {"${resolution_width}", "854"},
        {"${resolution_height}", "480"},
        {"${game_assets}", QDir::toNativeSeparators(gameAssetsPath)},
        {"${classpath}", classpath},
        {"${natives_directory}", QDir::toNativeSeparators(nativesDirectory)},
        {"${launcher_name}", "MiniLauncher"},
        {"${launcher_version}", "1.0"},
#ifdef Q_OS_WIN
        {"${classpath_separator}", ";"},
#else
        {"${classpath_separator}", ":"},
#endif
        {"${library_directory}",
         QDir::toNativeSeparators(QDir(gameDirectory).filePath("libraries"))}
    };
    for (auto it = variables.constBegin(); it != variables.constEnd(); ++it)
        value.replace(it.key(), it.value());
    return value;
}

QStringList VanillaInstaller::buildArguments(const QString &classpath) const
{
    QStringList arguments{
        "-Xmx" + QString::number(ramGb) + "G",
        // Stała sterta: JVM nie powiększa jej w trakcie gry (to też przycina).
        "-Xms" + QString::number(ramGb) + "G",
        // Log4j pisze w UTF-8, więc reszta wyjścia też — inaczej polskie
        // znaki z czatu lądują w logu jako krzaki (Ĺ‚ zamiast ł).
        "-Dstdout.encoding=UTF-8",
        "-Dstderr.encoding=UTF-8",
        "-Djava.library.path=" + QDir::toNativeSeparators(nativesDirectory)
    };
    arguments << Performance::jvmArguments(javaMajorVersion);

    const QJsonObject argumentSets = versionMetadata.value("arguments").toObject();
    const QJsonArray jvmArguments = argumentSets.value("jvm").toArray();
    const QJsonArray gameArguments = argumentSets.value("game").toArray();

    const auto appendMetadataArguments =
        [this, &arguments, &classpath](const QJsonArray &items) {
        for (const QJsonValue &item : items) {
            if (item.isString()) {
                arguments << expandVariables(item.toString(), classpath);
                continue;
            }
            if (!item.isObject())
                continue;
            const QJsonObject conditional = item.toObject();
            if (!isRuleAllowed(conditional.value("rules").toArray()))
                continue;
            const QJsonValue value = conditional.value("value");
            if (value.isString()) {
                arguments << expandVariables(value.toString(), classpath);
            } else if (value.isArray()) {
                for (const QJsonValue &entry : value.toArray()) {
                    if (entry.isString())
                        arguments << expandVariables(entry.toString(), classpath);
                }
            }
        }
    };

    if (!jvmArguments.isEmpty()) {
        appendMetadataArguments(jvmArguments);
    } else {
        arguments << "-cp" << classpath;
    }

    const QString mainClass = versionMetadata.value("mainClass").toString();
    if (mainClass.isEmpty())
        return {};
    arguments << mainClass;

    if (!gameArguments.isEmpty()) {
        appendMetadataArguments(gameArguments);
    } else {
        const QString legacyArguments =
            versionMetadata.value("minecraftArguments").toString();
        if (legacyArguments.isEmpty())
            return {};
        const QStringList splitArguments = QProcess::splitCommand(legacyArguments);
        for (const QString &argument : splitArguments)
            arguments << expandVariables(argument, classpath);
    }
    return arguments;
}

void VanillaInstaller::finishInstallation()
{
    if (gameAssetsPath.isEmpty())
        gameAssetsPath = assetsRoot;

    if (useFabric && !modChoiceMade) {
        modChoiceMade = true;
        awaitingModChoice = true;
        emit fabricReady();
        return;
    }

    const int requiredJava = versionMetadata.value("javaVersion").toObject()
                                 .value("majorVersion").toInt(8);
    const QString java = javaExecutable(requiredJava);
    if (java.isEmpty()) {
        // Szybki start pomija prepareVersion(), a Java mogła zniknąć.
        installJava(requiredJava, [this]() { finishInstallation(); });
        return;
    }

    const QString classpath = buildClasspath();
    const QStringList arguments = buildArguments(classpath);
    if (arguments.isEmpty()) {
        fail("Metadane tej wersji nie zawierają argumentów uruchomieniowych.");
        return;
    }

    saveHashCache();
    if (!quickLaunched)
        rememberQuickLaunch();
    emit progressChanged("Uruchamianie Minecrafta " + version + "...");
    emit readyToLaunch(java, arguments, gameDirectory);
}

void VanillaInstaller::installPerformanceMods(bool install)
{
    if (!awaitingModChoice || hasFailed)
        return;
    awaitingModChoice = false;
    if (!modpackPath.isEmpty()) {
        installModrinthPack();
        return;
    }
    if (!install) {
        finishInstallation();
        return;
    }
    resolvePerformanceMods();
}

void VanillaInstaller::installModrinthPack()
{
    performanceDownloads.clear();
    modpackFilePaths.clear();
    queuedPaths.clear();
    const QSet<QString> userProtected = UserMods::protectedPaths(gameDirectory);
    const QSet<QString> userReplaced = UserMods::replacedPaths(gameDirectory);
    const QJsonArray files = modpackManifest.value("files").toArray();
    for (const QJsonValue &value : files) {
        const QJsonObject file = value.toObject();
        if (file.value("env").toObject().value("client").toString() ==
            "unsupported") {
            continue;
        }

        const QString path = safeRelativePath(file.value("path").toString());
        if (path.isEmpty()) {
            fail("Manifest paczki zawiera nieprawidłową ścieżkę pliku.");
            return;
        }
        // Gracz podmienił ten mod na własną wersję — nie pobieramy go.
        if (userReplaced.contains(path))
            continue;
        // Plik o tej nazwie należy do gracza — nie nadpisujemy go.
        if (userProtected.contains(path)) {
            modpackFilePaths << path;
            continue;
        }

        const QByteArray sha1 =
            file.value("hashes").toObject().value("sha1").toString().toLatin1();
        if (sha1.size() != 40 ||
            !QRegularExpression("^[0-9a-fA-F]{40}$").match(
                 QString::fromLatin1(sha1)).hasMatch()) {
            fail("Manifest paczki nie zawiera prawidłowej sumy SHA-1 dla " +
                 path + ".");
            return;
        }

        QUrl downloadUrl;
        for (const QJsonValue &urlValue : file.value("downloads").toArray()) {
            const QUrl candidate(urlValue.toString());
            if (candidate.isValid() && candidate.scheme() == "https") {
                downloadUrl = candidate;
                break;
            }
        }
        if (!downloadUrl.isValid()) {
            fail("Nie znaleziono bezpiecznego adresu pobierania dla " +
                 path + ".");
            return;
        }

        const QJsonObject downloadInfo{
            {"path", path},
            {"url", downloadUrl.toString()},
            {"sha1", QString::fromLatin1(sha1)},
            {"size", file.value("fileSize")}
        };
        if (!addDownload(performanceDownloads, downloadInfo))
            return;
        modpackFilePaths << path;
    }

    emit progressChanged("Sprawdzanie plików modpacka...");
    QVector<Download> downloads = std::move(performanceDownloads);
    runDownloads(std::move(downloads), [this]() {
        // Mody paczki trafiają do rejestru, więc przy nowej wersji paczki
        // stare pliki (np. poprzedni Sodium) zostaną usunięte, a nie
        // zdublowane. Reszta plików paczki (resourcepacki itd.) zostaje.
        QStringList packMods;
        QStringList packOther;
        for (const QString &path : modpackFilePaths)
            (path.startsWith("mods/") ? packMods : packOther) << path;
        if (applyModrinthOverrides() &&
            syncPerformanceModFiles(packMods, packOther))
            finishInstallation();
    });
}

bool VanillaInstaller::applyModrinthOverrides()
{
    const QString statePath =
        QDir(gameDirectory).filePath(".minilauncher-modpack.json");
    if (QFileInfo::exists(statePath)) {
        QFile state(statePath);
        if (!state.open(QIODevice::ReadOnly)) {
            fail("Nie można odczytać stanu zaimportowanego modpacka: " +
                 state.errorString());
            return false;
        }
        QJsonParseError stateError;
        const QJsonDocument stateDocument =
            QJsonDocument::fromJson(state.readAll(), &stateError);
        if (stateError.error != QJsonParseError::NoError ||
            !stateDocument.isObject()) {
            fail("Stan zaimportowanego modpacka jest uszkodzony.");
            return false;
        }
        if (stateDocument.object().value("sha1").toString().toLatin1() ==
            modpackSha1) {
            emit progressChanged(
                "Konfiguracja modpacka jest aktualna — pomijam import.");
            return true;
        }
    }

    QProcess listing;
    listing.start("tar", {"-tf", modpackPath});
    if (!listing.waitForStarted(5000) || !listing.waitForFinished(60000) ||
        listing.exitStatus() != QProcess::NormalExit ||
        listing.exitCode() != 0) {
        const QString details =
            QString::fromLocal8Bit(listing.readAllStandardError()).trimmed();
        fail("Nie można sprawdzić zawartości paczki Modrinth." +
             (details.isEmpty() ? QString() : "\n" + details));
        return false;
    }

    const QStringList entries =
        QString::fromUtf8(listing.readAllStandardOutput())
            .split('\n', Qt::SkipEmptyParts);
    bool hasOverrides = false;
    bool hasManifest = false;
    for (QString entry : entries) {
        if (entry.endsWith('\r'))
            entry.chop(1);
        const QString safePath = safeRelativePath(entry);
        if (safePath.isEmpty()) {
            fail("Paczka zawiera niebezpieczną ścieżkę: " + entry);
            return false;
        }
        hasOverrides |= safePath == "overrides" ||
                        safePath.startsWith("overrides/");
        hasManifest |= safePath == "modrinth.index.json";
    }
    if (!hasManifest) {
        fail("Wybrany plik nie zawiera manifestu paczki Modrinth.");
        return false;
    }
    if (!hasOverrides)
        return true;

    QProcess typeListing;
    typeListing.start("tar", {"-tvf", modpackPath});
    if (!typeListing.waitForStarted(5000) ||
        !typeListing.waitForFinished(60000) ||
        typeListing.exitStatus() != QProcess::NormalExit ||
        typeListing.exitCode() != 0) {
        const QString details =
            QString::fromLocal8Bit(typeListing.readAllStandardError()).trimmed();
        fail("Nie można zweryfikować typów plików modpacka." +
             (details.isEmpty() ? QString() : "\n" + details));
        return false;
    }
    const QList<QByteArray> typedEntries =
        typeListing.readAllStandardOutput().split('\n');
    for (const QByteArray &entry : typedEntries) {
        if (entry.startsWith('l') || entry.startsWith('h')) {
            fail("Paczka zawiera niedozwolony dowiązany plik.");
            return false;
        }
    }

    QTemporaryDir extractionDirectory(
        QDir(QDir::tempPath()).filePath("MiniLauncher-pack-XXXXXX"));
    if (!extractionDirectory.isValid()) {
        fail("Nie można utworzyć katalogu tymczasowego dla modpacka.");
        return false;
    }

    QProcess extraction;
    extraction.start("tar", {"-xf", modpackPath, "-C",
                             extractionDirectory.path(), "overrides"});
    if (!extraction.waitForStarted(5000) ||
        !extraction.waitForFinished(120000) ||
        extraction.exitStatus() != QProcess::NormalExit ||
        extraction.exitCode() != 0) {
        const QString details =
            QString::fromLocal8Bit(extraction.readAllStandardError()).trimmed();
        fail("Nie można rozpakować konfiguracji modpacka." +
             (details.isEmpty() ? QString() : "\n" + details));
        return false;
    }

    const QString overrideRoot =
        QDir(extractionDirectory.path()).filePath("overrides");
    const QString canonicalRoot = QFileInfo(overrideRoot).canonicalFilePath();
    if (canonicalRoot.isEmpty()) {
        fail("Nie można odczytać katalogu overrides z modpacka.");
        return false;
    }

    QDirIterator it(overrideRoot,
                    QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    int copiedFiles = 0;
    while (it.hasNext()) {
        const QString sourcePath = it.next();
        const QFileInfo sourceInfo(sourcePath);
        if (sourceInfo.isSymLink()) {
            fail("Paczka zawiera niedozwolony dowiązany plik.");
            return false;
        }

        const QString canonicalSource = sourceInfo.canonicalFilePath();
        const QString relativePath =
            safeRelativePath(QDir(canonicalRoot).relativeFilePath(
                canonicalSource));
        if (canonicalSource.isEmpty() || relativePath.isEmpty()) {
            fail("Paczka zawiera plik poza katalogiem overrides.");
            return false;
        }

        const QString destination =
            QDir(gameDirectory).filePath(relativePath);
        const QFileInfo destinationInfo(destination);
        if (destinationInfo.isSymLink() || destinationInfo.isDir()) {
            fail("Nie można bezpiecznie nadpisać pliku modpacka: " +
                 relativePath);
            return false;
        }
        if (!QDir().mkpath(destinationInfo.absolutePath())) {
            fail("Nie można utworzyć katalogu dla pliku modpacka: " +
                 relativePath);
            return false;
        }
        const QString canonicalGameDirectory =
            QFileInfo(gameDirectory).canonicalFilePath();
        const QString canonicalDestinationParent =
            QFileInfo(destinationInfo.absolutePath()).canonicalFilePath();
        const QString destinationParentRelative =
            QDir(canonicalGameDirectory).relativeFilePath(
                canonicalDestinationParent);
        if (canonicalGameDirectory.isEmpty() ||
            canonicalDestinationParent.isEmpty() ||
            (destinationParentRelative != "." &&
             (destinationParentRelative == ".." ||
              destinationParentRelative.startsWith("../")))) {
            fail("Ścieżka pliku modpacka wychodzi poza katalog gry: " +
                 relativePath);
            return false;
        }

        QFile source(sourcePath);
        QSaveFile target(destination);
        if (!source.open(QIODevice::ReadOnly) ||
            !target.open(QIODevice::WriteOnly)) {
            fail("Nie można przygotować pliku modpacka: " + relativePath);
            return false;
        }
        while (!source.atEnd()) {
            const QByteArray chunk = source.read(1024 * 1024);
            if (chunk.isEmpty() && source.error() != QFile::NoError) {
                fail("Nie można odczytać pliku modpacka: " + relativePath);
                return false;
            }
            if (target.write(chunk) != chunk.size()) {
                fail("Nie można zapisać pliku modpacka: " + relativePath);
                return false;
            }
        }
        if (!target.commit()) {
            fail("Nie można zatwierdzić pliku modpacka: " + relativePath);
            return false;
        }
        ++copiedFiles;
        if (copiedFiles % 100 == 0)
            emit progressChanged(
                QString("Importowanie konfiguracji: %1 plików...")
                    .arg(copiedFiles));
    }

    QSaveFile state(statePath);
    if (!state.open(QIODevice::WriteOnly)) {
        fail("Nie można zapisać stanu modpacka: " + state.errorString());
        return false;
    }
    const QByteArray stateData = QJsonDocument(QJsonObject{
        {"sha1", QString::fromLatin1(modpackSha1)}
    }).toJson(QJsonDocument::Indented);
    if (state.write(stateData) != stateData.size() || !state.commit()) {
        fail("Nie można zapisać stanu modpacka: " + state.errorString());
        return false;
    }

    emit progressChanged(
        QString("Zaimportowano %1 plików konfiguracji modpacka.")
            .arg(copiedFiles));
    return true;
}

bool VanillaInstaller::syncPerformanceModFiles(
    const QStringList &activeFiles,
    const QStringList &keepExistingFiles)
{
    const QString registryPath =
        QDir(gameDirectory).filePath(".minilauncher-performance-mods.json");
    QStringList previouslyManaged;
    if (QFileInfo::exists(registryPath)) {
        QFile registry(registryPath);
        if (!registry.open(QIODevice::ReadOnly)) {
            fail("Nie można odczytać listy zainstalowanych modów: " +
                 registry.errorString());
            return false;
        }
        QJsonParseError parseError;
        const QJsonDocument document =
            QJsonDocument::fromJson(registry.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError ||
            !document.isArray()) {
            fail("Lista zainstalowanych modów jest uszkodzona.");
            return false;
        }
        for (const QJsonValue &value : document.array())
            previouslyManaged << value.toString();
    }

    // Mody dodane przez gracza przyciskiem „Dodaj mody z pliku” nigdy
    // nie są usuwane, nawet jeśli kiedyś były w paczce.
    const QSet<QString> userProtected = UserMods::protectedPaths(gameDirectory);
    QSet<QString> active;
    QSet<QString> keep;
    for (const QString &path : activeFiles)
        active.insert(path);
    for (const QString &path : keepExistingFiles)
        keep.insert(path);

    for (const QString &path : previouslyManaged) {
        const QString safePath = safeRelativePath(path);
        if (safePath.isEmpty() || !safePath.startsWith("mods/")) {
            fail("Lista zainstalowanych modów zawiera nieprawidłową ścieżkę.");
            return false;
        }
        if (active.contains(safePath) || keep.contains(safePath) ||
            userProtected.contains(safePath))
            continue;

        const QString filePath = QDir(gameDirectory).filePath(safePath);
        const QFileInfo fileInfo(filePath);
        if (fileInfo.isSymLink()) {
            fail("Nie można bezpiecznie usunąć starego moda: " + safePath);
            return false;
        }
        if (fileInfo.exists()) {
            const QString gameRoot =
                QFileInfo(gameDirectory).canonicalFilePath();
            const QString canonicalParent =
                QFileInfo(fileInfo.absolutePath()).canonicalFilePath();
            const QString parentRelative =
                safeRelativePath(QDir(gameRoot).relativeFilePath(
                    canonicalParent));
            if (gameRoot.isEmpty() || canonicalParent.isEmpty() ||
                parentRelative.isEmpty() ||
                parentRelative.startsWith("../")) {
                fail("Nie można bezpiecznie usunąć starego moda: " + safePath);
                return false;
            }
            if (!QFile::remove(filePath)) {
                fail("Nie można usunąć starej wersji moda: " + safePath);
                return false;
            }
        }
    }

    QJsonArray files;
    for (const QString &path : activeFiles) {
        const QString safePath = safeRelativePath(path);
        if (safePath.isEmpty() || !safePath.startsWith("mods/")) {
            fail("Lista aktualnych modów zawiera nieprawidłową ścieżkę.");
            return false;
        }
        files.append(safePath);
    }
    QSaveFile registry(registryPath);
    if (!registry.open(QIODevice::WriteOnly)) {
        fail("Nie można zapisać listy zainstalowanych modów: " +
             registry.errorString());
        return false;
    }
    const QByteArray data =
        QJsonDocument(files).toJson(QJsonDocument::Indented);
    if (registry.write(data) != data.size() || !registry.commit()) {
        fail("Nie można zapisać listy zainstalowanych modów: " +
             registry.errorString());
        return false;
    }
    return true;
}

void VanillaInstaller::resolvePerformanceMods()
{
    selectedModFiles.clear();
    updatedMods.clear();
    skippedMods.clear();
    performanceDownloads.clear();
    pendingModDependencies.clear();
    processedModProjects.clear();
    requestedModIndex = 0;
    emit progressChanged("Sprawdzanie modów na Modrinth...");
    resolveNextRequestedMod();
}

void VanillaInstaller::resolveNextRequestedMod()
{
    if (hasFailed)
        return;

    const auto &mods = performanceMods();

    if (requestedModIndex >= mods.size()) {
        resolveNextModDependency();
        return;
    }

    const PerformanceMod mod = mods.at(requestedModIndex++);
    emit progressChanged("Wyszukiwanie moda: " + mod.name + "...");

    QUrl url("https://api.modrinth.com/v2/project/" + mod.slug + "/version");
    QUrlQuery query;
    query.addQueryItem("game_versions",
                       QJsonDocument(QJsonArray{selectedGameVersion})
                           .toJson(QJsonDocument::Compact));
    query.addQueryItem("loaders",
                       QJsonDocument(QJsonArray{"fabric"})
                           .toJson(QJsonDocument::Compact));
    url.setQuery(query);

    fetchJsonDocument(url, [this, mod](const QJsonDocument &document) {
        if (!document.isArray()) {
            fail("Modrinth zwrócił nieprawidłową listę wersji dla " +
                 mod.name + ".");
            return;
        }

        QJsonObject compatibleVersion;
        for (const QJsonValue &value : document.array()) {
            const QJsonObject candidate = value.toObject();
            const QJsonArray gameVersions =
                candidate.value("game_versions").toArray();
            const QJsonArray loaders = candidate.value("loaders").toArray();
            bool supportsGame = false;
            bool supportsFabric = false;
            for (const QJsonValue &game : gameVersions)
                supportsGame |= game.toString() == selectedGameVersion;
            for (const QJsonValue &loader : loaders)
                supportsFabric |= loader.toString() == "fabric";
            if (supportsGame && supportsFabric) {
                if (compatibleVersion.isEmpty())
                    compatibleVersion = candidate;
                if (candidate.value("version_type").toString() == "release") {
                    compatibleVersion = candidate;
                    break;
                }
            }
        }

        if (compatibleVersion.isEmpty()) {
            skippedMods << mod.name;
        } else if (addModrinthVersion(compatibleVersion, mod.name, true)) {
            processedModProjects.insert(mod.slug);
            processedModProjects.insert(
                compatibleVersion.value("project_id").toString());
            resolveModDependencies(
                compatibleVersion.value("dependencies").toArray());
        }

        if (!hasFailed)
            resolveNextRequestedMod();
    });
}

void VanillaInstaller::resolveModDependencies(const QJsonArray &dependencies)
{
    for (const QJsonValue &value : dependencies) {
        const QJsonObject dependency = value.toObject();
        if (dependency.value("dependency_type").toString() != "required")
            continue;
        const QString projectId = dependency.value("project_id").toString();
        const QString versionId = dependency.value("version_id").toString();
        if (projectId.isEmpty() && versionId.isEmpty())
            continue;
        const QString key =
            projectId.isEmpty() ? "version:" + versionId : projectId;
        if (!processedModProjects.contains(key))
            pendingModDependencies.enqueue(dependency);
    }
}

void VanillaInstaller::resolveNextModDependency()
{
    if (hasFailed)
        return;

    if (pendingModDependencies.isEmpty()) {
        if (!skippedMods.isEmpty())
            emit modsSkipped(skippedMods);
        emit progressChanged("Pobieranie wybranych modów...");
        performanceModsNeedUpdate = !performanceDownloads.isEmpty();
        runDownloads(std::move(performanceDownloads), [this]() {
            finishModInstallation();
        });
        return;
    }

    const QJsonObject dependency = pendingModDependencies.dequeue();
    const QString projectId = dependency.value("project_id").toString();
    const QString versionId = dependency.value("version_id").toString();
    const QString key =
        projectId.isEmpty() ? "version:" + versionId : projectId;
    if (processedModProjects.contains(key)) {
        resolveNextModDependency();
        return;
    }
    processedModProjects.insert(key);

    QUrl url;
    if (!versionId.isEmpty()) {
        url = QUrl("https://api.modrinth.com/v2/version/" + versionId);
    } else {
        url = QUrl("https://api.modrinth.com/v2/project/" + projectId +
                   "/version");
        QUrlQuery query;
        query.addQueryItem("game_versions",
                           QJsonDocument(QJsonArray{selectedGameVersion})
                               .toJson(QJsonDocument::Compact));
        query.addQueryItem("loaders",
                           QJsonDocument(QJsonArray{"fabric"})
                               .toJson(QJsonDocument::Compact));
        url.setQuery(query);
    }

    fetchJsonDocument(url, [this, projectId, versionId](const QJsonDocument &doc) {
        QJsonObject modVersion;
        if (doc.isObject()) {
            modVersion = doc.object();
        } else if (doc.isArray()) {
            for (const QJsonValue &value : doc.array()) {
                const QJsonObject candidate = value.toObject();
                bool compatible = candidate.value("game_versions").toArray()
                                      .contains(selectedGameVersion);
                compatible &= candidate.value("loaders").toArray()
                                  .contains("fabric");
                if (compatible) {
                    modVersion = candidate;
                    break;
                }
            }
        }

        const QString label = projectId.isEmpty()
                                  ? "Zależność " + versionId
                                  : "Zależność " + projectId;
        if (modVersion.isEmpty() ||
            !addModrinthVersion(modVersion, label, false)) {
            skippedMods << label;
        } else {
            resolveModDependencies(
                modVersion.value("dependencies").toArray());
        }
        resolveNextModDependency();
    });
}

bool VanillaInstaller::addModrinthVersion(const QJsonObject &modVersion,
                                           const QString &label,
                                           bool reportMissing)
{
    bool supportsGame = false;
    bool supportsFabric = false;
    for (const QJsonValue &game :
         modVersion.value("game_versions").toArray()) {
        supportsGame |= game.toString() == selectedGameVersion;
    }
    for (const QJsonValue &loader : modVersion.value("loaders").toArray()) {
        supportsFabric |= loader.toString() == "fabric";
    }
    if (!supportsGame || !supportsFabric) {
        if (reportMissing)
            skippedMods << label;
        return false;
    }

    const QJsonArray files = modVersion.value("files").toArray();
    QJsonObject selectedFile;
    for (const QJsonValue &value : files) {
        const QJsonObject file = value.toObject();
        if (file.value("primary").toBool() &&
            file.value("filename").toString().endsWith(
                ".jar", Qt::CaseInsensitive)) {
            selectedFile = file;
            break;
        }
    }
    if (selectedFile.isEmpty()) {
        for (const QJsonValue &value : files) {
            const QJsonObject file = value.toObject();
            if (file.value("filename").toString().endsWith(
                    ".jar", Qt::CaseInsensitive)) {
                selectedFile = file;
                break;
            }
        }
    }
    if (selectedFile.isEmpty()) {
        if (reportMissing)
            skippedMods << label;
        return false;
    }

    const QString filename =
        QFileInfo(selectedFile.value("filename").toString()).fileName();
    const QString relativePath = safeRelativePath("mods/" + filename);
    const QUrl downloadUrl(selectedFile.value("url").toString());
    if (relativePath.isEmpty() || !downloadUrl.isValid() ||
        downloadUrl.scheme() != "https") {
        fail("Modrinth podał nieprawidłowy plik moda: " + label);
        return false;
    }

    const QJsonObject hashes = selectedFile.value("hashes").toObject();
    const QByteArray sha1 = hashes.value("sha1").toString().toLatin1();
    if (sha1.size() != 40) {
        fail("Modrinth nie podał poprawnej sumy SHA-1 dla moda: " + label);
        return false;
    }

    QJsonObject downloadInfo = selectedFile;
    downloadInfo.insert("path", relativePath);
    downloadInfo.insert("sha1", QString::fromLatin1(sha1));

    const QString destination = QDir(gameDirectory).filePath(relativePath);
    // Plik gracza (biała lista) albo mod, który gracz podmienił swoim —
    // nie pobieramy i nie nadpisujemy.
    if (UserMods::replacedPaths(gameDirectory).contains(relativePath))
        return true;
    if (UserMods::protectedPaths(gameDirectory).contains(relativePath)) {
        selectedModFiles << filename;
        return true;
    }
    const bool fileExisted = QFileInfo::exists(destination);
    const bool alreadyCurrent = fileExisted &&
        cachedSha1(destination) == sha1.toLower();
    if (!addDownload(performanceDownloads, downloadInfo))
        return false;

    if (!alreadyCurrent) {
        const QString versionNumber =
            modVersion.value("version_number").toString();
        updatedMods << QString("%1 — %2 (%3)")
                           .arg(label,
                                fileExisted ? "aktualizacja" : "instalacja",
                                versionNumber);
    }
    selectedModFiles << filename;
    return true;
}

void VanillaInstaller::finishModInstallation()
{
    if (hasFailed)
        return;
    QStringList activeFiles;
    for (const QString &filename : selectedModFiles)
        activeFiles << "mods/" + filename;
    if (!syncPerformanceModFiles(activeFiles))
        return;

    if (!updatedMods.isEmpty())
        emit modsUpdated(updatedMods);

    if (!performanceModsNeedUpdate) {
        emit progressChanged(
            selectedModFiles.isEmpty()
                ? "Nie znaleziono dostępnych modów. Uruchamianie Fabric..."
                : "Mody są już aktualne. Uruchamianie Fabric...");
    } else {
        emit progressChanged(
            QString("Zaktualizowano lub pobrano %1 plików modów. "
                    "Uruchamianie Fabric...")
                .arg(selectedModFiles.size()));
    }
    finishInstallation();
}

QString VanillaInstaller::hashCachePath() const
{
    return QDir(gameDirectory).filePath(".minlaucher-hashes.json");
}

void VanillaInstaller::loadHashCache()
{
    if (hashCacheLoaded)
        return;
    hashCacheLoaded = true;
    QFile file(hashCachePath());
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject entries = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
        const QJsonObject entry = it.value().toObject();
        const QByteArray sha1 = entry.value("sha1").toString().toLatin1();
        if (sha1.size() != 40)
            continue;
        hashCache.insert(it.key(),
                         {entry.value("size").toVariant().toLongLong(),
                          entry.value("modified").toVariant().toLongLong(),
                          sha1});
    }
}

void VanillaInstaller::saveHashCache()
{
    if (!hashCacheDirty)
        return;
    hashCacheDirty = false;
    QJsonObject entries;
    for (auto it = hashCache.constBegin(); it != hashCache.constEnd(); ++it) {
        if (!QFileInfo::exists(QDir(gameDirectory).filePath(it.key())))
            continue;
        entries.insert(it.key(),
                       QJsonObject{{"size", it->size},
                                   {"modified", it->modified},
                                   {"sha1", QString::fromLatin1(it->sha1)}});
    }
    QSaveFile file(hashCachePath());
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(entries).toJson(QJsonDocument::Compact));
    file.commit();
}

QByteArray VanillaInstaller::cachedSha1(const QString &path)
{
    // Wynik SHA-1 zapamiętujemy razem z rozmiarem i datą modyfikacji pliku.
    // Dopóki plik się nie zmienił, kolejne uruchomienia nie czytają go
    // ponownie z dysku.
    loadHashCache();
    const QFileInfo info(path);
    if (!info.exists())
        return {};
    const QString key = QDir(gameDirectory).relativeFilePath(
        info.absoluteFilePath());
    const qint64 modified = info.lastModified().toMSecsSinceEpoch();
    const auto it = hashCache.constFind(key);
    if (it != hashCache.constEnd() && it->size == info.size() &&
        it->modified == modified) {
        return it->sha1;
    }
    const QByteArray sha1 = sha1ForFile(path);
    if (!sha1.isEmpty()) {
        hashCache.insert(key, {info.size(), modified, sha1});
        hashCacheDirty = true;
    }
    return sha1;
}

void VanillaInstaller::rememberSha1(const QString &path, const QByteArray &sha1)
{
    loadHashCache();
    const QFileInfo info(path);
    if (!info.exists() || sha1.size() != 40)
        return;
    hashCache.insert(QDir(gameDirectory).relativeFilePath(
                         info.absoluteFilePath()),
                     {info.size(), info.lastModified().toMSecsSinceEpoch(),
                      sha1});
    hashCacheDirty = true;
}

void VanillaInstaller::reportDownloadProgress(bool force)
{
    // Przy tysiącach małych assetów sygnał na każdy plik zalewał GUI
    // aktualizacjami. Teraz raportujemy co ~120 ms.
    if (!force && progressThrottle.isValid() &&
        progressThrottle.elapsed() < ProgressIntervalMs) {
        return;
    }
    progressThrottle.start();
    if (downloadTotalBytes > 0) {
        constexpr double Megabyte = 1024.0 * 1024.0;
        emit downloadProgressChanged(
            static_cast<int>(downloadedBytes * 1000 / downloadTotalBytes),
            1000);
        QString text = QString("%1: %2 / %3 MB")
                           .arg(downloadLabel)
                           .arg(downloadedBytes / Megabyte, 0, 'f', 1)
                           .arg(downloadTotalBytes / Megabyte, 0, 'f', 1);
        const qint64 elapsed = downloadClock.elapsed();
        if (elapsed > 500) {
            text += QString(" • %1 MB/s")
                        .arg(downloadedBytes / Megabyte * 1000.0 / elapsed,
                             0, 'f', 1);
        }
        emit progressChanged(text);
        return;
    }
    emit downloadProgressChanged(completedDownloads, totalDownloads);
    QString text = QString("Pobieranie plików: %1 / %2")
                       .arg(completedDownloads)
                       .arg(totalDownloads);
    const double megabytes = downloadedBytes / (1024.0 * 1024.0);
    if (megabytes >= 0.1) {
        text += QString(" • %1 MB").arg(megabytes, 0, 'f', 1);
        const qint64 elapsed = downloadClock.isValid() ? downloadClock.elapsed()
                                                       : 0;
        if (elapsed > 500) {
            text += QString(" • %1 MB/s")
                        .arg(megabytes * 1000.0 / elapsed, 0, 'f', 1);
        }
    }
    emit progressChanged(text);
}

QByteArray VanillaInstaller::sha1ForFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QCryptographicHash hash(QCryptographicHash::Sha1);
    while (!file.atEnd()) {
        const QByteArray data = file.read(1024 * 1024);
        if (data.isEmpty() && file.error() != QFile::NoError)
            return {};
        hash.addData(data);
    }
    return hash.result().toHex();
}

QString VanillaInstaller::offlineUuid(const QString &name)
{
    QByteArray bytes = QCryptographicHash::hash(
        ("OfflinePlayer:" + name).toUtf8(), QCryptographicHash::Md5);
    bytes[6] = static_cast<char>((bytes.at(6) & 0x0f) | 0x30);
    bytes[8] = static_cast<char>((bytes.at(8) & 0x3f) | 0x80);
    const QString hex = QString::fromLatin1(bytes.toHex());
    return hex.left(8) + hex.mid(8, 4) + hex.mid(12, 4) +
           hex.mid(16, 4) + hex.mid(20);
}
