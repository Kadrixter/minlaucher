#include "settingsdialog.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
const char *ProjectUrl = "https://github.com/Kadrixter/minlaucher";
}

SettingsDialog::SettingsDialog(const LookSettings &look, int theme,
                               const QStringList &themeNames, bool autoUpdate,
                               const QString &pixelFont, QWidget *parent)
    : QDialog(parent), current(look), pixelFont(pixelFont)
{
    setObjectName("settingsDialog");
    setWindowTitle("Ustawienia Minlaunchera");
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setFixedWidth(490);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 14, 14, 12);
    layout->setSpacing(10);

    auto *tabs = new QTabWidget(this);
    tabs->setObjectName("settingsTabs");
    tabs->addTab(buildLookTab(themeNames), "Wygląd");
    tabs->addTab(buildGeneralTab(autoUpdate), "Ogólne");
    layout->addWidget(tabs, 1);

    setTheme(theme);

    // ---------- na samym dole: wersja i sprawdzanie aktualizacji ----------
    auto *updateBox = new QFrame(this);
    updateBox->setObjectName("statusPanel");
    auto *updateLayout = new QVBoxLayout(updateBox);
    updateLayout->setContentsMargins(12, 8, 12, 8);
    updateLayout->setSpacing(4);
    auto *updateRow = new QHBoxLayout;
    auto *versionLabel = new QLabel(
        QString("Minlaucher %1").arg(QCoreApplication::applicationVersion()),
        updateBox);
    versionLabel->setObjectName("accountLabel");
    checkButton = new QPushButton("Sprawdź aktualizacje", updateBox);
    checkButton->setObjectName("secondaryButton");
    checkButton->setMinimumHeight(32);
    checkButton->setCursor(Qt::PointingHandCursor);
    updateRow->addWidget(versionLabel);
    updateRow->addStretch();
    updateRow->addWidget(checkButton);
    updateLabel = new QLabel("Aktualizacje przychodzą z GitHuba.", updateBox);
    updateLabel->setObjectName("mutedLabel");
    updateLabel->setWordWrap(true);
    updateLayout->addLayout(updateRow);
    updateLayout->addWidget(updateLabel);
    layout->addWidget(updateBox);

    connect(checkButton, &QPushButton::clicked, this, [this]() {
        checkButton->setEnabled(false);
        updateLabel->setText("Sprawdzam...");
        emit checkUpdatesRequested();
    });
}

QLabel *SettingsDialog::caption(const QString &text, QWidget *parent) const
{
    auto *label = new QLabel(text, parent);
    label->setObjectName("fieldCaption");
    return label;
}

QButtonGroup *SettingsDialog::chips(const QVector<NamedOption> &options,
                                    const QString &selected, int columns,
                                    QGridLayout *grid, QWidget *parent)
{
    auto *group = new QButtonGroup(parent);
    group->setExclusive(true);
    for (int i = 0; i < options.size(); ++i) {
        auto *button = new QPushButton(options.at(i).second, parent);
        button->setObjectName("chip");
        button->setCheckable(true);
        button->setCursor(Qt::PointingHandCursor);
        button->setProperty("optionId", options.at(i).first);
        button->setChecked(options.at(i).first == selected);
        group->addButton(button, i);
        grid->addWidget(button, i / columns, i % columns);
    }
    return group;
}

QSlider *SettingsDialog::slider(const QString &name, int min, int max,
                                int value, double scale, const QString &suffix,
                                QGridLayout *grid, int row, QWidget *parent)
{
    auto *label = caption(name, parent);
    auto *bar = new QSlider(Qt::Horizontal, parent);
    bar->setRange(min, max);
    bar->setValue(value);
    bar->setCursor(Qt::PointingHandCursor);
    auto *valueLabel = new QLabel(parent);
    valueLabel->setObjectName("ramScale");
    valueLabel->setMinimumWidth(42);
    valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    const auto show = [valueLabel, scale, suffix](int v) {
        valueLabel->setText(scale == 1.0
                                ? QString("%1%2").arg(v).arg(suffix)
                                : QString("%1%2").arg(v * scale, 0, 'f', 1)
                                      .arg(suffix));
    };
    show(value);
    connect(bar, &QSlider::valueChanged, valueLabel, show);
    grid->addWidget(label, row, 0);
    grid->addWidget(bar, row, 1);
    grid->addWidget(valueLabel, row, 2);
    return bar;
}

