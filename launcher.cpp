#include "launcher.h"
#include "performance.h"

#include "vanillainstaller.h"
#include "microsoftauth.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include "updater.h"
#include "background.h"
#include "settingsdialog.h"
#include <QComboBox>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFrame>
#include <QGraphicsEffect>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPaintEvent>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QProgressBar>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QResizeEvent>
#include <QSaveFile>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QSystemTrayIcon>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QtMath>

#include <memory>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
// Stały rozmiar okna — układ jest projektowany pod te wymiary i okna nie
// można ręcznie rozciągać ani maksymalizować.
constexpr int WindowWidth = 900;
constexpr int WindowHeight = 660;
constexpr int MaxRecentVersions = 4;
constexpr int MaxScreenshots = 4;
constexpr int ThumbnailWidth = 80;
constexpr int ThumbnailHeight = 50;

struct RamCapacity
{
    int maximumGb = 1;
    quint64 totalGb = 0;
    quint64 availableGb = 0;
};

RamCapacity detectRamCapacity()
{
    RamCapacity capacity;
#ifdef Q_OS_WIN
    MEMORYSTATUSEX memoryStatus{};
    memoryStatus.dwLength = sizeof(memoryStatus);
    if (GlobalMemoryStatusEx(&memoryStatus)) {
        constexpr quint64 oneGb = 1024ULL * 1024ULL * 1024ULL;
        constexpr quint64 systemReserve = 2ULL * oneGb;
        const quint64 total = memoryStatus.ullTotalPhys;
        const quint64 available = memoryStatus.ullAvailPhys;
        capacity.totalGb = total / oneGb;
        capacity.availableGb = available / oneGb;

        const quint64 totalLimit = total > oneGb
                                       ? (total * 3 / 4) / oneGb
                                       : 1;
        const quint64 availableLimit =
            available > systemReserve
                ? (available - systemReserve) / oneGb
                : (available >= oneGb ? 1 : 0);
        const quint64 physicalLimit =
            total > systemReserve ? (total - systemReserve) / oneGb : 1;
        const quint64 safeLimit =
            qMin(totalLimit, qMin(availableLimit, physicalLimit));
        capacity.maximumGb = static_cast<int>(qMax<quint64>(1, safeLimit));
    } else {
        capacity.maximumGb = 4;
    }
#elif defined(Q_OS_LINUX)
    QFile memInfo("/proc/meminfo");
    if (memInfo.open(QIODevice::ReadOnly | QIODevice::Text)) {
        quint64 totalKb = 0;
        quint64 availableKb = 0;
        while (!memInfo.atEnd()) {
            const QByteArray line = memInfo.readLine();
            if (line.startsWith("MemTotal:"))
                totalKb = line.simplified().split(' ').value(1).toULongLong();
            else if (line.startsWith("MemAvailable:"))
                availableKb =
                    line.simplified().split(' ').value(1).toULongLong();
        }
        constexpr quint64 oneGbKb = 1024ULL * 1024ULL;
        constexpr quint64 systemReserveKb = 2ULL * oneGbKb;
        capacity.totalGb = totalKb / oneGbKb;
        capacity.availableGb = availableKb / oneGbKb;
        if (totalKb > 0 && availableKb > 0) {
            const quint64 totalLimit = (totalKb * 3 / 4) / oneGbKb;
            const quint64 availableLimit =
                availableKb > systemReserveKb
                    ? (availableKb - systemReserveKb) / oneGbKb
                    : (availableKb >= oneGbKb ? 1 : 0);
            const quint64 physicalLimit =
                totalKb > systemReserveKb
                    ? (totalKb - systemReserveKb) / oneGbKb
                    : 1;
            capacity.maximumGb = static_cast<int>(qMax<quint64>(
                1, qMin(totalLimit, qMin(availableLimit, physicalLimit))));
        }
    }
#else
    capacity.maximumGb = 4;
#endif
    return capacity;
}

QString gameDirectoryPath()
{
#ifdef Q_OS_WIN
    return QDir(QStandardPaths::writableLocation(
                    QStandardPaths::AppDataLocation))
        .filePath(".minecraft");
#else
    return QDir(QStandardPaths::writableLocation(QStandardPaths::HomeLocation))
        .filePath(".minecraft");
#endif
}

struct ThemePalette
{
    QString name;
    QString background;
    QString panel;
    QString input;
    QString foreground;
    QString muted;
    QString accent;
    QString edgeLight;
    QString edgeDark;
    QString track;
};

const ThemePalette &paletteFor(int index)
{
    static const ThemePalette palettes[] = {
        {"Overworld", "#1a1b1e", "#24272b", "#151719", "#f1f0e9",
         "#b2b4ad", "#5fbf4a", "#515552", "#101112", "#34383b"},
        {"Nether", "#2a1613", "#38221d", "#21120f", "#f6ece1",
         "#c2a99a", "#e8a33d", "#68463a", "#160c09", "#503027"},
        {"End", "#17121f", "#261f30", "#120e18", "#f0eaf7",
         "#b7aabd", "#9b6bd6", "#51435f", "#0d0911", "#382d44"},
        {"Deep Dark", "#0e1a1c", "#1a292b", "#0a1315", "#e5f0ed",
         "#9db1ae", "#3fb8af", "#405957", "#070d0e", "#263d3c"}
    };
    return palettes[index % (sizeof(palettes) / sizeof(palettes[0]))];
}

bool animationsEnabled()
{
#ifdef Q_OS_WIN
    BOOL animations = TRUE;
    if (SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0)) {
        return animations != FALSE;
    }
#endif
    return true;
}

QIcon applicationIcon()
{
    QIcon icon;
    QSvgRenderer renderer(QStringLiteral(":/launcher/minilauncher.svg"));
    if (!renderer.isValid())
        return icon;
    for (const int size : {16, 24, 32, 48, 64, 128, 256}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        renderer.render(&painter);
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

class SplashText final : public QWidget
{
public:
    explicit SplashText(QString text, QWidget *parent = nullptr)
        : QWidget(parent), text(std::move(text))
    {
        setMinimumSize(220, 36);
        setMaximumHeight(36);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        if (animationsEnabled()) {
            timer = new QTimer(this);
            timer->setInterval(50);
            connect(timer, &QTimer::timeout, this, [this]() {
                pulse += 0.12;
                update();
            });
        }
    }

    void setAnimated(bool animated)
    {
        if (!timer)
            return;
        if (animated && !timer->isActive())
            timer->start();
        else if (!animated)
            timer->stop();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::TextAntialiasing);
        const qreal pulseScale = 1.0 + qSin(pulse) * 0.035;
        painter.translate(width() / 2.0, height() / 2.0 - 2.0);
        painter.rotate(-8.0);
        painter.scale(pulseScale, pulseScale);
        QFont font("Segoe UI", 10, QFont::Bold);
        font.setItalic(true);
        painter.setFont(font);
        const QRect area(-width() / 2, -height() / 2, width(), height());
        painter.setPen(QColor(63, 63, 0));
        painter.drawText(area.translated(1, 1), Qt::AlignCenter, text);
        painter.setPen(QColor("#ffe94a"));
        painter.drawText(area, Qt::AlignCenter, text);
    }

private:
    QString text;
    QTimer *timer = nullptr;
    qreal pulse = 0.0;
};

QLabel *makeSectionTitle(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName("sectionTitle");
    return label;
}
}

