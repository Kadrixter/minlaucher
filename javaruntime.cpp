// Automatyczna instalacja Javy: gdy w systemie nie ma wersji wymaganej przez
// wybranego Minecrafta, pobieramy oficjalne środowisko od Mojang (to samo,
// którego używa oficjalny launcher) do .minecraft/runtime/java-<wersja>.
// Nic nie jest instalowane globalnie, więc nie trzeba uprawnień admina.
// Plik-znacznik powstaje na końcu — przerwane pobieranie jest wznawiane.

#include "vanillainstaller.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSysInfo>
#include <utility>

namespace
{
const char RuntimeIndexUrl[] =
    "https://launchermeta.mojang.com/v1/products/java-runtime/"
    "2ec0cc96c44e5a76b9c8b7c39df7210883d12871/all.json";
const char MarkerName[] = ".minlaucher-java";

QString runtimeRelativePath(int majorVersion)
{
    return QString("runtime/java-%1").arg(majorVersion);
}

QString executableInRuntime()
{
#ifdef Q_OS_WIN
    return "bin/javaw.exe";
#elif defined(Q_OS_MACOS)
    return "jre.bundle/Contents/Home/bin/java";
#else
    return "bin/java";
#endif
}

// Nazwy platform w indeksie Mojang, od najlepiej pasującej.
QStringList runtimePlatforms()
{
    const QString cpu = QSysInfo::currentCpuArchitecture();
#ifdef Q_OS_WIN
    if (cpu == "arm64")
        return {"windows-arm64", "windows-x64"};
    if (cpu == "x86_64")
        return {"windows-x64"};
    return {"windows-x86"};
#elif defined(Q_OS_MACOS)
    if (cpu == "arm64")
        return {"mac-os-arm64", "mac-os"};
    return {"mac-os"};
#else
    if (cpu == "x86_64")
        return {"linux"};
    if (cpu == "i386")
        return {"linux-i386"};
    return {};
#endif
}

// Ścieżka pliku wewnątrz katalogu Javy; pusta, gdy z niego wychodzi.
QString insideRuntime(const QString &root, const QString &path)
{
    const QString cleaned = QDir::cleanPath(root + "/" + path);
    return cleaned.startsWith(root + "/") ? cleaned : QString();
}
} // namespace

QString VanillaInstaller::bundledJavaExecutable(int majorVersion) const
{
    const QDir root(
        QDir(gameDirectory).filePath(runtimeRelativePath(majorVersion)));
    const QFileInfo executable(root.filePath(executableInRuntime()));
    if (!QFileInfo::exists(root.filePath(MarkerName)) ||
        !executable.isExecutable()) {
        return {};
    }
    return executable.absoluteFilePath();
}

void VanillaInstaller::installJava(int majorVersion,
                                   std::function<void()> callback)
{
    if (javaInstallAttempted) {
        fail(QString("Nie udało się przygotować Javy %1.").arg(majorVersion));
        return;
    }
    javaInstallAttempted = true;

    // Stare wersje nie podają komponentu — wymagają Javy 8.
    const QString component = versionMetadata.value("javaVersion").toObject()
                                  .value("component").toString("jre-legacy");
    emit downloadProgressChanged(0, 1);
    emit progressChanged(
        QString("Brak Javy %1 — szukam wersji do pobrania...")
            .arg(majorVersion));

    fetchJson(QUrl(RuntimeIndexUrl),
              [this, majorVersion, component,
               callback = std::move(callback)](const QJsonObject &index) {
        QString manifestUrl;
        for (const QString &platform : runtimePlatforms()) {
            const QJsonArray builds = index.value(platform).toObject()
                                          .value(component).toArray();
            manifestUrl = builds.isEmpty()
                              ? QString()
                              : builds.first().toObject().value("manifest")
                                    .toObject().value("url").toString();
            if (!manifestUrl.isEmpty())
                break;
        }
        if (!manifestUrl.startsWith("https://")) {
            fail(QString("Ta wersja Minecrafta wymaga Javy %1 lub nowszej, "
                         "a nie ma jej do automatycznego pobrania na ten "
                         "system. Zainstaluj ją ręcznie i spróbuj ponownie.")
                     .arg(majorVersion));
            return;
        }
        fetchJson(QUrl(manifestUrl),
                  [this, majorVersion, callback](const QJsonObject &manifest) {
            downloadJavaFiles(majorVersion, manifest.value("files").toObject(),
                              callback);
        });
    });
}

void VanillaInstaller::downloadJavaFiles(int majorVersion,
                                         const QJsonObject &files,
                                         std::function<void()> callback)
{
    const QString root = runtimeRelativePath(majorVersion);
    queuedPaths.clear();
    QVector<Download> downloads;
    QStringList executables;
    QVector<std::pair<QString, QString>> links;

    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const QJsonObject entry = it.value().toObject();
        const QString type = entry.value("type").toString();
        const QString path = insideRuntime(root, it.key());
        if (path.isEmpty()) {
            fail("Lista plików Javy zawiera nieprawidłową ścieżkę.");
            return;
        }
        if (type == "file") {
            const QJsonObject raw = entry.value("downloads").toObject()
                                        .value("raw").toObject();
            if (!addDownload(downloads, raw, path))
                return;
            if (entry.value("executable").toBool())
                executables << QDir(gameDirectory).filePath(path);
        } else if (type == "link") {
            const QString target = entry.value("target").toString();
            const QString folder =
                path.mid(root.size() + 1).section('/', 0, -2);
            if (QDir::isAbsolutePath(target) ||
                insideRuntime(root, folder + "/" + target).isEmpty()) {
                fail("Lista plików Javy zawiera nieprawidłowe dowiązanie.");
                return;
            }
            links.push_back({QDir(gameDirectory).filePath(path), target});
        }
    }
    if (executables.isEmpty() && downloads.isEmpty()) {
        fail("Lista plików Javy jest pusta.");
        return;
    }

    // Jeden plik Javy waży tyle co setki pozostałych, więc pasek postępu
    // liczymy tu w bajtach, a nie w sztukach.
    downloadLabel = QString("Pobieranie Javy %1").arg(majorVersion);
    downloadTotalBytes = 0;
    for (const Download &download : downloads)
        downloadTotalBytes += qMax<qint64>(0, download.size);

    runDownloads(std::move(downloads),
                 [this, majorVersion, root, executables, links,
                  callback = std::move(callback)]() {
        downloadLabel.clear();
        downloadTotalBytes = 0;
        emit progressChanged(
            QString("Instalowanie Javy %1...").arg(majorVersion));

#ifndef Q_OS_WIN
        for (const QString &path : executables) {
            QFile::setPermissions(
                path, QFile::permissions(path) | QFileDevice::ExeOwner |
                          QFileDevice::ExeGroup | QFileDevice::ExeOther);
        }
        for (const auto &link : links) {
            QDir().mkpath(QFileInfo(link.first).absolutePath());
            QFile::remove(link.first);
            if (!QFile::link(link.second, link.first)) {
                fail("Nie można utworzyć dowiązania Javy: " + link.first);
                return;
            }
        }
#endif

        QSaveFile marker(QDir(gameDirectory).filePath(root + "/" + MarkerName));
        if (!marker.open(QIODevice::WriteOnly) ||
            marker.write(QByteArray::number(majorVersion)) < 0 ||
            !marker.commit()) {
            fail("Nie można dokończyć instalacji Javy: " +
                 marker.errorString());
            return;
        }
        callback();
    });
}