QWidget *SettingsDialog::buildLookTab(const QStringList &themeNames)
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(12, 10, 12, 12);
    layout->setSpacing(6);

    const auto section = [this, page, layout](const QString &text) {
        auto *title = new QLabel(text, page);
        title->setObjectName("sectionTitle");
        layout->addSpacing(4);
        layout->addWidget(title);
    };

    // ---------- motyw i tło ----------
    section("MOTYW I TŁO");
    layout->addWidget(caption("Motyw", page));
    auto *themeGrid = new QGridLayout;
    themeGrid->setSpacing(5);
    QVector<NamedOption> themes;
    for (int i = 0; i < themeNames.size(); ++i)
        themes.append({QString::number(i), themeNames.at(i)});
    themeGroup = chips(themes, QString(), 4, themeGrid, page);
    layout->addLayout(themeGrid);

    layout->addWidget(caption("Tło", page));
    auto *backgroundGrid = new QGridLayout;
    backgroundGrid->setSpacing(5);
    backgroundGroup = chips(backgroundStyles(), current.background, 3,
                            backgroundGrid, page);
    layout->addLayout(backgroundGrid);

    auto *opacityGrid = new QGridLayout;
    opacityGrid->setHorizontalSpacing(10);
    opacitySlider = slider("Krycie paneli", 40, 100, current.panelOpacity, 1.0,
                           "%", opacityGrid, 0, page);
    opacityGrid->setColumnStretch(1, 1);
    layout->addLayout(opacityGrid);

    // ---------- cząsteczki ----------
    section("CZĄSTECZKI W TLE");
    auto *kindCaption = caption("Rodzaj  (Auto zmienia się z porą roku)", page);
    layout->addWidget(kindCaption);
    auto *kindGrid = new QGridLayout;
    kindGrid->setSpacing(5);
    kindGroup = chips(particleKinds(), current.particles, 5, kindGrid, page);
    layout->addLayout(kindGrid);

    auto *sliders = new QGridLayout;
    sliders->setHorizontalSpacing(10);
    sliders->setVerticalSpacing(4);
    countSlider = slider("Ilość", 2, 30, qRound(current.count * 10), 0.1, "x",
                         sliders, 0, page);
    sizeSlider = slider("Wielkość", 5, 25, qRound(current.size * 10), 0.1, "x",
                        sliders, 1, page);
    speedSlider = slider("Szybkość", 2, 30, qRound(current.speed * 10), 0.1,
                         "x", sliders, 2, page);
    windSlider = slider("Wiatr", 0, 12, qRound(current.wind * 4), 0.25, "x",
                        sliders, 3, page);
    sliders->setColumnStretch(1, 1);
    layout->addLayout(sliders);

    layout->addWidget(caption("Kolor", page));
    auto *colorRow = new QHBoxLayout;
    colorRow->setSpacing(4);
    colorGroup = new QButtonGroup(page);
    colorGroup->setExclusive(true);
    auto *autoColor = new QPushButton("Auto", page);
    autoColor->setObjectName("chip");
    autoColor->setCheckable(true);
    autoColor->setCursor(Qt::PointingHandCursor);
    autoColor->setProperty("optionId", QStringLiteral("auto"));
    autoColor->setToolTip("Kolory dobrane do rodzaju cząsteczek");
    colorGroup->addButton(autoColor);
    colorRow->addWidget(autoColor);
    for (const NamedOption &option : particleColors()) {
        auto *swatch = new QPushButton(page);
        swatch->setCheckable(true);
        swatch->setFixedSize(26, 26);
        swatch->setCursor(Qt::PointingHandCursor);
        swatch->setProperty("optionId", option.first);
        swatch->setToolTip(option.first);
        swatch->setStyleSheet(
            QString("QPushButton { background: %1; border: 2px solid "
                    "rgba(0,0,0,110); border-radius: 13px; margin: 0; "
                    "padding: 0; }"
                    "QPushButton:hover { border: 2px solid #ffffff; }"
                    "QPushButton:checked { border: 3px solid #ffffff; }")
                .arg(option.second));
        colorGroup->addButton(swatch);
        colorRow->addWidget(swatch);
    }
    colorRow->addStretch();
    for (QAbstractButton *button : colorGroup->buttons())
        button->setChecked(button->property("optionId").toString() ==
                           current.color);
    layout->addLayout(colorRow);

    auto *resetRow = new QHBoxLayout;
    auto *resetHint = new QLabel("Ilość, wielkość, szybkość i wiatr", page);
    resetHint->setObjectName("mutedLabel");
    auto *resetButton = new QPushButton("Domyślne", page);
    resetButton->setObjectName("secondaryButton");
    resetButton->setMinimumHeight(30);
    resetButton->setCursor(Qt::PointingHandCursor);
    resetRow->addWidget(resetHint);
    resetRow->addStretch();
    resetRow->addWidget(resetButton);
    layout->addSpacing(2);
    layout->addLayout(resetRow);
    layout->addStretch(1);

    // ---------- połączenia: każda zmiana od razu w launcherze ----------
    connect(themeGroup, &QButtonGroup::idClicked, this,
            [this](int id) { emit themeChanged(id); });
    const auto optionOf = [](QAbstractButton *button) {
        return button->property("optionId").toString();
    };
    connect(backgroundGroup, &QButtonGroup::buttonClicked, this,
            [this, optionOf](QAbstractButton *button) {
        current.background = optionOf(button);
        emit lookChanged();
    });
    connect(kindGroup, &QButtonGroup::buttonClicked, this,
            [this, optionOf](QAbstractButton *button) {
        current.particles = optionOf(button);
        emit lookChanged();
    });
    connect(colorGroup, &QButtonGroup::buttonClicked, this,
            [this, optionOf](QAbstractButton *button) {
        current.color = optionOf(button);
        emit lookChanged();
    });
    connect(opacitySlider, &QSlider::valueChanged, this, [this](int v) {
        current.panelOpacity = v;
        emit lookChanged();
    });
    connect(countSlider, &QSlider::valueChanged, this, [this](int v) {
        current.count = v / 10.0;
        emit lookChanged();
    });
    connect(sizeSlider, &QSlider::valueChanged, this, [this](int v) {
        current.size = v / 10.0;
        emit lookChanged();
    });
    connect(speedSlider, &QSlider::valueChanged, this, [this](int v) {
        current.speed = v / 10.0;
        emit lookChanged();
    });
    connect(windSlider, &QSlider::valueChanged, this, [this](int v) {
        current.wind = v / 4.0;
        emit lookChanged();
    });
    connect(resetButton, &QPushButton::clicked, this, [this]() {
        current.resetSliders();
        syncSliders();
        emit lookChanged();
    });
    return page;
}

