#pragma once

#include <QColor>
#include <QJsonObject>
#include <QPair>
#include <QRectF>
#include <QRegion>
#include <QSize>
#include <QString>
#include <QVector>

class QPainter;

// Ustawienia wyglądu z zakładki "Wygląd" (zapisywane w settings.json
// jako obiekt "look").
struct LookSettings
{
    QString background = QStringLiteral("aurora");
    int panelOpacity = 80; // krycie paneli w procentach (40-100)
    QString particles = QStringLiteral("auto");
    double count = 1.0;
    double size = 1.0;
    double speed = 1.0;
    double wind = 1.0;
    QString color = QStringLiteral("auto");

    void read(const QJsonObject &object);
    QJsonObject toJson() const;
    void resetSliders();
};

using NamedOption = QPair<QString, QString>;
// [id, nazwa] rodzajów cząsteczek, tak jak w Planie Lekcji.
const QVector<NamedOption> &particleKinds();
// [id, kolor] kolorów do wyboru ("auto" = kolory rodzaju).
const QVector<NamedOption> &particleColors();
// [id, nazwa] stylów tła.
const QVector<NamedOption> &backgroundStyles();

// Ozdoby w tle: liście, płatki, śnieg, deszcz, gwiazdki, świetliki...
// Port Decor z apki Plan Lekcji (canvas) na QPainter. Pole nie jest
// widgetem: launcher woła step() co klatkę i odświeża zwrócony obszar,
// a w paintEvent rysuje cząstki na tle, pod panelami.
class ParticleField
{
public:
    // Pełny restart przy zmianie rodzaju, koloru lub motywu; same suwaki
    // tylko dobierają/odejmują cząstki.
    void apply(const LookSettings &settings, const QColor &accent,
               const QSize &area, bool enabled);
    bool isActive() const { return !parts.isEmpty(); }
    // Przesuwa cząstki o dt sekund; zwraca obszar do przerysowania.
    QRegion step(double dt);
    void paint(QPainter &painter, const QRect &clip) const;

private:
    struct Particle
    {
        double x = 0, y = 0, s = 1, vx = 0, vy = 0, drag = 1, amp = 0,
               freq = 0, vr = 0, rot = 0, ph = 0, fl = 0, tw = 0, a = 1;
        int v = 0;
        bool flip = false;
        bool wander = false;
        QColor c;
        // stan z ostatniego kroku, do rysowania
        double drawX = 0, twinkle = 1, flipScale = 1;
        QRectF bounds;
    };

    QString kind = QStringLiteral("off");
    QString colorId;
    QColor accent;
    QColor fixedColor;
    QSize area;
    double countScale = 1, sizeScale = 1, speedScale = 1, windScale = 1;
    double time = 0;
    QVector<Particle> parts;
    QRegion lastDirty;

    int targetCount() const;
    double wind() const;
    Particle make(bool initial) const;
    void updateDrawState(Particle &p) const;
    void drawParticle(QPainter &painter, const Particle &p) const;
};
