#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class QWidget;
class QDialog;
class QLabel;
class QProgressBar;
class QFile;

// Automatyczne aktualizacje z GitHub Releases (Kadrixter/minlaucher).
// Sprawdza raz w tle chwilę po starcie i potem co 3 godziny. Gdy znajdzie
// nowszą wersję, pokazuje okienko, sam pobiera instalator, instaluje go po
// cichu i uruchamia Minlaunchera ponownie.
class Updater : public QObject
{
    Q_OBJECT

public:
    Updater(QNetworkAccessManager *network, QWidget *window);

    // Zwraca false, gdy teraz nie wolno zamknąć launchera (np. gra działa).
    std::function<bool()> canRestartNow;
    // Wywoływane tuż przed zamknięciem launchera pod instalację.
    std::function<void()> beforeQuit;

    void start();
    // Sprawdzenie na żądanie (przycisk w ustawieniach). Wynik przychodzi
    // sygnałem manualResult, a gdy jest nowa wersja, rusza zwykła aktualizacja.
    void checkNow();
    // false = bez sprawdzania w tle (ręczne sprawdzanie dalej działa).
    void setAutoCheck(bool enabled);

signals:
    void manualResult(const QString &message);

private:
    QNetworkAccessManager *network;
    QPointer<QWidget> window;
    QTimer *checkTimer = nullptr;
    QTimer *waitTimer = nullptr;
    QPointer<QNetworkReply> checkReply;
    QPointer<QNetworkReply> downloadReply;
    QFile *downloadFile = nullptr;
    QDialog *dialog = nullptr;
    QLabel *dialogLabel = nullptr;
    QProgressBar *dialogProgress = nullptr;
    QString newVersion;
    QString downloadedPath;
    bool busy = false;
    bool manualCheck = false;
    bool autoCheck = true;

    void check();
    void handleCheckReply(QNetworkReply *reply);
    void showDialog();
    void download(const QString &url, const QString &fileName);
    void downloadFinished();
    void installWhenPossible();
    void install();
    void fail(const QString &message);
};
