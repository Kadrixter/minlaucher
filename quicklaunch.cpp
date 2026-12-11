// Szybki start: zapamiętuje konfiguracje, które przeszły pełne sprawdzenie
// (metadane, biblioteki, assety, Fabric, mody z Modrinth). Przy kolejnym
// uruchomieniu tej samej konfiguracji w ciągu doby sprawdzamy tylko, czy
// potrzebne pliki istnieją, i od razu startujemy grę — bez sieci.
// Pełne sprawdzenie wraca: raz na dobę, po awarii gry, po zmianie
// ustawień (wersja, Fabric, mody, modpack) albo przy Shift+klik na „Graj”.

#include "vanillainstaller.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>

namespace
{
constexpr qint64 QuickLaunchMaxAgeMs = 24LL * 60 * 60 * 1000;

bool isPlainRelativePath(const QString &path)
{
    const QString cleaned = QDir::cleanPath(path);
    return !cleaned.isEmpty() && cleaned != "." && cleaned != ".." &&
           !cleaned.startsWith("../") && !QDir::isAbsolutePath(cleaned) &&
           !cleaned.contains(':');
}

QJsonObject readQuickLaunchFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}
} // namespace

void VanillaInstaller::setPerformanceModsEnabled(bool enabled)
{
    performanceModsEnabled = enabled;
}

void VanillaInstaller::setForceFullCheck(bool force)
{
    forceFullCheck = force;
}

QString VanillaInstaller::quickLaunchPath(const QString &gameDirectory)
{
    return QDir(gameDirectory).filePath(".minilauncher-quick-launch.json");
}

void VanillaInstaller::invalidateQuickLaunch(const QString &gameDirectory)
{
    QFile::remove(quickLaunchPath(gameDirectory));
}

QString VanillaInstaller::quickLaunchKey() const
{
    QString mode = "vanilla";
    if (useFabric && !modpackPath.isEmpty()) {
        const QFileInfo pack(modpackPath);
        mode = QString("pack:%1:%2:%3")
                   .arg(pack.absoluteFilePath())
                   .arg(pack.size())
                   .arg(pack.lastModified().toMSecsSinceEpoch());
    } else if (useFabric) {
        mode = performanceModsEnabled ? "fabric+mods" : "fabric";
    }
    return selectedGameVersion + "|" + mode;
}

bool VanillaInstaller::tryQuickLaunch()
{
    if (forceFullCheck)
        return false;

    const QJsonObject entry =
        readQuickLaunchFile(quickLaunchPath(gameDirectory))
            .value(quickLaunchKey()).toObject();
    if (entry.isEmpty())
        return false;

    const qint64 checkedAt = entry.value("checkedAt").toVariant().toLongLong();
    const qint64 age = QDateTime::currentMSecsSinceEpoch() - checkedAt;
    if (checkedAt <= 0 || age < 0 || age > QuickLaunchMaxAgeMs)
        return false;

    const QString runtimeId = entry.value("runtimeId").toString();
    if (runtimeId.isEmpty() || runtimeId.contains('/') ||
        runtimeId.contains('\\') || !isPlainRelativePath(runtimeId)) {
        return false;
    }

    // Wszystko liczymy na zmiennych lokalnych — jeśli czegoś brakuje,
    // pełna ścieżka startuje z nienaruszonym stanem.
    const QString runtimeDirectory =
        QDir(gameDirectory).filePath("versions/" + runtimeId);
    const QString runtimeJsonPath =
        QDir(runtimeDirectory).filePath(runtimeId + ".json");
    const QString runtimeJarPath =
        QDir(runtimeDirectory).filePath(runtimeId + ".jar");
    const QString runtimeNatives =
        QDir(runtimeDirectory).filePath(runtimeId + "-natives");

    QFile metadataFile(runtimeJsonPath);
    if (!metadataFile.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject metadata =
        QJsonDocument::fromJson(metadataFile.readAll()).object();
    if (metadata.value("id").toString() != runtimeId)
        return false;

    if (!QFileInfo::exists(runtimeJarPath))
        return false;
    for (const QString &library : requiredLibraryFiles(metadata)) {
        if (!QFileInfo::exists(library))
            return false;
    }
    if (entry.value("natives").toBool() &&
        !QFileInfo::exists(
            QDir(runtimeNatives).filePath(".minlaucher-natives"))) {
        return false;
    }

    const QString indexName = entry.value("assetsIndex").toString();
    if (indexName.isEmpty() ||
        !QFileInfo::exists(QDir(assetsRoot).filePath(
            "indexes/" + indexName + ".json"))) {
        return false;
    }
    const QString assetsPath = entry.value("assetsPath").toString();
    if (assetsPath.isEmpty() || !QFileInfo(assetsPath).isDir())
        return false;

    for (const QJsonValue &value : entry.value("files").toArray()) {
        const QString relative = value.toString();
        if (!isPlainRelativePath(relative) ||
            !QFileInfo::exists(QDir(gameDirectory).filePath(relative))) {
            return false;
        }
    }

    version = runtimeId;
    versionDirectory = runtimeDirectory;
    versionJsonPath = runtimeJsonPath;
    clientJarPath = runtimeJarPath;
    nativesDirectory = runtimeNatives;
    versionMetadata = metadata;
    assetsIndexName = indexName;
    gameAssetsPath = assetsPath;
    modChoiceMade = true;
    quickLaunched = true;

    const qint64 hours = age / (60LL * 60 * 1000);
    emit progressChanged(
        QString("Szybki start: pliki sprawdzone %1. Shift+klik = pełne "
                "sprawdzenie.")
            .arg(hours < 1 ? QString("przed chwilą")
                           : QString("%1 h temu").arg(hours)));
    emit downloadProgressChanged(1, 1);
    // Asynchronicznie, żeby launcher zdążył obsłużyć powrót ze start().
    QTimer::singleShot(0, this, [this]() {
        if (!hasFailed)
            finishInstallation();
    });
    return true;
}

void VanillaInstaller::rememberQuickLaunch()
{
    QJsonArray files;
    if (useFabric && !modpackPath.isEmpty()) {
        for (const QString &path : modpackFilePaths)
            files.append(path);
    } else if (useFabric) {
        for (const QString &filename : selectedModFiles)
            files.append("mods/" + filename);
    }

    const QJsonObject entry{
        {"runtimeId", version},
        {"assetsIndex", assetsIndexName},
        {"assetsPath", gameAssetsPath},
        {"natives", usesNativeArchives},
        {"files", files},
        {"checkedAt", QDateTime::currentMSecsSinceEpoch()}
    };

    const QString path = quickLaunchPath(gameDirectory);
    QJsonObject all = readQuickLaunchFile(path);
    all.insert(quickLaunchKey(), entry);
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(all).toJson(QJsonDocument::Indented));
        file.commit();
    }
}