QWidget *SettingsDialog::buildGeneralTab(bool autoUpdate)
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(12, 10, 12, 12);
    layout->setSpacing(8);

    auto *title = new QLabel("AKTUALIZACJE", page);
    title->setObjectName("sectionTitle");
    layout->addWidget(title);
    auto *autoCheck =
        new QCheckBox("Sprawdzaj aktualizacje w tle (po starcie i co 3 h)", page);
    autoCheck->setChecked(autoUpdate);
    layout->addWidget(autoCheck);
    auto *hint = new QLabel(
        "Nowa wersja pobiera się sama i instaluje, gdy gra jest wyłączona.",
        page);
    hint->setObjectName("mutedLabel");
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *filesTitle = new QLabel("PLIKI", page);
    filesTitle->setObjectName("sectionTitle");
    layout->addSpacing(6);
    layout->addWidget(filesTitle);
    auto *buttons = new QHBoxLayout;
    auto *folderButton = new QPushButton("Folder ustawień", page);
    auto *githubButton = new QPushButton("Strona na GitHubie", page);
    for (QPushButton *button : {folderButton, githubButton}) {
        button->setObjectName("secondaryButton");
        button->setMinimumHeight(32);
        button->setCursor(Qt::PointingHandCursor);
        buttons->addWidget(button);
    }
    layout->addLayout(buttons);
    layout->addStretch(1);

    connect(autoCheck, &QCheckBox::toggled, this,
            &SettingsDialog::autoUpdateChanged);
    connect(folderButton, &QPushButton::clicked, this,
            &SettingsDialog::openSettingsFolder);
    connect(githubButton, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QString::fromLatin1(ProjectUrl)));
    });
    return page;
}

void SettingsDialog::syncSliders()
{
    // setValue odpala te same połączenia co ruch suwakiem (etykiety + zapis)
    countSlider->setValue(qRound(current.count * 10));
    sizeSlider->setValue(qRound(current.size * 10));
    speedSlider->setValue(qRound(current.speed * 10));
    windSlider->setValue(qRound(current.wind * 4));
}

void SettingsDialog::setTheme(int theme)
{
    if (QAbstractButton *button = themeGroup->button(theme))
        button->setChecked(true);
}

void SettingsDialog::showUpdateResult(const QString &message)
{
    checkButton->setEnabled(true);
    updateLabel->setText(message);
}
