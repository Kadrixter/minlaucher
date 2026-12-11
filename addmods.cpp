// Przycisk „Dodaj mody z pliku”: kopiuje wybrane .jar do folderu mods
// i zapisuje je na białej liście (UserMods), żeby synchronizacja paczki
// ani modów wydajnościowych nigdy ich nie usunęła ani nie nadpisała.

#include "launcher.h"
#include "usermods.h"
#include "vanillainstaller.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QStandardPaths>

namespace
{
QString gameDirectory()
{
    return QDir(QStandardPaths::writableLocation(
                    QStandardPaths::AppDataLocation))
        .filePath(".minecraft");
}

// Zależności, które dostarcza sam Fabric / Fabric API (moduły fabric-*).
bool isProvidedByLoader(const QString &id)
{
    return id == "fabric" || id.startsWith("fabric-") ||
           id == "fabricloader" || id == "minecraft" || id == "java";
}
} // namespace

void Launcher::updateUserModsLabel()
{
    if (!userModsLabel)
        return;
    const int total = UserMods::count(gameDirectory());
    userModsLabel->setText(total == 0
                               ? QString("Brak własnych modów")
                               : QString("Twoje mody: %1").arg(total));
}

void Launcher::addModsFromFiles()
{
    if (installer || minecraftProcess)
        return;

    QString startDirectory =
        QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QStringList files = QFileDialog::getOpenFileNames(
        this, "Dodaj mody z pliku", startDirectory,
        "Mody Fabric (*.jar);;Wszystkie pliki (*)");
    if (files.isEmpty())
        return;

    const QString gameDir = gameDirectory();
    const QString modsDirectory = QDir(gameDir).filePath("mods");
    if (!QDir().mkpath(modsDirectory)) {
        QMessageBox::warning(this, "Dodaj mody",
                             "Nie można utworzyć folderu mods:\n" +
                                 QDir::toNativeSeparators(modsDirectory));
        return;
    }

    setStatus("Sprawdzanie modów w folderze...");
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QHash<QString, QString> installed = UserMods::installedModIds(gameDir);
    QApplication::restoreOverrideCursor();

    QStringList added;
    QStringList replaced;
    QStringList skipped;
    QStringList missingDependencies;
    bool replacedAny = false;

    for (const QString &source : files) {
        const QFileInfo sourceInfo(source);
        const QString fileName = sourceInfo.fileName();
        const UserMods::ModInfo info = UserMods::readModInfo(source);
        if (!info.valid) {
            skipped << fileName + " (to nie jest mod Fabric)";
            continue;
        }

        const QString target = QDir(modsDirectory).filePath(fileName);
        const bool sameFile =
            QFileInfo(target).canonicalFilePath() ==
            sourceInfo.canonicalFilePath();

        // Ten sam mod (to samo id) w innym pliku = dwie wersje naraz,
        // Fabric by się wysypał. Pytamy o podmianę.
        QString replacedRelative;
        const QString existing = installed.value(info.id);
        if (!existing.isEmpty() && existing != fileName) {
            const auto answer = QMessageBox::question(
                this, "Ten mod już jest",
                QString("W folderze mods jest już %1:\n%2\n\n"
                        "Zastąpić go plikiem %3 (wersja %4)?\n"
                        "Stary plik trafi do folderu mods-zastapione.")
                    .arg(info.name, existing, fileName, info.version),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            if (answer != QMessageBox::Yes) {
                skipped << fileName + " (zostawiono " + existing + ")";
                continue;
            }
            const QString backupDirectory =
                QDir(gameDir).filePath("mods-zastapione");
            QDir().mkpath(backupDirectory);
            const QString backup = QDir(backupDirectory).filePath(existing);
            QFile::remove(backup);
            if (!QFile::rename(QDir(modsDirectory).filePath(existing),
                               backup)) {
                skipped << fileName + " (nie da się przenieść " + existing +
                               " — gra jest włączona?)";
                continue;
            }
            replacedRelative = "mods/" + existing;
            replaced << existing + " -> " + fileName;
            replacedAny = true;
        }

        if (!sameFile) {
            if (QFileInfo::exists(target) && !QFile::remove(target)) {
                skipped << fileName + " (plik w mods jest zablokowany)";
                continue;
            }
            if (!QFile::copy(source, target)) {
                skipped << fileName + " (nie udało się skopiować)";
                continue;
            }
        }

        UserMods::addEntry(gameDir, "mods/" + fileName, info,
                           replacedRelative);
        installed.insert(info.id, fileName);
        added << QString("%1 %2").arg(info.name, info.version);

        for (const QString &dependency : info.depends) {
            if (!isProvidedByLoader(dependency) &&
                !installed.contains(dependency)) {
                missingDependencies << info.name + " wymaga: " + dependency;
            }
        }
    }

    // Podmieniony mod z paczki zmienia zestaw plików, więc następny start
    // robi pełne sprawdzenie (z pominięciem podmienionych plików).
    if (replacedAny)
        VanillaInstaller::invalidateQuickLaunch(gameDir);
    updateUserModsLabel();

    QString summary;
    if (!added.isEmpty())
        summary += "Dodano (chronione przed usunięciem):\n" +
                   added.join("\n") + "\n\n";
    if (!replaced.isEmpty())
        summary += "Zastąpiono:\n" + replaced.join("\n") + "\n\n";
    if (!missingDependencies.isEmpty())
        summary += "Może brakować zależności (sprawdź na Modrinth):\n" +
                   missingDependencies.join("\n") + "\n\n";
    if (!skipped.isEmpty())
        summary += "Pominięto:\n" + skipped.join("\n");

    setStatus(added.isEmpty()
                  ? QString("Nie dodano żadnego moda.")
                  : QString("Dodano %1 mod(y) do folderu mods. :]")
                        .arg(added.size()));
    QMessageBox::information(this, "Dodaj mody", summary.trimmed());
}
