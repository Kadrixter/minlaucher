
#include <QApplication>
#include <QDir>
#include <QLockFile>
#include <QMessageBox>
#include "launcher.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("Minlaucher");
    QApplication::setApplicationVersion(QStringLiteral(MINLAUCHER_VERSION));

    // Tylko jedna kopia launchera naraz — dwie instancje pobierające te same
    // pliki do .minecraft mogłyby się nawzajem psuć.
    QLockFile instanceLock(QDir::temp().filePath("minlaucher.lock"));
    instanceLock.setStaleLockTime(0);
    if (!instanceLock.tryLock(100)) {
        QMessageBox::information(nullptr, "Minlaucher",
                                 "Minlaucher jest już uruchomiony.");
        return 0;
    }

    Launcher launcher;
    launcher.show();

    return app.exec();
}