Launcher::Launcher(QWidget *parent)
    : QWidget(parent),
      network(new QNetworkAccessManager(this))
{
    refreshRamCapacity();

    setWindowTitle("Minlaucher");
    setObjectName("launcherWindow");
    setWindowIcon(applicationIcon());
    // Okno ma stały rozmiar: bez ramki do rozciągania i bez maksymalizacji.
    setWindowFlags(Qt::Window | Qt::WindowTitleHint |
                   Qt::WindowSystemMenuHint |
                   Qt::WindowMinimizeButtonHint |
                   Qt::WindowCloseButtonHint |
                   Qt::MSWindowsFixedSizeDialogHint);
    setFixedSize(WindowWidth, WindowHeight);

    // Aktualizacje z GitHuba: raz po starcie w tle, potem co 3 godziny.
    updater = new Updater(network, this);
    updater->canRestartNow = [this]() {
        const bool gameRunning = minecraftProcess &&
                                 minecraftProcess->state() != QProcess::NotRunning;
        return !gameRunning && !installer;
    };
    updater->beforeQuit = [this]() {
        if (settingsSaveTimer)
            settingsSaveTimer->stop();
        saveSettings();
        if (trayIcon)
            trayIcon->hide();
    };
    updater->start();
    // Całe tło rysujemy sami z bufora, więc Qt nie musi go czyścić.
    setAttribute(Qt::WA_OpaquePaintEvent);

    const QString appDataDirectory =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    settingsFilePath = QDir(appDataDirectory).filePath("settings.json");
    manifestCachePath =
        QDir(appDataDirectory).filePath("version_manifest_v2.json");
    gameOutputLogPath =
        QDir(gameDirectoryPath()).filePath("logs/minlaucher-output.log");

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 14, 22, 18);
    layout->setSpacing(12);

    const int fontId =
        QFontDatabase::addApplicationFont(":/launcher/PixelifySans.ttf");
    if (fontId >= 0) {
        const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
        if (!families.isEmpty())
            pixelFontFamily = families.first();
    } else {
        qWarning() << "Nie udało się załadować lokalnej czcionki Pixelify Sans.";
    }

    QStringList splashes;
    QFile splashFile(":/launcher/splashes.json");
    if (splashFile.open(QIODevice::ReadOnly)) {
        QJsonParseError splashError;
        const QJsonDocument document =
            QJsonDocument::fromJson(splashFile.readAll(), &splashError);
        if (splashError.error == QJsonParseError::NoError &&
            document.isArray()) {
            for (const QJsonValue &value : document.array()) {
                if (value.isString() && !value.toString().trimmed().isEmpty())
                    splashes.append(value.toString());
            }
        }
    }
    if (splashes.isEmpty()) {
        qWarning() << "Brak poprawnych tekstów splash w zasobie splashes.json.";
        splashes.append("Kop, kop, kop!");
    }
    const QString splash =
        splashes.at(QRandomGenerator::global()->bounded(splashes.size()));

    // ---------- Nagłówek ----------
    auto *header = new QHBoxLayout;
    header->setSpacing(12);
    logoLabel = new QLabel(this);
    logoLabel->setObjectName("pixelMark");
    logoLabel->setFixedSize(40, 40);
    auto *brand = new QLabel("MINLAUCHER", this);
    brand->setObjectName("brand");
    brand->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    if (!pixelFontFamily.isEmpty())
        brand->setFont(QFont(pixelFontFamily, 23, QFont::Bold));
    auto *splashLabel = new SplashText(splash, this);
    splashWidget = splashLabel;
    auto *themeButton = new QPushButton(this);
    themeButton->setObjectName("themeButton");
    themeButton->setToolTip("Zmień motyw launchera");
    themeButton->setMinimumHeight(34);
    themeButton->setCursor(Qt::PointingHandCursor);
    header->addWidget(logoLabel);
    header->addWidget(brand);
    header->addWidget(splashLabel, 1);
    auto *settingsButton = new QPushButton("Ustawienia", this);
    settingsButton->setObjectName("themeButton");
    settingsButton->setToolTip("Wygląd, cząsteczki w tle i aktualizacje");
    settingsButton->setMinimumHeight(34);
    settingsButton->setCursor(Qt::PointingHandCursor);
    themeButton->setProperty("isThemeButton", true);
    header->addWidget(themeButton, 0, Qt::AlignVCenter);
    header->addWidget(settingsButton, 0, Qt::AlignVCenter);

    // ---------- Lewa kolumna: gracz, wersja, start ----------
    auto *gamePanel = new QFrame(this);
    gamePanel->setObjectName("panel");
    auto *gameLayout = new QVBoxLayout(gamePanel);
    gameLayout->setContentsMargins(16, 12, 16, 14);
    gameLayout->setSpacing(7);

    microsoftAuth = new MicrosoftAuth(this);
    auto *accountRow = new QHBoxLayout;
    accountLabel = new QLabel("Tryb offline", this);
    accountLabel->setObjectName("accountLabel");
    accountButton = new QPushButton("Zaloguj Microsoft", this);
    accountButton->setObjectName("secondaryButton");
    accountButton->setMinimumHeight(32);
    accountButton->setCursor(Qt::PointingHandCursor);
    accountRow->addWidget(makeSectionTitle("GRACZ", this));
    accountRow->addSpacing(6);
    accountRow->addWidget(accountLabel, 1);
    accountRow->addWidget(accountButton);

    nickInput = new QLineEdit(this);
    nickInput->setPlaceholderText("Wpisz nick gracza (3-16 znaków)");
    nickInput->setMinimumHeight(40);
    nickInput->setMaxLength(16);
    nickInput->setValidator(
        new QRegularExpressionValidator(
            QRegularExpression("[A-Za-z0-9_]{3,16}"),
            nickInput));
    skinAvatarLabel = new QLabel(this);
    skinAvatarLabel->setObjectName("skinAvatar");
    skinAvatarLabel->setFixedSize(44, 44);
    skinAvatarLabel->setAlignment(Qt::AlignCenter);
    setDefaultAvatar("Wpisz nick konta premium, aby wczytać jego skin.");
    auto *nickRow = new QHBoxLayout;
    nickRow->setSpacing(8);
    nickRow->addWidget(nickInput, 1);
    nickRow->addWidget(skinAvatarLabel);

    auto *versionCaption = new QLabel("Wersja Minecrafta", this);
    versionCaption->setObjectName("fieldCaption");
    versionBox = new QComboBox(this);
    versionBox->setMinimumHeight(38);
    versionBox->setMaxVisibleItems(16);
    refreshButton = new QPushButton("Odśwież", this);
    refreshButton->setObjectName("secondaryButton");
    refreshButton->setMinimumHeight(38);
    refreshButton->setToolTip("Pobierz aktualną listę wersji (F5)");
    refreshButton->setCursor(Qt::PointingHandCursor);
    auto *versionRow = new QHBoxLayout;
    versionRow->setSpacing(8);
    versionRow->addWidget(versionBox, 1);
    versionRow->addWidget(refreshButton);

    versionInfoLabel = new QLabel(this);
    versionInfoLabel->setObjectName("versionInfo");

    showSnapshotsCheck =
        new QCheckBox("Pokaż snapshoty i stare wersje", this);
    showSnapshotsCheck->setToolTip(
        "Dołącz snapshoty oraz archiwalne wersje beta i alfa do listy.");

    recentVersionsCaption = new QLabel("Ostatnio uruchomione", this);
    recentVersionsCaption->setObjectName("fieldCaption");
    recentVersionsContainer = new QWidget(this);
    recentVersionsLayout = new QHBoxLayout(recentVersionsContainer);
    recentVersionsLayout->setContentsMargins(0, 0, 0, 0);
    recentVersionsLayout->setSpacing(6);
    recentVersionsCaption->hide();
    recentVersionsContainer->hide();

    playButton = new QPushButton("Uruchom Minecraft", this);
    playButton->setObjectName("playButton");
    playButton->setMinimumHeight(52);
    playButton->setCursor(Qt::PointingHandCursor);
    playButton->setToolTip(
        "Uruchom grę (Enter w polu nicku).\n"
        "Shift+klik: pełne sprawdzenie plików i aktualizacja modów.");
    progressBar = new QProgressBar(this);
    progressBar->setObjectName("gameProgress");
    progressBar->setRange(0, 100);
    progressBar->setValue(0);
    progressBar->setFormat("Pobieranie: %p%");
    progressBar->setTextVisible(true);
    progressBar->setFixedHeight(18);
    progressBar->hide();

    gameLayout->addLayout(accountRow);
    gameLayout->addLayout(nickRow);
    gameLayout->addSpacing(2);
    gameLayout->addWidget(versionCaption);
    gameLayout->addLayout(versionRow);
    gameLayout->addWidget(versionInfoLabel);
    gameLayout->addWidget(showSnapshotsCheck);
    gameLayout->addWidget(recentVersionsCaption);
    gameLayout->addWidget(recentVersionsContainer);
    gameLayout->addStretch(1);
    gameLayout->addWidget(playButton);
    gameLayout->addWidget(progressBar);

    // ---------- Prawa kolumna: ustawienia ----------
    auto *settingsPanel = new QFrame(this);
    settingsPanel->setObjectName("panel");
    auto *settingsLayout = new QVBoxLayout(settingsPanel);
    settingsLayout->setContentsMargins(16, 12, 16, 14);
    settingsLayout->setSpacing(7);

    auto *ramRow = new QHBoxLayout;
    ramValueLabel = new QLabel(this);
    ramValueLabel->setObjectName("ramValue");
    ramRow->addWidget(makeSectionTitle("PAMIĘĆ", this));
    ramRow->addStretch();
    ramRow->addWidget(ramValueLabel);

    ramSlider = new QSlider(Qt::Horizontal, this);
    ramSlider->setRange(1, maximumRamGb);
    ramSlider->setSingleStep(1);
    ramSlider->setPageStep(1);
    ramSlider->setValue(qMin(4, maximumRamGb));
    ramSlider->setCursor(Qt::PointingHandCursor);
    auto *ramScaleRow = new QHBoxLayout;
    auto *ramMinLabel = new QLabel("1 GB", this);
    ramMinLabel->setObjectName("ramScale");
    ramMaxLabel = new QLabel(this);
    ramMaxLabel->setObjectName("ramScale");
    ramMaxLabel->setText(QString("%1 GB").arg(maximumRamGb));
    ramScaleRow->addWidget(ramMinLabel);
    ramScaleRow->addStretch();
    ramScaleRow->addWidget(ramMaxLabel);

    ramInfoLabel = new QLabel(this);
    ramInfoLabel->setObjectName("mutedLabel");
    ramInfoLabel->setWordWrap(true);
    ramInfoLabel->setFixedHeight(30);
    ramInfoLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);

    fabricCheck = new QCheckBox("Fabric (mody)", this);
    fabricCheck->setToolTip(
        "Zainstaluj najnowszy stabilny Fabric zgodny z wybraną wersją gry.");
    fabricOptionsContainer = new QWidget(this);
    auto *fabricOptionsLayout = new QVBoxLayout(fabricOptionsContainer);
    fabricOptionsLayout->setContentsMargins(26, 0, 0, 0);
    fabricOptionsLayout->setSpacing(6);
    performanceModsCheck =
        new QCheckBox("Automatycznie aktualizuj mody wydajnościowe", this);
    performanceModsCheck->setChecked(true);
    auto *modpackButtons = new QHBoxLayout;
    modpackButton = new QPushButton("Wybierz paczkę Modrinth (.mrpack)", this);
    modpackButton->setObjectName("secondaryButton");
    modpackButton->setMinimumHeight(32);
    modpackButton->setCursor(Qt::PointingHandCursor);
    clearModpackButton = new QPushButton("Usuń", this);
    clearModpackButton->setObjectName("secondaryButton");
    clearModpackButton->setMinimumHeight(32);
    clearModpackButton->setEnabled(false);
    modpackButtons->addWidget(modpackButton, 1);
    modpackButtons->addWidget(clearModpackButton);
    modpackLabel = new QLabel("Nie wybrano paczki", this);
    modpackLabel->setObjectName("mutedLabel");
    fabricOptionsLayout->addWidget(performanceModsCheck);
    fabricOptionsLayout->addLayout(modpackButtons);
    fabricOptionsLayout->addWidget(modpackLabel);
    auto *userModsRow = new QHBoxLayout;
    addModsButton = new QPushButton("Dodaj mody z pliku (.jar)", this);
    addModsButton->setObjectName("secondaryButton");
    addModsButton->setMinimumHeight(32);
    addModsButton->setCursor(Qt::PointingHandCursor);
    addModsButton->setToolTip(
        "Skopiuj wybrane mody do folderu mods. Launcher zapamięta je jako\n"
        "Twoje i nigdy ich nie usunie ani nie nadpisze przy aktualizacji\n"
        "paczki lub modów wydajnościowych.");
    userModsLabel = new QLabel(this);
    userModsLabel->setObjectName("mutedLabel");
    userModsRow->addWidget(addModsButton, 1);
    userModsRow->addWidget(userModsLabel);
    fabricOptionsLayout->addLayout(userModsRow);
    fabricOptionsContainer->hide();
    closeAfterLaunchCheck =
        new QCheckBox("Schowaj launcher do zasobnika po starcie gry", this);
    closeAfterLaunchCheck->setToolTip(
        "Launcher zniknie po uruchomieniu gry i zamknie się, gdy gra się "
        "zakończy. Można go przywrócić z ikony w zasobniku systemowym.");

    const QString gameDirectory = gameDirectoryPath();
    auto *folderGrid = new QHBoxLayout;
    folderGrid->setSpacing(6);
    const struct
    {
        const char *label;
        QString path;
    } folderEntries[] = {
        {"Folder gry", gameDirectory},
        {"Mody", QDir(gameDirectory).filePath("mods")},
        {"Zrzuty", QDir(gameDirectory).filePath("screenshots")},
        {"Logi", QDir(gameDirectory).filePath("logs")}
    };
    for (const auto &entry : folderEntries) {
        auto *button = new QPushButton(QString::fromUtf8(entry.label), this);
        button->setObjectName("folderButton");
        button->setMinimumHeight(32);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(QDir::toNativeSeparators(entry.path));
        folderGrid->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, entry]() {
            openFolder(entry.path, QString::fromUtf8(entry.label));
        });
    }

    settingsLayout->addLayout(ramRow);
    settingsLayout->addWidget(ramSlider);
    settingsLayout->addLayout(ramScaleRow);
    settingsLayout->addWidget(ramInfoLabel);
    settingsLayout->addSpacing(4);
    settingsLayout->addWidget(makeSectionTitle("OPCJE", this));
    settingsLayout->addWidget(fabricCheck);
    settingsLayout->addWidget(fabricOptionsContainer);
    settingsLayout->addWidget(closeAfterLaunchCheck);
    settingsLayout->addStretch(1);
    settingsLayout->addWidget(makeSectionTitle("FOLDERY", this));
    settingsLayout->addLayout(folderGrid);

    auto *columns = new QHBoxLayout;
    columns->setSpacing(14);
    columns->addWidget(gamePanel, 1);
    columns->addWidget(settingsPanel, 1);

    // ---------- Dół: konsola + zrzuty ekranu ----------
    auto *consoleHeading = new QLabel("> MINLAUCHER / KONSOLA", this);
    consoleHeading->setObjectName("consoleHeading");
    playTimeLabel = new QLabel("Czas gry: --:--:--", this);
    playTimeLabel->setObjectName("playTimeLabel");
    statusLabel = new QLabel("Pobieranie listy wersji...", this);
    statusLabel->setObjectName("statusLabel");
    statusLabel->setWordWrap(true);
    statusLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    statusLabel->setFixedHeight(44);
    statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusOpacity = new QGraphicsOpacityEffect(statusLabel);
    statusOpacity->setOpacity(1.0);
    statusLabel->setGraphicsEffect(statusOpacity);
    statusAnimation = new QPropertyAnimation(statusOpacity, "opacity", this);
    statusAnimation->setDuration(220);
    statusAnimation->setStartValue(0.55);
    statusAnimation->setEndValue(1.0);

    auto *statusPanel = new QFrame(this);
    statusPanel->setObjectName("statusPanel");
    auto *statusLayout = new QVBoxLayout(statusPanel);
    statusLayout->setContentsMargins(12, 8, 12, 8);
    statusLayout->setSpacing(4);
    auto *consoleHeader = new QHBoxLayout;
    consoleHeader->addWidget(consoleHeading);
    consoleHeader->addStretch();
    consoleHeader->addWidget(playTimeLabel);
    statusLayout->addLayout(consoleHeader);
    statusLayout->addWidget(statusLabel);

    screenshotsBox = new QWidget(this);
    auto *screenshotsBoxLayout = new QVBoxLayout(screenshotsBox);
    screenshotsBoxLayout->setContentsMargins(0, 0, 0, 0);
    screenshotsBoxLayout->setSpacing(4);
    auto *screenshotsCaption =
        new QLabel("Ostatnie zrzuty ekranu", screenshotsBox);
    screenshotsCaption->setObjectName("fieldCaption");
    screenshotsContainer = new QWidget(screenshotsBox);
    screenshotsLayout = new QHBoxLayout(screenshotsContainer);
    screenshotsLayout->setContentsMargins(0, 0, 0, 0);
    screenshotsLayout->setSpacing(6);
    screenshotsBoxLayout->addWidget(screenshotsCaption);
    screenshotsBoxLayout->addWidget(screenshotsContainer);
    screenshotsBoxLayout->addStretch();
    screenshotsBox->hide();

    auto *bottomRow = new QHBoxLayout;
    bottomRow->setSpacing(14);
    bottomRow->addWidget(statusPanel, 1);
    bottomRow->addWidget(screenshotsBox);

    layout->addLayout(header);
    layout->addLayout(columns, 1);
    layout->addLayout(bottomRow);

    // ---------- Połączenia ----------
    connect(themeButton, &QPushButton::clicked, this, [this]() {
        theme = static_cast<Theme>((static_cast<int>(theme) + 1) % 4);
        applyTheme();
        if (settingsDialog)
            settingsDialog->setTheme(static_cast<int>(theme));
        scheduleSettingsSave();
    });
    connect(settingsButton, &QPushButton::clicked,
            this, &Launcher::openSettings);
    connect(playButton, &QPushButton::pressed, this, [this]() {
        if (auto *shadow = qobject_cast<QGraphicsDropShadowEffect *>(
                playButton->graphicsEffect())) {
            shadow->setOffset(0, 1);
        }
    });
    connect(playButton, &QPushButton::released, this, [this]() {
        if (auto *shadow = qobject_cast<QGraphicsDropShadowEffect *>(
                playButton->graphicsEffect())) {
            shadow->setOffset(0, 4);
        }
    });

    if (animationsEnabled()) {
        // Cząsteczki w tle: ~30 klatek na sekundę (lecą wolno, więc to
        // wystarcza i oszczędza CPU); odświeżamy tylko
        // małe prostokąty wokół cząstek, a nie całe okno.
        decorationTimer = new QTimer(this);
        decorationTimer->setTimerType(Qt::PreciseTimer);
        decorationTimer->setInterval(33);
        connect(decorationTimer, &QTimer::timeout, this, [this]() {
            const double dt =
                qMin<qint64>(50, particleClock.restart()) / 1000.0;
            const QRegion dirty = particles.step(dt);
            if (!dirty.isEmpty())
                update(dirty);
            if (!particles.isActive())
                decorationTimer->stop();
        });
    }

    settingsSaveTimer = new QTimer(this);
    settingsSaveTimer->setSingleShot(true);
    settingsSaveTimer->setInterval(500);
    connect(settingsSaveTimer, &QTimer::timeout,
            this, &Launcher::saveSettings);
    playTimeTimer = new QTimer(this);
    playTimeTimer->setInterval(1000);
    connect(playTimeTimer, &QTimer::timeout,
            this, &Launcher::updatePlayTime);
    skinLookupTimer = new QTimer(this);
    skinLookupTimer->setSingleShot(true);
    skinLookupTimer->setInterval(500);
    connect(skinLookupTimer, &QTimer::timeout,
            this, &Launcher::loadPremiumSkin);

    connect(refreshButton, &QPushButton::clicked,
            this, &Launcher::loadVersions);
    connect(versionBox,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &Launcher::versionSelected);
    connect(showSnapshotsCheck, &QCheckBox::toggled, this, [this]() {
        scheduleSettingsSave();
        if (manifestVersions.isEmpty()) {
            loadVersions();
            return;
        }
        // Lista jest już w pamięci — wystarczy ją przefiltrować.
        populateVersionBox();
        setStatus(QString("Na liście jest %1 wersji.").arg(versionBox->count()));
    });
    connect(ramSlider, &QSlider::valueChanged,
            this, &Launcher::updateRamInfo);
    connect(ramSlider, &QSlider::valueChanged,
            this, &Launcher::scheduleSettingsSave);
    connect(nickInput, &QLineEdit::textChanged,
            this, &Launcher::scheduleSettingsSave);
    connect(nickInput, &QLineEdit::textChanged,
            this, &Launcher::scheduleSkinLookup);
    connect(nickInput, &QLineEdit::returnPressed, this, [this]() {
        if (playButton->isEnabled() && !minecraftProcess && !installer)
            play();
    });
    connect(fabricCheck, &QCheckBox::toggled,
            this, &Launcher::scheduleSettingsSave);
    connect(fabricCheck, &QCheckBox::toggled,
            fabricOptionsContainer, &QWidget::setVisible);
    connect(performanceModsCheck, &QCheckBox::toggled,
            this, &Launcher::scheduleSettingsSave);
    connect(modpackButton, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, "Wybierz paczkę Modrinth",
            QFileInfo(selectedModpackPath).absolutePath(),
            "Paczki Modrinth (*.mrpack)");
        if (path.isEmpty())
            return;
        setModpackPath(path);
        scheduleSettingsSave();
    });
    connect(addModsButton, &QPushButton::clicked,
            this, &Launcher::addModsFromFiles);
    connect(clearModpackButton, &QPushButton::clicked, this, [this]() {
        setModpackPath(QString());
        scheduleSettingsSave();
    });
    connect(closeAfterLaunchCheck, &QCheckBox::toggled,
            this, &Launcher::scheduleSettingsSave);
    connect(accountButton, &QPushButton::clicked,
            this, &Launcher::handleMicrosoftLogin);
    connect(playButton, &QPushButton::clicked, this, [this]() {
        if (minecraftProcess &&
            minecraftProcess->state() != QProcess::NotRunning) {
            closeMinecraft();
        } else {
            play();
        }
    });

    auto *refreshShortcut = new QShortcut(QKeySequence::Refresh, this);
    connect(refreshShortcut, &QShortcut::activated, this, [this]() {
        if (refreshButton->isEnabled())
            loadVersions();
    });

    connect(microsoftAuth, &MicrosoftAuth::statusChanged,
            this, &Launcher::setStatus);
    connect(microsoftAuth, &MicrosoftAuth::authenticated, this,
            [this](const QString &playerName) {
        nickInput->setText(playerName);
        nickInput->setReadOnly(true);
        accountButton->setEnabled(true);
        updateAccountUi();
    });
    connect(microsoftAuth, &MicrosoftAuth::signedOut, this, [this]() {
        nickInput->setReadOnly(false);
        accountButton->setEnabled(true);
        updateAccountUi();
    });
    connect(microsoftAuth, &MicrosoftAuth::failed, this,
            [this](const QString &message) {
        accountButton->setEnabled(true);
        updateAccountUi();
        QMessageBox::warning(this, "Logowanie Microsoft", message);
    });
    connect(microsoftAuth, &MicrosoftAuth::deviceCodeReady, this,
            [this](const QString &verificationUrl, const QString &userCode) {
        const bool browserOpened = QDesktopServices::openUrl(QUrl(verificationUrl));
        QApplication::clipboard()->setText(userCode);
        QMessageBox dialog(QMessageBox::Information,
                           "Zaloguj się przez Microsoft",
                           QString("%1\n\nWpisz ten kod na stronie Microsoft:\n\n"
                                   "%2\n\nKod został skopiowany do schowka.\n\n"
                                   "Strona logowania: %3")
                               .arg(browserOpened
                                        ? "Otworzyłem stronę logowania Microsoft."
                                        : "Nie udało się otworzyć przeglądarki. "
                                          "Otwórz stronę podanym adresem:")
                               .arg(userCode)
                               .arg(verificationUrl),
                           QMessageBox::Cancel, this);
        dialog.setInformativeText(
            "Oczekiwanie na zatwierdzenie logowania Microsoft...");
        bool authenticationFinished = false;
        connect(microsoftAuth, &MicrosoftAuth::statusChanged, &dialog,
                [&dialog](const QString &message) {
            dialog.setInformativeText(message);
        });
        connect(microsoftAuth, &MicrosoftAuth::authenticated, &dialog,
                [&dialog, &authenticationFinished](const QString &) {
            authenticationFinished = true;
            dialog.accept();
        });
        connect(microsoftAuth, &MicrosoftAuth::failed, &dialog,
                [&dialog, &authenticationFinished](const QString &) {
            authenticationFinished = true;
            dialog.accept();
        });
        dialog.setDefaultButton(QMessageBox::Cancel);
        dialog.exec();
        if (!authenticationFinished && dialog.result() == QMessageBox::Cancel)
            microsoftAuth->cancelSignIn();
    });

    loadSettings();
    updater->setAutoCheck(autoUpdate);
    connect(updater, &Updater::manualResult, this, [this](const QString &message) {
        if (settingsDialog)
            settingsDialog->showUpdateResult(message);
    });
    applyTheme();
    updateRamInfo();
    updateAccountUi();
    updateScreenshotStrip();
    loadVersions();
    microsoftAuth->restoreSession();
}

