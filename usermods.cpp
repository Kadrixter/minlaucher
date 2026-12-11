#include "usermods.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>

namespace
{
QString whitelistPath(const QString &gameDirectory)
{
    return QDir(gameDirectory).filePath(".minilauncher-user-mods.json");
}

QString idCachePath(const QString &gameDirectory)
{
    return QDir(gameDirectory).filePath(".minilauncher-mod-ids.json");
}

QJsonObject readJsonObject(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool writeJsonObject(const QString &path, const QJsonObject &object)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Indented);
    return file.write(data) == data.size() && file.commit();
}

QByteArray extractFromJar(const QString &jarPath, const QString &entry)
{
    // Windowsowy tar (bsdtar) czyta też archiwa ZIP, a .jar to ZIP.
    QProcess process;
    process.start("tar", {"-xOf", jarPath, entry});
    if (!process.waitForStarted(3000) || !process.waitForFinished(10000) ||
        process.exitStatus() != QProcess::NormalExit ||
        process.exitCode() != 0) {
        return {};
    }
    return process.readAllStandardOutput();
}

QJsonObject entriesOf(const QString &gameDirectory)
{
    return readJsonObject(whitelistPath(gameDirectory))
        .value("mods").toObject();
}
} // namespace

namespace UserMods
{
ModInfo readModInfo(const QString &jarPath)
{
    ModInfo info;
    QByteArray data = extractFromJar(jarPath, "fabric.mod.json");
    bool quilt = false;
    if (data.isEmpty()) {
        data = extractFromJar(jarPath, "quilt.mod.json");
        quilt = !data.isEmpty();
    }
    if (data.isEmpty())
        return info;

    // Część modów ma w JSON-ie znaki sterujące (np. tabulatory w opisie),
    // na których Qt się wykłada — zamieniamy je na spacje.
    for (char &c : data) {
        if (static_cast<unsigned char>(c) < 0x20 && c != '\n' && c != '\r')
            c = ' ';
    }
    QJsonObject root = QJsonDocument::fromJson(data).object();
    if (quilt)
        root = root.value("quilt_loader").toObject();
    info.id = root.value("id").toString();
    info.version = root.value("version").toString();
    info.name = quilt ? root.value("metadata").toObject()
                            .value("name").toString()
                      : root.value("name").toString();
    if (info.name.isEmpty())
        info.name = info.id;
    const QJsonObject depends = root.value("depends").toObject();
    for (auto it = depends.constBegin(); it != depends.constEnd(); ++it) {
        const QString id = it.key();
        if (id != "minecraft" && id != "java" && id != "fabricloader" &&
            id != "quilt_loader")
            info.depends << id;
    }
    if (quilt) {
        for (const QJsonValue &value : root.value("depends").toArray()) {
            const QString id = value.isString()
                                   ? value.toString()
                                   : value.toObject().value("id").toString();
            if (!id.isEmpty() && id != "minecraft" && id != "java" &&
                id != "quilt_loader")
                info.depends << id;
        }
    }
    const QJsonValue minecraft = depends.value("minecraft");
    if (minecraft.isString()) {
        info.minecraft = minecraft.toString();
    } else if (minecraft.isArray()) {
        QStringList ranges;
        for (const QJsonValue &value : minecraft.toArray())
            ranges << value.toString();
        info.minecraft = ranges.join(" / ");
    }
    info.valid = !info.id.isEmpty();
    return info;
}

QHash<QString, QString> installedModIds(const QString &gameDirectory)
{
    const QString cachePath = idCachePath(gameDirectory);
    const QJsonObject cache = readJsonObject(cachePath);
    QJsonObject updatedCache;
    QHash<QString, QString> ids;

    const QDir modsDirectory(QDir(gameDirectory).filePath("mods"));
    const QFileInfoList jars =
        modsDirectory.entryInfoList({"*.jar"}, QDir::Files, QDir::Name);
    for (const QFileInfo &jar : jars) {
        const QString stamp = QString("%1:%2").arg(jar.size()).arg(
            jar.lastModified().toMSecsSinceEpoch());
        QJsonObject entry = cache.value(jar.fileName()).toObject();
        if (entry.value("stamp").toString() != stamp) {
            const ModInfo info = readModInfo(jar.absoluteFilePath());
            entry = QJsonObject{{"stamp", stamp}, {"id", info.id},
                                {"version", info.version}};
        }
        updatedCache.insert(jar.fileName(), entry);
        const QString id = entry.value("id").toString();
        if (!id.isEmpty())
            ids.insert(id, jar.fileName());
    }
    if (updatedCache != cache)
        writeJsonObject(cachePath, updatedCache);
    return ids;
}

QSet<QString> protectedPaths(const QString &gameDirectory)
{
    QSet<QString> paths;
    const QJsonObject mods = entriesOf(gameDirectory);
    for (auto it = mods.constBegin(); it != mods.constEnd(); ++it)
        paths.insert(it.key());
    return paths;
}

QSet<QString> replacedPaths(const QString &gameDirectory)
{
    QSet<QString> paths;
    const QJsonObject mods = entriesOf(gameDirectory);
    for (auto it = mods.constBegin(); it != mods.constEnd(); ++it) {
        // Podmiana obowiązuje, póki plik gracza nadal istnieje.
        if (!QFileInfo::exists(QDir(gameDirectory).filePath(it.key())))
            continue;
        for (const QJsonValue &value :
             it.value().toObject().value("replaces").toArray()) {
            paths.insert(value.toString());
        }
    }
    return paths;
}

int count(const QString &gameDirectory)
{
    int total = 0;
    const QJsonObject mods = entriesOf(gameDirectory);
    for (auto it = mods.constBegin(); it != mods.constEnd(); ++it) {
        if (QFileInfo::exists(QDir(gameDirectory).filePath(it.key())))
            ++total;
    }
    return total;
}

bool addEntry(const QString &gameDirectory, const QString &relativePath,
              const ModInfo &info, const QString &replacedRelativePath)
{
    QJsonObject root = readJsonObject(whitelistPath(gameDirectory));
    QJsonObject mods = root.value("mods").toObject();

    // Wpisy, których plików już nie ma, wylatują przy okazji.
    for (const QString &key : mods.keys()) {
        if (!QFileInfo::exists(QDir(gameDirectory).filePath(key)))
            mods.remove(key);
    }

    QJsonArray replaces = mods.value(relativePath).toObject()
                              .value("replaces").toArray();
    if (!replacedRelativePath.isEmpty() &&
        !replaces.contains(replacedRelativePath)) {
        replaces.append(replacedRelativePath);
    }
    mods.insert(relativePath, QJsonObject{
        {"id", info.id},
        {"name", info.name},
        {"version", info.version},
        {"addedAt", QDateTime::currentDateTime().toString(Qt::ISODate)},
        {"replaces", replaces}
    });
    root.insert("mods", mods);
    return writeJsonObject(whitelistPath(gameDirectory), root);
}
} // namespace UserMods
