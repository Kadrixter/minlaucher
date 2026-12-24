#include "performance.h"

#include <QDir>
#include <QSettings>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Performance
{
QStringList jvmArguments(int javaMajorVersion)
{
    QStringList arguments;
    if (javaMajorVersion >= 21) {
        // Generacyjny ZGC: pauzy GC rzędu 1 ms zamiast kilkudziesięciu,
        // czyli koniec przycięć co kilka sekund przy dużej liczbie modów.
        arguments << "-XX:+UseZGC";
        if (javaMajorVersion < 23)
            arguments << "-XX:+ZGenerational";
    } else if (javaMajorVersion >= 9) {
        // G1NewSizePercent jest eksperymentalne: bez odblokowania (wcześniej
        // na liście) Java 9-20 odmawia startu.
        arguments << "-XX:+UnlockExperimentalVMOptions"
                  << "-XX:+UseG1GC"
                  << "-XX:MaxGCPauseMillis=37"
                  << "-XX:+ParallelRefProcEnabled"
                  << "-XX:G1NewSizePercent=23"
                  << "-XX:G1ReservePercent=20"
                  << "-XX:G1HeapRegionSize=16M";
    } else {
        arguments << "-XX:+UseG1GC" << "-XX:MaxGCPauseMillis=50";
    }

    // Java 25: mniejsze nagłówki obiektów = mniej RAM i lepszy cache CPU.
    if (javaMajorVersion >= 25)
        arguments << "-XX:+UseCompactObjectHeaders";

    // Mody/biblioteki wołające System.gc() nie wymuszą pełnego sprzątania.
    arguments << "-XX:+DisableExplicitGC"
              // Bez zapisu statystyk JVM do pliku w %TEMP% (mniej I/O).
              << "-XX:+PerfDisableSharedMem";
    return arguments;
}

void preferHighPerformanceGpu(const QString &javaExecutable)
{
#ifdef Q_OS_WIN
    if (javaExecutable.isEmpty())
        return;
    // Nazwą wartości jest pełna ścieżka exe z "\" — QSettings uznałby je
    // za separatory grup, dlatego zapis bezpośrednio przez WinAPI.
    const QString key = QDir::toNativeSeparators(javaExecutable);
    HKEY handle = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\DirectX\\UserGpuPreferences",
                        0, nullptr, 0, KEY_QUERY_VALUE | KEY_SET_VALUE,
                        nullptr, &handle, nullptr) != ERROR_SUCCESS) {
        return;
    }
    const std::wstring name = key.toStdWString();
    const std::wstring wanted = L"GpuPreference=2;";
    wchar_t current[256] = {};
    DWORD size = sizeof(current);
    DWORD type = 0;
    const bool alreadySet =
        RegQueryValueExW(handle, name.c_str(), nullptr, &type,
                         reinterpret_cast<BYTE *>(current), &size) ==
            ERROR_SUCCESS &&
        type == REG_SZ && wanted == current;
    if (!alreadySet) {
        RegSetValueExW(handle, name.c_str(), 0, REG_SZ,
                       reinterpret_cast<const BYTE *>(wanted.c_str()),
                       static_cast<DWORD>((wanted.size() + 1) *
                                          sizeof(wchar_t)));
    }
    RegCloseKey(handle);
#else
    Q_UNUSED(javaExecutable);
#endif
}

void raisePriority(qint64 processId)
{
#ifdef Q_OS_WIN
    if (processId <= 0)
        return;
    HANDLE process = OpenProcess(PROCESS_SET_INFORMATION, FALSE,
                                 static_cast<DWORD>(processId));
    if (!process)
        return;
    SetPriorityClass(process, ABOVE_NORMAL_PRIORITY_CLASS);
    CloseHandle(process);
#else
    Q_UNUSED(processId);
#endif
}
} // namespace Performance