void Launcher::closeEvent(QCloseEvent *event)
{
    if (minecraftProcess && minecraftProcess->state() != QProcess::NotRunning) {
        QMessageBox box(QMessageBox::Question, "Minecraft działa",
                        "Gra jest nadal uruchomiona.\n\n"
                        "Zamknięcie launchera zamknęłoby też Minecrafta. "
                        "Co chcesz zrobić?",
                        QMessageBox::NoButton, this);
        QPushButton *hideButton =
            box.addButton("Schowaj launcher", QMessageBox::AcceptRole);
        QPushButton *quitButton =
            box.addButton("Zamknij grę i launcher", QMessageBox::DestructiveRole);
        box.addButton("Anuluj", QMessageBox::RejectRole);
        box.setDefaultButton(hideButton);
        box.exec();
        if (box.clickedButton() == hideButton) {
            saveSettings();
            runningHiddenForGame = true;
            QApplication::setQuitOnLastWindowClosed(false);
            hide();
            showTrayIcon();
            event->ignore();
            return;
        }
        if (box.clickedButton() != quitButton) {
            event->ignore();
            return;
        }
        userRequestedGameStop = true;
        minecraftProcess->disconnect(this);
        minecraftProcess->terminate();
        if (!minecraftProcess->waitForFinished(5000)) {
            minecraftProcess->kill();
            minecraftProcess->waitForFinished(2000);
        }
    } else if (installer) {
        const auto answer = QMessageBox::question(
            this, "Pobieranie w toku",
            "Launcher nadal pobiera pliki gry. Przerwać i zamknąć?",
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            event->ignore();
            return;
        }
    }

    if (settingsSaveTimer)
        settingsSaveTimer->stop();
    saveSettings();
    if (trayIcon)
        trayIcon->hide();
    QWidget::closeEvent(event);
}

