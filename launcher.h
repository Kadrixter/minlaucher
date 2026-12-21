
#pragma once

#include <QWidget>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QCheckBox>
#include <QSlider>
#include <QNetworkAccessManager>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QStringList>
#include <QHBoxLayout>
#include <QElapsedTimer>
#include <QPixmap>
#include <QPointer>

#include "particles.h"

class VanillaInstaller;
class MicrosoftAuth;
class QGraphicsOpacityEffect;
class QPropertyAnimation;
class QPaintEvent;
class QResizeEvent;
class QTimer;
class QCloseEvent;
class QShowEvent;
class QHideEvent;
class QEvent;
class QProgressBar;
class QSystemTrayIcon;
class Updater;
class SettingsDialog;

class Launcher : public QWidget
{
    Q_OBJECT

public:
    explicit Launcher(QWidget *parent = nullptr);

private:
    enum class Theme
    {
        Overworld,
        Nether,
        End,
        DeepDark
    };

    QLineEdit *nickInput;
    QComboBox *versionBox;
    QLabel *versionInfoLabel = nullptr;
    QSlider *ramSlider;
    QLabel *ramValueLabel;
    QLabel *ramInfoLabel;
    QLabel *ramMaxLabel = nullptr;
    QLabel *accountLabel;
    QLabel *logoLabel = nullptr;
    QLabel *skinAvatarLabel = nullptr;
    QWidget *splashWidget = nullptr;
    QCheckBox *fabricCheck;
    QWidget *fabricOptionsContainer = nullptr;
    QCheckBox *performanceModsCheck = nullptr;
    QPushButton *modpackButton = nullptr;
    QPushButton *clearModpackButton = nullptr;
    QLabel *modpackLabel = nullptr;
    QPushButton *addModsButton = nullptr;
    QLabel *userModsLabel = nullptr;
    QCheckBox *showSnapshotsCheck;
    QCheckBox *closeAfterLaunchCheck;
    QProgressBar *progressBar = nullptr;
    QLabel *recentVersionsCaption = nullptr;
    QWidget *recentVersionsContainer = nullptr;
    QHBoxLayout *recentVersionsLayout = nullptr;
    QPushButton *playButton;
    QPushButton *refreshButton;
    QPushButton *accountButton;
    QLabel *statusLabel;
    QLabel *playTimeLabel = nullptr;
    QWidget *screenshotsBox = nullptr;
    QWidget *screenshotsContainer = nullptr;
    QHBoxLayout *screenshotsLayout = nullptr;
    QSystemTrayIcon *trayIcon = nullptr;

    QNetworkAccessManager *network;
    MicrosoftAuth *microsoftAuth = nullptr;
    VanillaInstaller *installer = nullptr;
    QProcess *minecraftProcess = nullptr;
    QGraphicsOpacityEffect *statusOpacity = nullptr;
    QPropertyAnimation *statusAnimation = nullptr;
    QTimer *decorationTimer = nullptr;
    QTimer *settingsSaveTimer = nullptr;
    QTimer *playTimeTimer = nullptr;
    QTimer *skinLookupTimer = nullptr;
    QElapsedTimer gameSessionTimer;
    Theme theme = Theme::Overworld;
    LookSettings look;
    ParticleField particles;
    QElapsedTimer particleClock;
    Updater *updater = nullptr;
    QPointer<SettingsDialog> settingsDialog;
    bool autoUpdate = true;
    QPixmap backgroundCache;
    QString pixelFontFamily;
    quint64 skinLookupGeneration = 0;
    quint64 screenshotGeneration = 0;
    bool premiumSkinLoaded = false;
    int maximumRamGb = 1;
    quint64 totalRamGb = 0;
    quint64 availableRamGb = 0;
    QJsonObject versions;
    QJsonArray manifestVersions;
    QString settingsFilePath;
    QString manifestCachePath;
    QString preferredVersion;
    QStringList recentVersions;
    QString selectedVersionUrl;
    QString selectedModpackPath;
    QString gameOutputLogPath;
    QString modsNote;
    QString modsDetails;
    bool runningHiddenForGame = false;
    bool introAnimationPlayed = false;
    bool userRequestedGameStop = false;

    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void applyTheme();
    void rebuildBackground();
    void applyParticles();
    void openSettings();
    void updateAnimationState();
    void loadSettings();
    void saveSettings();
    void scheduleSettingsSave();
    void updateRecentVersionButtons();
    void updatePlayTime();
    void updateScreenshotStrip();
    void scheduleSkinLookup();
    void loadPremiumSkin();
    void setDefaultAvatar(const QString &tooltip);
    void setStatus(const QString &message);
    void setControlsEnabled(bool enabled);
    void launchMinecraft(const QString &program,
                         const QStringList &arguments,
                         const QString &workingDirectory);
    void closeMinecraft();
    void finishGameSession();
    void updateRamInfo();
    void refreshRamCapacity();
    void updateAccountUi();
    void updateVersionInfo();
    void setModpackPath(const QString &path);
    void addModsFromFiles();
    void updateUserModsLabel();
    void openFolder(const QString &path, const QString &description);
    void handleMicrosoftLogin();
    bool loadCachedManifest();
    void populateVersionBox();
    void loadVersions();
    void play();
    void versionSelected(int index);
    void showTrayIcon();
    void restoreFromTray();
    QString gameOutputTail(int maxLines) const;
};
