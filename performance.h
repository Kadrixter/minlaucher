#pragma once

#include <QString>
#include <QStringList>

// Wydajność gry: flagi JVM dobrane do wersji Javy, priorytet procesu
// i wybór mocnej karty graficznej przez Windows.
namespace Performance
{
// Flagi JVM pod Minecrafta (GC z krótkimi pauzami, stała sterta).
QStringList jvmArguments(int javaMajorVersion);

// Prosi Windows o kartę "wysokiej wydajności" dla tego pliku java(w).exe
// (to samo co Ustawienia > System > Ekran > Grafika).
void preferHighPerformanceGpu(const QString &javaExecutable);

// Podnosi priorytet procesu gry do "powyżej normalnego".
void raisePriority(qint64 processId);
} // namespace Performance