void Launcher::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateAnimationState();
    if (introAnimationPlayed || !animationsEnabled())
        return;
    introAnimationPlayed = true;
    auto *animation = new QPropertyAnimation(this, "windowOpacity", this);
    animation->setDuration(280);
    animation->setStartValue(0.0);
    animation->setEndValue(1.0);
    connect(animation, &QPropertyAnimation::finished,
            animation, &QObject::deleteLater);
    animation->start();
}

void Launcher::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    updateAnimationState();
}

void Launcher::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange)
        updateAnimationState();
}

void Launcher::updateAnimationState()
{
    // Animacje działają tylko, gdy okno jest widoczne i gra nie działa —
    // launcher nie podbiera CPU Minecraftowi.
    const bool gameRunning =
        minecraftProcess && minecraftProcess->state() != QProcess::NotRunning;
    const bool active = isVisible() && !isMinimized() && !gameRunning;
    if (decorationTimer) {
        if (active && particles.isActive() && !decorationTimer->isActive()) {
            particleClock.restart();
            decorationTimer->start();
        }
        else if (!active)
            decorationTimer->stop();
    }
    if (splashWidget)
        static_cast<SplashText *>(splashWidget)->setAnimated(active);
}

void Launcher::loadSettings()
{
    QFile file(settingsFilePath);
    if (!file.exists())
        return;
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Nie można odczytać ustawień Minlaucher:"
                   << settingsFilePath << file.errorString();
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError ||
        !document.isObject()) {
        qWarning() << "Plik ustawień Minlaucher ma nieprawidłowy format:"
                   << settingsFilePath << parseError.errorString();
        return;
    }

    const QJsonObject settings = document.object();
    const QString savedNick = settings.value("nick").toString();
    static const QRegularExpression nickPattern("^[A-Za-z0-9_]{3,16}$");
    if (nickPattern.match(savedNick).hasMatch())
        nickInput->setText(savedNick);

    const int savedRam = settings.value("ramGb").toInt();
    if (savedRam > 0)
        ramSlider->setValue(qBound(1, savedRam, maximumRamGb));
    fabricCheck->setChecked(settings.value("fabric").toBool(false));
    performanceModsCheck->setChecked(
        settings.value("performanceMods").toBool(true));
    setModpackPath(settings.value("modpackPath").toString());
    updateUserModsLabel();
    fabricOptionsContainer->setVisible(fabricCheck->isChecked());
    closeAfterLaunchCheck->setChecked(
        settings.value("closeAfterLaunch").toBool(false));
    {
        const QSignalBlocker blocker(showSnapshotsCheck);
        showSnapshotsCheck->setChecked(
            settings.value("showSnapshots").toBool(false));
    }

    const int savedTheme = settings.value("theme").toInt(-1);
    if (savedTheme >= 0 && savedTheme <= 3)
        theme = static_cast<Theme>(savedTheme);
    look.read(settings.value("look").toObject());
    autoUpdate = settings.value("autoUpdate").toBool(true);

    preferredVersion = settings.value("version").toString().trimmed();
    const QJsonArray savedRecentVersions =
        settings.value("recentVersions").toArray();
    for (const QJsonValue &value : savedRecentVersions) {
        const QString version = value.toString().trimmed();
        if (version.isEmpty() || recentVersions.contains(version))
            continue;
        recentVersions.append(version);
        if (recentVersions.size() == 5)
            break;
    }
}

void Launcher::saveSettings()
{
    const QString settingsDirectory = QFileInfo(settingsFilePath).absolutePath();
    if (!QDir().mkpath(settingsDirectory)) {
        qWarning() << "Nie można utworzyć katalogu ustawień Minlaucher:"
                   << settingsDirectory;
        return;
    }

    QJsonArray savedRecentVersions;
    for (const QString &version : recentVersions)
        savedRecentVersions.append(version);

    QJsonObject settings{
        {"nick", nickInput->text()},
        {"version", versionBox->currentText().isEmpty()
                        ? preferredVersion
                        : versionBox->currentText()},
        {"ramGb", ramSlider->value()},
        {"fabric", fabricCheck->isChecked()},
        {"performanceMods", performanceModsCheck->isChecked()},
        {"modpackPath", selectedModpackPath},
        {"closeAfterLaunch", closeAfterLaunchCheck->isChecked()},
        {"showSnapshots", showSnapshotsCheck->isChecked()},
        {"theme", static_cast<int>(theme)},
        {"look", look.toJson()},
        {"autoUpdate", autoUpdate},
        {"recentVersions", savedRecentVersions}
    };
    QSaveFile file(settingsFilePath);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "Nie można zapisać ustawień Minlaucher:"
                   << settingsFilePath << file.errorString();
        return;
    }
    const QByteArray contents =
        QJsonDocument(settings).toJson(QJsonDocument::Indented);
    if (file.write(contents) != contents.size()) {
        qWarning() << "Nie udało się zapisać pełnego pliku ustawień Minlaucher:"
                   << settingsFilePath << file.errorString();
        file.cancelWriting();
        return;
    }
    if (!file.commit()) {
        qWarning() << "Nie udało się zatwierdzić pliku ustawień Minlaucher:"
                   << settingsFilePath << file.errorString();
    }
}

void Launcher::scheduleSettingsSave()
{
    if (settingsSaveTimer)
        settingsSaveTimer->start();
}

void Launcher::setModpackPath(const QString &path)
{
    selectedModpackPath = path;
    const bool hasModpack = !path.isEmpty();
    if (hasModpack) {
        modpackLabel->ensurePolished();
        modpackLabel->setText(modpackLabel->fontMetrics().elidedText(
            "Paczka: " + QFileInfo(path).fileName(), Qt::ElideMiddle, 340));
        modpackLabel->setToolTip(QDir::toNativeSeparators(path));
    } else {
        modpackLabel->setText("Nie wybrano paczki");
        modpackLabel->setToolTip(QString());
    }
    const bool editable = !installer && !minecraftProcess;
    clearModpackButton->setEnabled(editable && hasModpack);
    performanceModsCheck->setEnabled(editable && !hasModpack);
}

