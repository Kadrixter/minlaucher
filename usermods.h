#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

// Mody dodane ręcznie przez gracza (przycisk „Dodaj mody z pliku”).
// Trzymamy je na białej liście w .minecraft\.minilauncher-user-mods.json,
// żeby synchronizacja paczki / modów wydajnościowych nigdy ich nie usunęła
// ani nie nadpisała. Jeśli gracz podmienił mod z paczki na swoją wersję,
// stary plik trafia na listę „replaces” i nie jest pobierany ponownie.
namespace UserMods
{
struct ModInfo
{
    QString id;
    QString name;
    QString version;
    QString minecraft; // wymaganie "depends.minecraft", jeśli jest
    QStringList depends; // identyfikatory wymaganych modów
    bool valid = false;
};

// Czyta fabric.mod.json (albo quilt.mod.json) ze środka pliku .jar.
ModInfo readModInfo(const QString &jarPath);

// Identyfikatory modów leżących w folderze mods: id -> nazwa pliku.
// Wynik cache'owany (rozmiar + data pliku), więc kolejne wywołania są szybkie.
QHash<QString, QString> installedModIds(const QString &gameDirectory);

// Ścieżki "mods/plik.jar" chronione przed usunięciem i nadpisaniem.
QSet<QString> protectedPaths(const QString &gameDirectory);

// Ścieżki "mods/plik.jar" z paczki, które gracz zastąpił własną wersją.
QSet<QString> replacedPaths(const QString &gameDirectory);

// Liczba aktualnie chronionych modów gracza.
int count(const QString &gameDirectory);

// Zapisuje mod na białej liście (relativePath = "mods/plik.jar").
bool addEntry(const QString &gameDirectory, const QString &relativePath,
              const ModInfo &info, const QString &replacedRelativePath);
} // namespace UserMods
