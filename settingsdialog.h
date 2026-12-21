#pragma once

#include "particles.h"

#include <QDialog>
#include <QStringList>

class QButtonGroup;
class QCheckBox;
class QGridLayout;
class QLabel;
class QPushButton;
class QSlider;

// Okno "Ustawienia": zakładka Wygląd (motyw, tło, cząsteczki jak w Planie
// Lekcji) i Ogólne; na samym dole wersja i "Sprawdź aktualizacje".
// Każda zmiana działa od razu (sygnały), zapis robi launcher.
class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    SettingsDialog(const LookSettings &look, int theme,
                   const QStringList &themeNames, bool autoUpdate,
                   const QString &pixelFont, QWidget *parent);

    const LookSettings &look() const { return current; }
    void setTheme(int theme);
    void showUpdateResult(const QString &message);

signals:
    void lookChanged();
    void themeChanged(int theme);
    void autoUpdateChanged(bool enabled);
    void checkUpdatesRequested();
    void openSettingsFolder();

private:
    LookSettings current;
    QButtonGroup *themeGroup = nullptr;
    QButtonGroup *backgroundGroup = nullptr;
    QButtonGroup *kindGroup = nullptr;
    QButtonGroup *colorGroup = nullptr;
    QSlider *opacitySlider = nullptr;
    QSlider *countSlider = nullptr;
    QSlider *sizeSlider = nullptr;
    QSlider *speedSlider = nullptr;
    QSlider *windSlider = nullptr;
    QPushButton *checkButton = nullptr;
    QLabel *updateLabel = nullptr;
    QString pixelFont;

    QWidget *buildLookTab(const QStringList &themeNames);
    QWidget *buildGeneralTab(bool autoUpdate);
    QLabel *caption(const QString &text, QWidget *parent) const;
    QButtonGroup *chips(const QVector<NamedOption> &options,
                        const QString &selected, int columns,
                        QGridLayout *grid, QWidget *parent);
    QSlider *slider(const QString &name, int min, int max, int value,
                    double scale, const QString &suffix,
                    QGridLayout *grid, int row, QWidget *parent);
    void syncSliders();
};