void Launcher::applyTheme()
{
    const ThemePalette &colors = paletteFor(static_cast<int>(theme));
    // Panele są lekko przezroczyste, żeby spod nich było widać tło
    // i cząsteczki (krycie z zakładki Wygląd).
    const auto translucent = [this](const QString &hex) {
        const QColor c(hex);
        return QString("rgba(%1, %2, %3, %4)")
            .arg(c.red()).arg(c.green()).arg(c.blue())
            .arg(look.panelOpacity / 100.0, 0, 'f', 2);
    };
    const QString css = QStringLiteral(
        "QWidget#launcherWindow { color: @fg@; }"
        "QWidget { font-family: 'Segoe UI'; }"
        "QLabel { background: transparent; color: @fg@; }"
        "QDialog#settingsDialog { background: @bg@; }"
        "QTabWidget#settingsTabs::pane { background: @panelAlpha@; "
        "border-top: 2px solid @edgeLight@; "
        "border-left: 2px solid @edgeLight@; "
        "border-bottom: 2px solid @edgeDark@; "
        "border-right: 2px solid @edgeDark@; top: -2px; }"
        "QTabBar::tab { color: @muted@; background: @input@; "
        "font-family: '@pixelFont@'; font-size: 14px; "
        "padding: 6px 16px 5px 16px; margin-right: 4px; "
        "border: 2px solid @edgeDark@; border-bottom: 0; }"
        "QTabBar::tab:selected { color: @accent@; background: @panel@; "
        "border-color: @edgeLight@; }"
        "QTabBar::tab:hover { color: @fg@; }"
        "QLabel#brand { color: @fg@; font-family: '@pixelFont@'; "
        "font-size: 25px; font-weight: 700; }"
        "QLabel#sectionTitle { color: @accent@; font-family: '@pixelFont@'; "
        "font-size: 15px; font-weight: 700; }"
        "QLabel#fieldCaption { color: @muted@; font-size: 12px; "
        "font-weight: 600; }"
        "QLabel#versionInfo { color: @muted@; font-size: 11px; }"
        "QLabel#ramValue { color: @accent@; font-family: '@pixelFont@'; "
        "font-size: 23px; font-weight: 700; }"
        "QLabel#accountLabel { color: @fg@; font-size: 12px; "
        "font-weight: 600; }"
        "QLabel#skinAvatar { background: @input@; "
        "border-top: 2px solid @edgeLight@; "
        "border-left: 2px solid @edgeLight@; "
        "border-bottom: 2px solid @edgeDark@; "
        "border-right: 2px solid @edgeDark@; }"
        "QLabel#mutedLabel, QLabel#ramScale { color: @muted@; "
        "font-size: 11px; }"
        "QLabel#ramScale { font-family: Consolas; }"
        "QLabel#consoleHeading { color: @accent@; font: bold 10px Consolas; }"
        "QLabel#playTimeLabel { color: @muted@; font: 10px Consolas; }"
        "QLabel#statusLabel { color: @fg@; font: 11px Consolas; }"
        "QPushButton#screenshotThumb { padding: 0; background: @input@; "
        "border: 2px solid @edgeDark@; }"
        "QPushButton#screenshotThumb:hover { border: 2px solid @accent@; }"
        "QProgressBar#gameProgress { color: @fg@; "
        "background: @input@; border: 2px solid @edgeDark@; "
        "text-align: center; font: 10px Consolas; }"
        "QProgressBar#gameProgress::chunk { background: @accent@; }"
        "QFrame#panel { background: @panelAlpha@; "
        "border-top: 2px solid @edgeLight@; "
        "border-left: 2px solid @edgeLight@; "
        "border-bottom: 2px solid @edgeDark@; "
        "border-right: 2px solid @edgeDark@; border-radius: 0; }"
        "QFrame#statusPanel { background: @inputAlpha@; "
        "border-top: 2px solid @edgeDark@; "
        "border-left: 2px solid @edgeDark@; "
        "border-bottom: 2px solid @edgeLight@; "
        "border-right: 2px solid @edgeLight@; border-radius: 0; }"
        "QLineEdit, QComboBox { background: @input@; color: @fg@; "
        "padding: 7px 10px; border-top: 2px solid @edgeDark@; "
        "border-left: 2px solid @edgeDark@; "
        "border-bottom: 2px solid @edgeLight@; "
        "border-right: 2px solid @edgeLight@; border-radius: 0; "
        "selection-background-color: @accent@; selection-color: @input@; }"
        "QLineEdit:focus, QComboBox:focus { border: 2px solid @accent@; }"
        "QLineEdit:read-only { color: @muted@; }"
        "QLineEdit:disabled, QComboBox:disabled { color: @muted@; }"
        "QComboBox::drop-down { border: 0; width: 25px; }"
        "QComboBox QAbstractItemView { background: @panel@; color: @fg@; "
        "selection-background-color: @accent@; selection-color: @input@; "
        "border: 2px solid @edgeLight@; outline: 0; }"
        "QScrollBar:vertical { background: @input@; width: 10px; margin: 0; }"
        "QScrollBar::handle:vertical { background: @edgeLight@; "
        "min-height: 24px; }"
        "QScrollBar::handle:vertical:hover { background: @accent@; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical "
        "{ height: 0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical "
        "{ background: none; }"
        "QCheckBox { color: @fg@; spacing: 9px; font-weight: 600; }"
        "QCheckBox:focus { color: @accent@; }"
        "QCheckBox:disabled { color: @muted@; }"
        "QCheckBox::indicator { width: 16px; height: 16px; "
        "border-top: 2px solid @edgeDark@; "
        "border-left: 2px solid @edgeDark@; "
        "border-bottom: 2px solid @edgeLight@; "
        "border-right: 2px solid @edgeLight@; background: @input@; }"
        "QCheckBox::indicator:hover { border: 2px solid @accent@; }"
        "QCheckBox::indicator:checked { background: @accent@; "
        "border-top-color: @edgeLight@; border-left-color: @edgeLight@; }"
        "QSlider::groove:horizontal { height: 12px; background: @track@; "
        "border-top: 2px solid @edgeDark@; "
        "border-left: 2px solid @edgeDark@; "
        "border-bottom: 2px solid @edgeLight@; "
        "border-right: 2px solid @edgeLight@; }"
        "QSlider::sub-page:horizontal { background: @accent@; }"
        "QSlider::handle:horizontal { background: @fg@; "
        "border-top: 2px solid @edgeLight@; "
        "border-left: 2px solid @edgeLight@; "
        "border-bottom: 2px solid @edgeDark@; "
        "border-right: 2px solid @edgeDark@; width: 14px; height: 20px; "
        "margin: -6px 0; border-radius: 0; }"
        "QSlider::handle:horizontal:hover { background: @accent@; }"
        // Przyciski jak klocki: gruba dolna krawędź to "grubość" przycisku.
        // Po wciśnięciu krawędź chudnie, a margines z góry rośnie o tyle
        // samo, więc przycisk zapada się w miejscu, nic wokół nie skacze.
        "QPushButton { color: @fg@; "
        "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
        "stop:0 @btnTop@, stop:1 @btnBottom@); "
        "border: 2px solid @edgeDark@; border-bottom: 5px solid @edgeDark@; "
        "border-radius: 4px; margin-top: 0; "
        "padding: 5px 12px 4px 12px; font-weight: 700; }"
        "QPushButton:hover { color: @accent@; border-color: @accent@; "
        "border-bottom-color: @accentDark@; "
        "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
        "stop:0 @btnHoverTop@, stop:1 @btnTop@); }"
        "QPushButton:focus { border-color: @accent@; "
        "border-bottom-color: @accentDark@; }"
        "QPushButton:pressed { margin-top: 3px; "
        "border-bottom: 2px solid @accentDark@; "
        "background: @btnBottom@; }"
        "QPushButton:disabled { color: @muted@; background: @input@; "
        "border-color: @edgeDark@; margin-top: 3px; "
        "border-bottom: 2px solid @edgeDark@; }"
        "QPushButton#secondaryButton { font-size: 11px; }"
        "QPushButton#chip { padding: 3px 6px 2px 6px; font-size: 11px; "
        "border-bottom-width: 4px; }"
        "QPushButton#chip:pressed { margin-top: 2px; "
        "border-bottom-width: 2px; }"
        "QPushButton#chip:checked { color: @onAccent@; "
        "background: @accent@; border-color: @accentDark@; }"
        "QPushButton#themeButton { min-width: 94px; font-size: 11px; "
        "font-family: '@pixelFont@'; }"
        "QPushButton#folderButton { padding: 4px 6px 3px 6px; "
        "font-size: 11px; }"
        "QPushButton#recentButton { padding: 2px 9px 1px 9px; "
        "font-size: 10px; border-radius: 9px; "
        "border-bottom-width: 4px; }"
        "QPushButton#recentButton:pressed { margin-top: 2px; "
        "border-bottom-width: 2px; }"
        "QPushButton#playButton { color: @onAccent@; "
        "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
        "stop:0 @accentLight@, stop:1 @accent@); "
        "border: 2px solid @accentDark@; border-bottom: 7px solid @accentDark@; "
        "border-radius: 6px; padding: 8px 14px 6px 14px; "
        "font-family: '@pixelFont@'; font-size: 19px; font-weight: 700; }"
        "QPushButton#playButton:hover { color: @onAccent@; "
        "border-color: @fg@; border-bottom-color: @accentDark@; "
        "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, "
        "stop:0 @accentHover@, stop:1 @accentLight@); }"
        "QPushButton#playButton:pressed { margin-top: 5px; "
        "border-bottom: 2px solid @accentDark@; background: @accent@; }"
        "QPushButton#playButton:disabled { color: @muted@; "
        "background: @track@; border-color: @edgeDark@; margin-top: 5px; "
        "border-bottom: 2px solid @edgeDark@; }")
        .replace("@panelAlpha@", translucent(colors.panel))
        .replace("@inputAlpha@", translucent(colors.input))
        .replace("@bg@", colors.background)
        .replace("@btnTop@", QColor(colors.panel).lighter(150).name())
        .replace("@btnBottom@", colors.panel)
        .replace("@btnHoverTop@", QColor(colors.panel).lighter(185).name())
        .replace("@accentLight@", QColor(colors.accent).lighter(118).name())
        .replace("@accentHover@", QColor(colors.accent).lighter(135).name())
        .replace("@accentDark@", QColor(colors.accent).darker(175).name())
        .replace("@onAccent@", colors.input)
        .replace("@fg@", colors.foreground)
        .replace("@pixelFont@",
                 pixelFontFamily.isEmpty() ? QStringLiteral("Segoe UI")
                                           : pixelFontFamily)
        .replace("@muted@", colors.muted)
        .replace("@accent@", colors.accent)
        .replace("@panel@", colors.panel)
        .replace("@input@", colors.input)
        .replace("@edgeLight@", colors.edgeLight)
        .replace("@edgeDark@", colors.edgeDark)
        .replace("@track@", colors.track);
    setStyleSheet(css);

    for (QPushButton *button : findChildren<QPushButton *>("themeButton")) {
        if (button->property("isThemeButton").toBool())
            button->setText("Motyw: " + colors.name);
    }

    if (logoLabel) {
        const QByteArray svg = QStringLiteral(
            "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16' "
            "viewBox='0 0 16 16' shape-rendering='crispEdges'>"
            "<rect x='6' y='1' width='4' height='2' fill='%1'/>"
            "<rect x='4' y='3' width='8' height='3' fill='%1'/>"
            "<rect x='2' y='6' width='12' height='4' fill='%1'/>"
            "<rect x='4' y='10' width='8' height='3' fill='%1'/>"
            "<rect x='6' y='13' width='4' height='2' fill='%2'/>"
            "<rect x='7' y='4' width='2' height='2' fill='%2'/>"
            "</svg>")
                                .arg(colors.accent, colors.edgeLight)
                                .toUtf8();
        QSvgRenderer renderer(svg);
        const qreal dpr = devicePixelRatioF();
        QPixmap mark(QSize(40, 40) * dpr);
        mark.setDevicePixelRatio(dpr);
        mark.fill(Qt::transparent);
        QPainter painter(&mark);
        renderer.render(&painter, QRectF(0, 0, 40, 40));
        painter.end();
        logoLabel->setPixmap(mark);
    }

    auto *brand = findChild<QLabel *>("brand");
    if (brand) {
        auto *shadow = new QGraphicsDropShadowEffect(brand);
        shadow->setBlurRadius(0);
        shadow->setOffset(3, 3);
        shadow->setColor(QColor(colors.edgeDark));
        brand->setGraphicsEffect(shadow);
    }
    if (!pixelFontFamily.isEmpty() && ramValueLabel)
        ramValueLabel->setFont(QFont(pixelFontFamily, 21, QFont::Bold));
    if (skinAvatarLabel && !premiumSkinLoaded)
        setDefaultAvatar(skinAvatarLabel->toolTip());
    if (trayIcon)
        trayIcon->setIcon(windowIcon());

    rebuildBackground();
    applyParticles();
}

void Launcher::rebuildBackground()
{
    // Statyczne tło (kafelki, formacje, grzbiet, winieta) rysujemy raz do
    // bufora; paintEvent tylko je kopiuje. Wcześniej całość była liczona
    // od nowa przy każdej klatce animacji.
    const ThemePalette &colors = paletteFor(static_cast<int>(theme));
    const qreal dpr = devicePixelRatioF();
    backgroundCache = QPixmap(size() * dpr);
    backgroundCache.setDevicePixelRatio(dpr);
    QPainter painter(&backgroundCache);
    paintBackground(painter, size(), look.background,
                    {QColor(colors.background), QColor(colors.accent),
                     QColor(colors.foreground), QColor(colors.edgeLight),
                     QColor(colors.edgeDark)});
}

void Launcher::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    if (backgroundCache.isNull() ||
        backgroundCache.devicePixelRatio() != devicePixelRatioF() ||
        backgroundCache.deviceIndependentSize().toSize() != size()) {
        rebuildBackground();
    }
    painter.drawPixmap(event->rect(), backgroundCache,
                       QRectF(QPointF(event->rect().topLeft()) *
                                  backgroundCache.devicePixelRatio(),
                              QSizeF(event->rect().size()) *
                                  backgroundCache.devicePixelRatio()));

    particles.paint(painter, event->rect());
}

void Launcher::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    rebuildBackground();
    applyParticles();
}

void Launcher::applyParticles()
{
    const ThemePalette &colors = paletteFor(static_cast<int>(theme));
    particles.apply(look, QColor(colors.accent), size(),
                    decorationTimer != nullptr);
    update();
    updateAnimationState();
}

void Launcher::openSettings()
{
    if (settingsDialog) {
        settingsDialog->show();
        settingsDialog->raise();
        settingsDialog->activateWindow();
        return;
    }
    QStringList themeNames;
    for (int i = 0; i < 4; ++i)
        themeNames.append(paletteFor(i).name);
    auto *dialog = new SettingsDialog(look, static_cast<int>(theme), themeNames,
                                      autoUpdate, pixelFontFamily, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    settingsDialog = dialog;
    connect(dialog, &SettingsDialog::lookChanged, this, [this, dialog]() {
        const LookSettings next = dialog->look();
        const bool restyle = next.background != look.background ||
                             next.panelOpacity != look.panelOpacity;
        look = next;
        if (restyle)
            applyTheme();
        else
            applyParticles();
        scheduleSettingsSave();
    });
    connect(dialog, &SettingsDialog::themeChanged, this, [this](int index) {
        theme = static_cast<Theme>(qBound(0, index, 3));
        applyTheme();
        scheduleSettingsSave();
    });
    connect(dialog, &SettingsDialog::autoUpdateChanged, this, [this](bool on) {
        autoUpdate = on;
        updater->setAutoCheck(on);
        scheduleSettingsSave();
    });
    connect(dialog, &SettingsDialog::checkUpdatesRequested,
            updater, &Updater::checkNow);
    connect(dialog, &SettingsDialog::openSettingsFolder, this, [this]() {
        openFolder(QFileInfo(settingsFilePath).absolutePath(),
                   "Folder ustawień");
    });
    dialog->show();
}

void Launcher::setStatus(const QString &message)
{
    statusLabel->setText(message);
    statusLabel->setToolTip(message);
    if (!isVisible())
        return;
    statusAnimation->stop();
    statusOpacity->setOpacity(0.55);
    statusAnimation->start();
}

void Launcher::openFolder(const QString &path, const QString &description)
{
    if (!QDir().mkpath(path)) {
        QMessageBox::critical(
            this, "Nie można otworzyć folderu",
            "Nie udało się utworzyć " + description + ":\n" + path);
        return;
    }

    const QString absolutePath = QDir(path).absolutePath();
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(absolutePath))) {
        QMessageBox::critical(
            this, "Nie można otworzyć folderu",
            "System nie mógł otworzyć " + description + ":\n" + absolutePath);
    }
}

void Launcher::updatePlayTime()
{
    if (!gameSessionTimer.isValid())
        return;

    const qint64 seconds = gameSessionTimer.elapsed() / 1000;
    const qint64 hours = seconds / 3600;
    const qint64 minutes = (seconds / 60) % 60;
    const qint64 remainingSeconds = seconds % 60;
    playTimeLabel->setText(
        QString("Czas gry: %1:%2:%3")
            .arg(hours, 2, 10, QChar('0'))
            .arg(minutes, 2, 10, QChar('0'))
            .arg(remainingSeconds, 2, 10, QChar('0')));
}

void Launcher::updateScreenshotStrip()
{
    // Miniatury dekodujemy w osobnym wątku — duże zrzuty 4K nie blokują
    // już startu launchera.
    const quint64 generation = ++screenshotGeneration;
    const QString directory =
        QDir(gameDirectoryPath()).filePath("screenshots");
    using Thumbnail = QPair<QString, QImage>;
    auto results = std::make_shared<QVector<Thumbnail>>();
    QThread *thread = QThread::create([directory, results]() {
        const QDir screenshotsDirectory(directory);
        if (!screenshotsDirectory.exists())
            return;
        const QFileInfoList files = screenshotsDirectory.entryInfoList(
            {"*.png", "*.jpg", "*.jpeg"}, QDir::Files, QDir::Time);
        const QSize target(ThumbnailWidth - 4, ThumbnailHeight - 4);
        for (const QFileInfo &info : files) {
            if (results->size() >= MaxScreenshots)
                break;
            QImageReader reader(info.absoluteFilePath());
            reader.setAutoTransform(true);
            const QSize original = reader.size();
            if (original.isValid())
                reader.setScaledSize(
                    original.scaled(target, Qt::KeepAspectRatio));
            QImage image = reader.read();
            if (image.isNull())
                continue;
            if (image.width() > target.width() ||
                image.height() > target.height()) {
                image = image.scaled(target, Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation);
            }
            results->append({info.absoluteFilePath(), image});
        }
    });
    connect(thread, &QThread::finished, this,
            [this, results, generation]() {
        if (generation != screenshotGeneration)
            return;
        while (QLayoutItem *item = screenshotsLayout->takeAt(0)) {
            if (QWidget *widget = item->widget())
                widget->deleteLater();
            delete item;
        }
        for (const auto &thumbnail : *results) {
            const QString path = thumbnail.first;
            auto *button = new QPushButton(screenshotsContainer);
            button->setObjectName("screenshotThumb");
            button->setFixedSize(ThumbnailWidth, ThumbnailHeight);
            button->setIcon(QPixmap::fromImage(thumbnail.second));
            button->setIconSize(thumbnail.second.size());
            button->setCursor(Qt::PointingHandCursor);
            button->setFocusPolicy(Qt::NoFocus);
            button->setToolTip(QFileInfo(path).fileName() +
                               "\nKliknij, aby otworzyć");
            connect(button, &QPushButton::clicked, this, [path]() {
                QDesktopServices::openUrl(QUrl::fromLocalFile(path));
            });
            screenshotsLayout->addWidget(button);
        }
        screenshotsBox->setVisible(!results->isEmpty());
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}

void Launcher::setDefaultAvatar(const QString &tooltip)
{
    if (!skinAvatarLabel)
        return;

    const ThemePalette &colors = paletteFor(static_cast<int>(theme));
    QPixmap avatar(40, 40);
    avatar.fill(QColor(colors.panel));
    QPainter painter(&avatar);
    painter.fillRect(6, 5, 28, 30, QColor(colors.edgeDark));
    painter.fillRect(8, 8, 24, 24, QColor(colors.foreground));
    painter.fillRect(8, 8, 24, 7, QColor(colors.muted));
    painter.fillRect(8, 15, 5, 9, QColor(colors.edgeDark));
    painter.fillRect(27, 15, 5, 9, QColor(colors.edgeDark));
    painter.fillRect(13, 19, 5, 4, QColor(colors.accent));
    painter.fillRect(22, 19, 5, 4, QColor(colors.accent));
    painter.fillRect(18, 27, 5, 2, QColor(colors.edgeDark));
    painter.end();
    skinAvatarLabel->setPixmap(avatar);
    skinAvatarLabel->setToolTip(tooltip);
    premiumSkinLoaded = false;
}

void Launcher::scheduleSkinLookup()
{
    ++skinLookupGeneration;
    setDefaultAvatar("Sprawdzanie publicznego profilu premium...");
    skinLookupTimer->start();
}

void Launcher::loadPremiumSkin()
{
    const QString requestedName = nickInput->text().trimmed();
    static const QRegularExpression validName("^[A-Za-z0-9_]{3,16}$");
    if (!validName.match(requestedName).hasMatch()) {
        setDefaultAvatar(
            "Skin wczyta się po wpisaniu nicku konta premium Minecraft Java.");
        return;
    }

    const quint64 generation = skinLookupGeneration;
    const auto isCurrentLookup = [this, generation, requestedName]() {
        return generation == skinLookupGeneration &&
               nickInput->text().trimmed() == requestedName;
    };
    QNetworkRequest profileRequest(QUrl(
        "https://api.mojang.com/users/profiles/minecraft/" + requestedName));
    profileRequest.setHeader(QNetworkRequest::UserAgentHeader,
                             "Minlaucher/1.0");
    profileRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                                QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *profileReply = network->get(profileRequest);
    connect(profileReply, &QNetworkReply::finished, this,
            [this, profileReply, isCurrentLookup, requestedName]() {
        const int statusCode = profileReply
            ->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = profileReply->readAll();
        const QString networkError = profileReply->errorString();
        profileReply->deleteLater();
        if (!isCurrentLookup())
            return;
        if (statusCode == 404 || statusCode == 204) {
            setDefaultAvatar(
                "Nie znaleziono publicznego profilu premium dla tego nicku.");
            return;
        }
        if (statusCode != 200) {
            qWarning() << "Nie udało się wyszukać profilu premium:"
                       << statusCode << networkError;
            setDefaultAvatar(
                "Nie można pobrać profilu. Sprawdź połączenie internetowe.");
            return;
        }

        QJsonParseError parseError;
        const QJsonDocument profileDocument =
            QJsonDocument::fromJson(data, &parseError);
        const QString uuid =
            profileDocument.object().value("id").toString();
        static const QRegularExpression validUuid("^[0-9a-fA-F]{32}$");
        if (parseError.error != QJsonParseError::NoError ||
            !profileDocument.isObject() ||
            !validUuid.match(uuid).hasMatch()) {
            qWarning() << "Mojang zwrócił nieprawidłowy profil gracza.";
            setDefaultAvatar("Nie udało się odczytać profilu gracza.");
            return;
        }

        QNetworkRequest sessionRequest(QUrl(
            "https://sessionserver.mojang.com/session/minecraft/profile/" +
            uuid + "?unsigned=false"));
        sessionRequest.setHeader(QNetworkRequest::UserAgentHeader,
                                 "Minlaucher/1.0");
        sessionRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                                    QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply *sessionReply = network->get(sessionRequest);
        connect(sessionReply, &QNetworkReply::finished, this,
                [this, sessionReply, isCurrentLookup, requestedName]() {
            const int status = sessionReply
                ->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray data = sessionReply->readAll();
            const QString error = sessionReply->errorString();
            sessionReply->deleteLater();
            if (!isCurrentLookup())
                return;
            if (status != 200) {
                qWarning() << "Nie udało się pobrać tekstur profilu:"
                           << status << error;
                setDefaultAvatar("Profil nie udostępnia danych skina.");
                return;
            }

            QJsonParseError parseError;
            const QJsonDocument sessionDocument =
                QJsonDocument::fromJson(data, &parseError);
            if (parseError.error != QJsonParseError::NoError ||
                !sessionDocument.isObject()) {
                qWarning() << "Dane skina mają nieprawidłowy format JSON.";
                setDefaultAvatar("Nie udało się odczytać danych skina.");
                return;
            }

            QString encodedTextures;
            for (const QJsonValue &value :
                 sessionDocument.object().value("properties").toArray()) {
                const QJsonObject property = value.toObject();
                if (property.value("name").toString() == "textures") {
                    encodedTextures = property.value("value").toString();
                    break;
                }
            }
            const QJsonDocument texturesDocument =
                QJsonDocument::fromJson(QByteArray::fromBase64(
                                            encodedTextures.toLatin1()),
                                        &parseError);
            const QString textureUrl =
                texturesDocument.object()
                    .value("textures").toObject()
                    .value("SKIN").toObject()
                    .value("url").toString();
            QUrl url(textureUrl);
            if (encodedTextures.isEmpty() ||
                parseError.error != QJsonParseError::NoError ||
                !texturesDocument.isObject() ||
                (url.scheme() != "http" && url.scheme() != "https") ||
                url.host() != "textures.minecraft.net") {
                setDefaultAvatar(
                    "Ten profil nie ma dostępnego skina premium.");
                return;
            }
            url.setScheme("https");

            QNetworkRequest textureRequest(url);
            textureRequest.setHeader(QNetworkRequest::UserAgentHeader,
                                     "Minlaucher/1.0");
            textureRequest.setAttribute(
                QNetworkRequest::RedirectPolicyAttribute,
                QNetworkRequest::NoLessSafeRedirectPolicy);
            QNetworkReply *textureReply = network->get(textureRequest);
            connect(textureReply, &QNetworkReply::finished, this,
                    [this, textureReply, isCurrentLookup, requestedName]() {
                const int textureStatus = textureReply
                    ->attribute(QNetworkRequest::HttpStatusCodeAttribute)
                    .toInt();
                const QByteArray imageData = textureReply->readAll();
                const QString error = textureReply->errorString();
                textureReply->deleteLater();
                if (!isCurrentLookup())
                    return;
                if (textureStatus != 200) {
                    qWarning() << "Nie udało się pobrać tekstury skina:"
                               << textureStatus << error;
                    setDefaultAvatar("Nie można pobrać tekstury skina.");
                    return;
                }

                const QImage skin = QImage::fromData(imageData);
                const bool modernSkin =
                    skin.width() == 64 && skin.height() == 64;
                const bool legacySkin =
                    skin.width() == 64 && skin.height() == 32;
                if (!modernSkin && !legacySkin) {
                    qWarning() << "Tekstura profilu ma nieprawidłowy rozmiar:"
                               << skin.size();
                    setDefaultAvatar("Tekstura skina ma nieprawidłowy format.");
                    return;
                }

                QImage head = skin.copy(8, 8, 8, 8).convertToFormat(
                    QImage::Format_ARGB32);
                if (modernSkin) {
                    QPainter headPainter(&head);
                    headPainter.setCompositionMode(
                        QPainter::CompositionMode_SourceOver);
                    headPainter.drawImage(QPoint(0, 0), skin.copy(40, 8, 8, 8));
                }
                skinAvatarLabel->setPixmap(QPixmap::fromImage(head).scaled(
                    40, 40, Qt::IgnoreAspectRatio, Qt::FastTransformation));
                skinAvatarLabel->setToolTip(
                    "Skin premium gracza " + requestedName +
                    " (wczytany publicznie, bez logowania w launcherze).");
                premiumSkinLoaded = true;
            });
        });
    });
}

void Launcher::setControlsEnabled(bool enabled)
{
    refreshButton->setEnabled(enabled);
    versionBox->setEnabled(enabled);
    fabricCheck->setEnabled(enabled);
    performanceModsCheck->setEnabled(enabled && selectedModpackPath.isEmpty());
    modpackButton->setEnabled(enabled);
    addModsButton->setEnabled(enabled);
    clearModpackButton->setEnabled(enabled && !selectedModpackPath.isEmpty());
    closeAfterLaunchCheck->setEnabled(enabled);
    showSnapshotsCheck->setEnabled(enabled);
    recentVersionsContainer->setEnabled(enabled);
    nickInput->setEnabled(enabled);
    ramSlider->setEnabled(enabled);
    accountButton->setEnabled(enabled);
}

void Launcher::refreshRamCapacity()
{
    const RamCapacity capacity = detectRamCapacity();
    maximumRamGb = capacity.maximumGb;
    totalRamGb = capacity.totalGb;
    availableRamGb = capacity.availableGb;
}

void Launcher::updateRamInfo()
{
    const int selectedRam = ramSlider->value();
    ramValueLabel->setText(QString("%1 GB").arg(selectedRam));
    QString info;
    if (totalRamGb > 0) {
        info = QString("Wykryto %1 GB RAM, wolne %2 GB • bezpieczny limit %3 GB")
                   .arg(totalRamGb)
                   .arg(availableRamGb)
                   .arg(maximumRamGb);
    } else {
        info = QString("Bezpieczny limit: %1 GB").arg(maximumRamGb);
    }
    if (selectedRam <= 2)
        info += "\nNowe wersje i mody zwykle potrzebują co najmniej 4 GB.";
    else if (selectedRam >= 12)
        info += "\nPonad 10 GB rzadko pomaga i może wydłużać przycięcia GC.";
    ramInfoLabel->setText(info);
}

void Launcher::updateAccountUi()
{
    if (microsoftAuth->isAuthenticated()) {
        accountLabel->setText("Microsoft • " + microsoftAuth->playerName());
        accountButton->setText("Wyloguj");
        accountButton->setToolTip("Wyloguj z konta Microsoft");
    } else {
        accountLabel->setText("Tryb offline");
        accountButton->setText("Zaloguj Microsoft");
        accountButton->setToolTip("Zaloguj się na konto Microsoft.");
    }
}

void Launcher::handleMicrosoftLogin()
{
    if (!microsoftAuth)
        return;
    if (microsoftAuth->isAuthenticated()) {
        const auto answer = QMessageBox::question(
            this, "Wylogować z Microsoft?",
            "Czy wylogować konto " + microsoftAuth->playerName() + "?",
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (answer == QMessageBox::Yes)
            microsoftAuth->signOut();
        return;
    }
    accountButton->setEnabled(false);
    microsoftAuth->beginSignIn();
}

QString Launcher::gameOutputTail(int maxLines) const
{
    QFile file(gameOutputLogPath);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    constexpr qint64 tailBytes = 16 * 1024;
    if (file.size() > tailBytes)
        file.seek(file.size() - tailBytes);
    QString text = QString::fromUtf8(file.readAll());
    if (text.startsWith(QChar(0xFEFF)))
        text.remove(0, 1);
    QStringList lines = text
                            .split('\n', Qt::SkipEmptyParts);
    for (QString &line : lines) {
        if (line.endsWith('\r'))
            line.chop(1);
    }
    if (lines.size() > maxLines)
        lines = lines.mid(lines.size() - maxLines);
    return lines.join('\n');
}

void Launcher::showTrayIcon()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    if (!trayIcon) {
        trayIcon = new QSystemTrayIcon(windowIcon(), this);
        auto *menu = new QMenu(this);
        QAction *showAction = menu->addAction("Pokaż launcher");
        QAction *stopAction = menu->addAction("Zamknij Minecrafta");
        connect(showAction, &QAction::triggered,
                this, &Launcher::restoreFromTray);
        connect(stopAction, &QAction::triggered, this, [this]() {
            if (!minecraftProcess ||
                minecraftProcess->state() == QProcess::NotRunning) {
                return;
            }
            userRequestedGameStop = true;
            minecraftProcess->terminate();
        });
        trayIcon->setContextMenu(menu);
        connect(trayIcon, &QSystemTrayIcon::activated, this,
                [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger ||
                reason == QSystemTrayIcon::DoubleClick) {
                restoreFromTray();
            }
        });
    }
    trayIcon->setToolTip("Minlaucher — Minecraft działa");
    trayIcon->show();
}

void Launcher::restoreFromTray()
{
    runningHiddenForGame = false;
    QApplication::setQuitOnLastWindowClosed(true);
    if (trayIcon)
        trayIcon->hide();
    showNormal();
    raise();
    activateWindow();
}

void Launcher::finishGameSession()
{
    playButton->setText("Uruchom Minecraft");
    playButton->setEnabled(true);
    progressBar->hide();
    setControlsEnabled(true);
    playTimeTimer->stop();
    updatePlayTime();
    updateScreenshotStrip();
    updateVersionInfo();
    updateAnimationState();
}

void Launcher::launchMinecraft(const QString &program,
                               const QStringList &arguments,
                               const QString &workingDirectory)
{
    auto *process = new QProcess(this);
    QPointer<QProcess> processGuard(process);
    minecraftProcess = process;
    userRequestedGameStop = false;
    Performance::preferHighPerformanceGpu(program);
    process->setProgram(program);
    process->setArguments(arguments);
    process->setWorkingDirectory(workingDirectory);
    // Wyjście gry trafia do pliku zamiast w próżnię — przy awarii można
    // pokazać graczowi ostatnie linie (np. błędy JVM, których nie ma
    // w logs/latest.log).
    QDir().mkpath(QFileInfo(gameOutputLogPath).absolutePath());
    process->setProcessChannelMode(QProcess::MergedChannels);
    // Gra pisze w UTF-8 (patrz argumenty JVM). BOM na początku sprawia, że
    // Notatnik i inne edytory nie zgadują kodowania i nie robią krzaków.
    {
        QFile log(gameOutputLogPath);
        if (log.open(QIODevice::WriteOnly | QIODevice::Truncate))
            log.write("\xEF\xBB\xBF");
    }
    process->setStandardOutputFile(gameOutputLogPath, QIODevice::Append);

    connect(process, &QProcess::started, this, [this, processGuard]() {
        if (processGuard != minecraftProcess)
            return;
        Performance::raisePriority(processGuard->processId());
        const QString launchedVersion = versionBox->currentText();
        if (!launchedVersion.isEmpty()) {
            recentVersions.removeAll(launchedVersion);
            recentVersions.prepend(launchedVersion);
            while (recentVersions.size() > 5)
                recentVersions.removeLast();
            updateRecentVersionButtons();
            scheduleSettingsSave();
        }
        gameSessionTimer.start();
        updateAnimationState();
        updatePlayTime();
        playTimeTimer->start();
        playButton->setText("Zamknij MC");
        playButton->setEnabled(true);
        accountButton->setEnabled(false);
        progressBar->hide();
        setStatus("Minecraft działa. Kliknij „Zamknij MC”, aby go zakończyć." +
                  modsNote);
        statusLabel->setToolTip(modsDetails.trimmed());
        if (closeAfterLaunchCheck->isChecked()) {
            saveSettings();
            runningHiddenForGame = true;
            QApplication::setQuitOnLastWindowClosed(false);
            hide();
            showTrayIcon();
        }
    });
    connect(process,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, processGuard](int exitCode,
                                       QProcess::ExitStatus exitStatus) {
        if (!processGuard || processGuard != minecraftProcess)
            return;
        minecraftProcess->deleteLater();
        minecraftProcess = nullptr;
        const bool requestedStop = userRequestedGameStop;
        userRequestedGameStop = false;
        finishGameSession();

        const bool gameFailed =
            !requestedStop &&
            (exitStatus == QProcess::CrashExit || exitCode != 0);
        if (!gameFailed) {
            setStatus(requestedStop
                          ? QString("Minecraft został zamknięty.")
                          : QString("Minecraft zamknięty (kod %1).")
                                .arg(exitCode));
            if (runningHiddenForGame)
                QApplication::quit();
            else if (trayIcon)
                trayIcon->hide();
            return;
        }

        const QString summary =
            exitStatus == QProcess::CrashExit
                ? QString("Minecraft został nieoczekiwanie zamknięty.")
                : QString("Minecraft zakończył się błędem (kod %1).")
                      .arg(exitCode);
        setStatus(summary);
        // Po awarii następny start robi pełne sprawdzenie plików i modów.
        VanillaInstaller::invalidateQuickLaunch(gameDirectoryPath());
        // Po awarii pokazujemy launcher zamiast cicho się zamykać.
        if (runningHiddenForGame || !isVisible())
            restoreFromTray();
        else if (trayIcon)
            trayIcon->hide();

        QMessageBox box(QMessageBox::Warning, "Minecraft zakończył się błędem",
                        summary + "\n\nSzczegóły znajdziesz w raportach "
                                  "błędów lub w logu gry.",
                        QMessageBox::NoButton, this);
        const QString tail = gameOutputTail(40);
        if (!tail.isEmpty())
            box.setDetailedText(tail);
        QPushButton *reportsButton =
            box.addButton("Otwórz raporty błędów", QMessageBox::ActionRole);
        QPushButton *logButton =
            box.addButton("Otwórz log", QMessageBox::ActionRole);
        box.addButton(QMessageBox::Close);
        box.exec();
        const QString gameDirectory = gameDirectoryPath();
        if (box.clickedButton() == reportsButton) {
            const QString crashReports =
                QDir(gameDirectory).filePath("crash-reports");
            openFolder(QDir(crashReports).exists()
                           ? crashReports
                           : QDir(gameDirectory).filePath("logs"),
                       "folderu raportów");
        } else if (box.clickedButton() == logButton) {
            QDesktopServices::openUrl(
                QUrl::fromLocalFile(gameOutputLogPath));
        }
    });
    connect(process, &QProcess::errorOccurred, this,
            [this, processGuard](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !processGuard ||
            processGuard != minecraftProcess) {
            return;
        }
        const QString details = processGuard->errorString();
        processGuard->deleteLater();
        minecraftProcess = nullptr;
        finishGameSession();
        setStatus("Nie udało się uruchomić Minecrafta: " + details);
        QMessageBox::critical(this, "Błąd uruchamiania", details);
    });

    setControlsEnabled(false);
    playButton->setEnabled(false);
    setStatus("Uruchamianie Minecrafta...");
    process->start();
}

void Launcher::closeMinecraft()
{
    if (!minecraftProcess ||
        minecraftProcess->state() == QProcess::NotRunning) {
        return;
    }

    const auto answer = QMessageBox::question(
        this, "Zamknąć Minecrafta?",
        "Czy na pewno zamknąć działającą grę?\n"
        "Niezapisany postęp może zostać utracony.",
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (answer != QMessageBox::Yes || !minecraftProcess)
        return;

    QPointer<QProcess> process = minecraftProcess;
    userRequestedGameStop = true;
    playButton->setEnabled(false);
    playButton->setText("Zamykanie...");
    setStatus("Wysyłanie polecenia zamknięcia do Minecrafta...");
    process->terminate();
    QTimer::singleShot(4000, this, [this, process]() {
        if (!process || process->state() == QProcess::NotRunning)
            return;

        const auto forceClose = QMessageBox::question(
            this, "Gra nadal działa",
            "Minecraft nie zamknął się normalnie. Wymusić zamknięcie?",
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (forceClose == QMessageBox::Yes && process) {
            process->kill();
        } else if (process && process == minecraftProcess) {
            userRequestedGameStop = false;
            playButton->setText("Zamknij MC");
            playButton->setEnabled(true);
            setStatus("Minecraft nadal działa.");
        }
    });
}

bool Launcher::loadCachedManifest()
{
    QFile file(manifestCachePath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return false;
    const QJsonArray list = document.object().value("versions").toArray();
    if (list.isEmpty())
        return false;
    manifestVersions = list;
    return true;
}

void Launcher::populateVersionBox()
{
    const QString keep = versionBox->currentText().isEmpty()
                             ? preferredVersion
                             : versionBox->currentText();
    {
        // Blokada sygnałów: wcześniej clear()/addItem() wywoływały
        // versionSelected() i nadpisywały zapamiętaną wersję pierwszą
        // z listy, więc wybór gracza nigdy nie był przywracany.
        const QSignalBlocker blocker(versionBox);
        versionBox->clear();
        versions = QJsonObject();
        const bool includeHistorical = showSnapshotsCheck->isChecked();
        for (const QJsonValue &value : std::as_const(manifestVersions)) {
            const QJsonObject item = value.toObject();
            const QString type = item.value("type").toString();
            const bool isRelease = type == "release";
            const bool isHistorical = type == "snapshot" ||
                                      type == "old_beta" ||
                                      type == "old_alpha";
            if (!isRelease && (!includeHistorical || !isHistorical))
                continue;

            const QString id = item.value("id").toString();
            const QString url = item.value("url").toString();
            if (id.isEmpty() || url.isEmpty())
                continue;

            versions.insert(id, item);
            versionBox->addItem(id, url);
        }

        int index = versionBox->findText(keep);
        if (index < 0)
            index = versionBox->findText(preferredVersion);
        if (index < 0 && versionBox->count() > 0)
            index = 0;
        versionBox->setCurrentIndex(index);
    }
    versionSelected(versionBox->currentIndex());
    updateRecentVersionButtons();
}

void Launcher::loadVersions()
{
    // Najpierw lista z dysku — launcher od razu jest gotowy do gry,
    // także bez internetu. Potem odświeżamy ją z serwera Mojang.
    if (manifestVersions.isEmpty() && loadCachedManifest()) {
        populateVersionBox();
        setStatus(QString("Wczytano %1 wersji z pamięci. Sprawdzanie "
                          "aktualizacji listy...")
                      .arg(versionBox->count()));
    } else {
        setStatus("Pobieranie listy wersji Minecrafta...");
    }
    refreshButton->setEnabled(false);

    QNetworkRequest request(
        QUrl("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Minlaucher/1.0");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(15000);

    QNetworkReply *reply = network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        refreshButton->setEnabled(!installer && !minecraftProcess);
        if (reply->error() != QNetworkReply::NoError) {
            if (!manifestVersions.isEmpty()) {
                setStatus("Brak połączenia z serwerem Mojang — używam "
                          "zapisanej listy wersji (tryb offline).");
            } else {
                setStatus("Błąd pobierania listy wersji: " +
                          reply->errorString());
            }
            return;
        }

        const QByteArray data = reply->readAll();
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
        const QJsonArray list = doc.object().value("versions").toArray();
        if (parseError.error != QJsonParseError::NoError || !doc.isObject() ||
            list.isEmpty()) {
            setStatus("Serwer Mojang zwrócił nieprawidłową listę wersji.");
            return;
        }

        manifestVersions = list;
        if (QDir().mkpath(QFileInfo(manifestCachePath).absolutePath())) {
            QSaveFile cache(manifestCachePath);
            if (!cache.open(QIODevice::WriteOnly) ||
                cache.write(data) != data.size() || !cache.commit()) {
                qWarning() << "Nie udało się zapisać listy wersji:"
                           << manifestCachePath;
            }
        }

        populateVersionBox();
        if (versionBox->count() == 0) {
            setStatus("Manifest nie zawiera stabilnych wydań.");
            return;
        }
        setStatus(QString("Pobrano %1 wersji. Najnowsze wydanie: %2.")
                      .arg(versionBox->count())
                      .arg(doc.object().value("latest").toObject()
                               .value("release").toString()));
    });
}

void Launcher::versionSelected(int index)
{
    if (index < 0) {
        selectedVersionUrl.clear();
        updateVersionInfo();
        return;
    }
    selectedVersionUrl = versionBox->itemData(index).toString();
    preferredVersion = versionBox->itemText(index);
    updateVersionInfo();
    scheduleSettingsSave();
}

void Launcher::updateVersionInfo()
{
    const QString id = versionBox->currentText();
    if (id.isEmpty()) {
        versionInfoLabel->clear();
        return;
    }
    const QJsonObject item = versions.value(id).toObject();
    const QString type = item.value("type").toString();
    QString typeName = "Wydanie";
    if (type == "snapshot")
        typeName = "Snapshot";
    else if (type == "old_beta")
        typeName = "Beta";
    else if (type == "old_alpha")
        typeName = "Alfa";

    const QDir versionDirectory(
        QDir(gameDirectoryPath()).filePath("versions/" + id));
    const bool installed =
        QFileInfo::exists(versionDirectory.filePath(id + ".json")) &&
        QFileInfo::exists(versionDirectory.filePath(id + ".jar"));

    QStringList parts{typeName};
    const QString released = item.value("releaseTime").toString().left(10);
    if (!released.isEmpty())
        parts << released;
    parts << (installed ? "zainstalowana" : "do pobrania");
    versionInfoLabel->setText(parts.join("  •  "));
}

void Launcher::updateRecentVersionButtons()
{
    while (QLayoutItem *item = recentVersionsLayout->takeAt(0)) {
        if (QWidget *widget = item->widget())
            widget->deleteLater();
        delete item;
    }

    int visibleCount = 0;
    for (const QString &version : std::as_const(recentVersions)) {
        if (visibleCount >= MaxRecentVersions)
            break;
        if (versionBox->findText(version) < 0)
            continue;
        auto *button = new QPushButton(version, recentVersionsContainer);
        button->setObjectName("recentButton");
        button->setMinimumHeight(28);
        button->setMinimumWidth(64);
        button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip("Wybierz ostatnio uruchomioną wersję " + version);
        recentVersionsLayout->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, version]() {
            const int index = versionBox->findText(version);
            if (index >= 0)
                versionBox->setCurrentIndex(index);
        });
        ++visibleCount;
    }
    recentVersionsLayout->addStretch(1);
    recentVersionsCaption->setVisible(visibleCount > 0);
    recentVersionsContainer->setVisible(visibleCount > 0);
}

void Launcher::play()
{
    if (installer || minecraftProcess)
        return;
    if (!nickInput->hasAcceptableInput()) {
        QMessageBox::warning(
            this, "Nick",
            "Nick musi mieć 3-16 znaków: litery, cyfry lub _.");
        nickInput->setFocus();
        return;
    }
    if (selectedVersionUrl.isEmpty()) {
        QMessageBox::warning(
            this, "Wersja", "Najpierw pobierz listę wersji.");
        return;
    }

    const int requestedRam = ramSlider->value();
    refreshRamCapacity();
    {
        const QSignalBlocker blocker(ramSlider);
        ramSlider->setRange(1, maximumRamGb);
    }
    ramMaxLabel->setText(QString("%1 GB").arg(maximumRamGb));
    if (requestedRam > maximumRamGb) {
        ramSlider->setValue(maximumRamGb);
        QMessageBox::information(
            this, "Pamięć RAM",
            "Dostępna pamięć systemu zmieniła się. Limit został "
            "bezpiecznie dostosowany do " +
                QString::number(maximumRamGb) + " GB.");
    }
    updateRamInfo();

    const QString version = versionBox->currentText();
    const int ramGB = ramSlider->value();
    const QString gameDir = gameDirectoryPath();

    if (!QDir().mkpath(gameDir)) {
        QMessageBox::critical(
            this, "Folder gry",
            "Nie można utworzyć katalogu gry:\n" + gameDir);
        return;
    }

    playButton->setEnabled(false);
    playButton->setText("Przygotowywanie...");
    progressBar->setValue(0);
    progressBar->show();
    setControlsEnabled(false);
    const bool microsoft = microsoftAuth->isAuthenticated();
    installer = new VanillaInstaller(
        gameDir, version, selectedVersionUrl,
        microsoft ? microsoftAuth->playerName() : nickInput->text(),
        microsoft ? microsoftAuth->playerUuid() : QString(),
        microsoft ? microsoftAuth->xboxUserId() : QString(),
        microsoft ? microsoftAuth->minecraftAccessToken() : QString(),
        microsoft, ramGB, fabricCheck->isChecked(),
        fabricCheck->isChecked() ? selectedModpackPath : QString(), this);

    connect(installer, &VanillaInstaller::progressChanged,
            this, &Launcher::setStatus);
    connect(installer, &VanillaInstaller::downloadProgressChanged,
            this, [this](int completed, int total) {
        const int percent =
            total > 0 ? qBound(0, static_cast<int>(qint64(completed) * 100 /
                                                   total), 100)
                      : 0;
        progressBar->setValue(percent);
        playButton->setText(QString("Pobieranie %1%").arg(percent));
    });
    connect(installer, &VanillaInstaller::failed, this,
            [this](const QString &message) {
        installer->deleteLater();
        installer = nullptr;
        progressBar->hide();
        setControlsEnabled(true);
        playButton->setText("Uruchom Minecraft");
        playButton->setEnabled(true);
        updateVersionInfo();
        setStatus("Błąd: " + message);
        QMessageBox::critical(this, "Nie udało się uruchomić gry", message);
    });
    connect(installer, &VanillaInstaller::fabricReady, this, [this]() {
        installer->installPerformanceMods(
            performanceModsCheck->isChecked());
    });
    installer->setPerformanceModsEnabled(performanceModsCheck->isChecked());
    installer->setForceFullCheck(
        QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier));
    // Bez wyskakujących okienek: mody bez wersji dla tej wersji MC są po
    // prostu pomijane, a podsumowanie trafia do paska statusu (pełna lista
    // w podpowiedzi po najechaniu myszką).
    modsNote.clear();
    modsDetails.clear();
    statusLabel->setToolTip(QString());
    connect(installer, &VanillaInstaller::modsUpdated, this,
            [this](const QStringList &mods) {
        if (mods.isEmpty())
            return;
        modsNote += QString(" Mody: zaktualizowano %1.").arg(mods.size());
        modsDetails += "Zainstalowano / zaktualizowano:\n" +
                       mods.join("\n") + "\n\n";
    });
    connect(installer, &VanillaInstaller::modsSkipped, this,
            [this, version](const QStringList &mods) {
        if (mods.isEmpty())
            return;
        modsNote += QString(" Pominięto %1 mod(y) bez wersji na %2.")
                        .arg(mods.size())
                        .arg(version);
        modsDetails += "Brak wersji na " + version + " (pominięte):\n" +
                       mods.join("\n") + "\n\n";
    });
    connect(installer, &VanillaInstaller::readyToLaunch, this,
            [this](const QString &program, const QStringList &arguments,
                   const QString &workingDirectory) {
        installer->deleteLater();
        installer = nullptr;
        progressBar->hide();
        playButton->setText("Uruchamianie...");
        updateVersionInfo();
        launchMinecraft(program, arguments, workingDirectory);
    });
    installer->start();
}
