#include "particles.h"

#include <QDate>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QTransform>
#include <QtMath>

#include <cmath>

namespace
{
constexpr double Tau = 6.283185307179586;

double rnd()
{
    return QRandomGenerator::global()->generateDouble();
}

QColor pick(std::initializer_list<const char *> colors)
{
    const int index = int(rnd() * colors.size()) % int(colors.size());
    return QColor(QLatin1String(*(colors.begin() + index)));
}

QColor withAlpha(QColor color, double alpha)
{
    color.setAlphaF(qBound(0.0, alpha, 1.0));
    return color;
}

QPainterPath ellipsePath(double x, double y, double rx, double ry,
                         double rotation = 0)
{
    QPainterPath path;
    path.addEllipse(QPointF(0, 0), rx, ry);
    QTransform transform;
    transform.translate(x, y);
    transform.rotateRadians(rotation);
    return transform.map(path);
}

QPainterPath rectPath(double x, double y, double w, double h)
{
    QPainterPath path;
    path.addRect(QRectF(x, y, w, h));
    return path;
}

// ---------- kształty w jednostkach (promień ~1), liczone raz ----------

// Klon: 5 klap z ząbkami, wcięcie na ogonek u dołu.
QPainterPath maplePath()
{
    QPainterPath path;
    constexpr int n = 160;
    for (int i = 0; i <= n; ++i) {
        const double a = double(i) / n * Tau;
        const double lobe = std::pow(std::abs(std::cos(a * 2.5)), 0.55);
        const double r = (0.42 + 0.58 * lobe) * (1 + 0.06 * std::sin(a * 32));
        const QPointF point(std::sin(a) * r, -std::cos(a) * r);
        i ? path.lineTo(point) : path.moveTo(point);
    }
    path.closeSubpath();
    return path;
}

QPainterPath mapleVeins()
{
    QPainterPath path;
    for (const double deg : {0.0, 72.0, -72.0, 144.0, -144.0}) {
        const double a = qDegreesToRadians(deg);
        path.moveTo(0, 0.12);
        path.lineTo(std::sin(a) * 0.82, -std::cos(a) * 0.82);
    }
    path.moveTo(0, 0.12);
    path.lineTo(0, 0.95); // ogonek
    return path;
}

// Liść owalny (brzoza/buk): spiczasty czubek, drobne ząbki.
double ovalWidth(double y)
{
    return 0.5 * (1 - 0.32 * qMax(0.0, -y)) * (1 - 0.15 * qMax(0.0, y));
}

QPainterPath ovalPath()
{
    QPainterPath path;
    constexpr int n = 120;
    for (int i = 0; i <= n; ++i) {
        const double t = double(i) / n * Tau;
        const double y = -std::cos(t);
        const double serr = 1 + 0.045 * std::sin(t * 26);
        const QPointF point(std::sin(t) * ovalWidth(y) * serr,
                            i ? y * (1 + 0.02 * std::sin(t * 26)) : y);
        i ? path.lineTo(point) : path.moveTo(point);
    }
    path.closeSubpath();
    return path;
}

QPainterPath ovalVeins()
{
    QPainterPath path;
    path.moveTo(0, -0.92);
    path.lineTo(0, 1.25); // nerw główny + ogonek
    for (const double y : {-0.55, -0.25, 0.05, 0.35, 0.62}) {
        const double w = ovalWidth(y) * 0.85;
        path.moveTo(0, y);
        path.quadTo(w * 0.5, y - 0.08, w, y - 0.24);
        path.moveTo(0, y);
        path.quadTo(-w * 0.5, y - 0.08, -w, y - 0.24);
    }
    return path;
}

// Płatek wiśni z wcięciem na czubku.
QPainterPath petalPath()
{
    QPainterPath path;
    path.moveTo(0, 1);
    path.cubicTo(-0.95, 0.55, -0.9, -0.7, -0.28, -1);
    path.lineTo(0, -0.74);
    path.lineTo(0.28, -1);
    path.cubicTo(0.9, -0.7, 0.95, 0.55, 0, 1);
    path.closeSubpath();
    return path;
}

// Śnieżynka: 6 ramion z odgałęzieniami i heksagon w środku; kilka wariantów.
QPainterPath flakePath(int variant)
{
    static const double branches[3][3] = {
        {0.38, 0.3, 0.55}, {0.32, 0.22, 0.7}, {0.45, 0.34, 0.5}};
    const double *br = branches[variant];
    QPainterPath path;
    for (int i = 0; i < 6; ++i) {
        const double a = i * M_PI / 3, c = std::cos(a), s = std::sin(a);
        path.moveTo(c * 0.18, s * 0.18);
        path.lineTo(c, s);
        const double pairs[2][2] = {{br[0], br[1]}, {br[2], br[1] * 0.7}};
        for (const auto &pair : pairs) {
            const double bx = c * pair[0], by = s * pair[0];
            for (const double k : {0.6, -0.6}) {
                path.moveTo(bx, by);
                path.lineTo(bx + std::cos(a + k) * pair[1],
                            by + std::sin(a + k) * pair[1]);
            }
        }
    }
    for (int i = 0; i <= 6; ++i) {
        const double a = i * M_PI / 3 + M_PI / 6;
        const QPointF point(std::cos(a) * 0.18, std::sin(a) * 0.18);
        i ? path.lineTo(point) : path.moveTo(point);
    }
    return path;
}

QPainterPath heartPath()
{
    QPainterPath path;
    path.moveTo(0, 0.95);
    path.cubicTo(-1.35, 0.05, -0.95, -1.05, 0, -0.42);
    path.cubicTo(0.95, -1.05, 1.35, 0.05, 0, 0.95);
    path.closeSubpath();
    return path;
}

QPainterPath starPath(double k)
{
    QPainterPath path;
    path.moveTo(0, -1);
    path.quadTo(k, -k, 1, 0);
    path.quadTo(k, k, 0, 1);
    path.quadTo(-k, k, -1, 0);
    path.quadTo(-k, -k, 0, -1);
    path.closeSubpath();
    return path;
}

struct Shapes
{
    QPainterPath maple, mapleV, mapleShade, mapleLight;
    QPainterPath oval, ovalV, ovalShade, ovalLight;
    QPainterPath petal, petalBase, petalShine;
    QPainterPath flakes[3];
    QPainterPath heart, heartShade, heartShine;
    QPainterPath spark, spark2;
};

const Shapes &shapes()
{
    static const Shapes sh = []() {
        Shapes s;
        s.maple = maplePath();
        s.maple.setFillRule(Qt::WindingFill);
        s.mapleV = mapleVeins();
        s.oval = ovalPath();
        s.oval.setFillRule(Qt::WindingFill);
        s.ovalV = ovalVeins();
        // cień na połowie liścia: wygląda jak lekko złożony
        s.mapleShade = s.maple.intersected(rectPath(0, -1.5, 1.5, 3));
        s.mapleLight = s.maple.intersected(rectPath(-1.5, -1.5, 1.5, 3));
        s.ovalShade = s.oval.intersected(rectPath(0, -1.5, 1.5, 3));
        s.ovalLight = s.oval.intersected(rectPath(-1.5, -1.5, 1.5, 3));
        s.petal = petalPath();
        s.petal.setFillRule(Qt::WindingFill);
        s.petalBase = s.petal.intersected(ellipsePath(0, 0.85, 0.45, 0.35));
        s.petalShine =
            s.petal.intersected(ellipsePath(-0.3, -0.2, 0.25, 0.5, -0.3));
        for (int i = 0; i < 3; ++i)
            s.flakes[i] = flakePath(i);
        s.heart = heartPath();
        s.heart.setFillRule(Qt::WindingFill);
        s.heartShade = s.heart.intersected(ellipsePath(0.35, 0.45, 0.9, 0.7));
        s.heartShine = ellipsePath(-0.45, -0.35, 0.18, 0.1, -0.7);
        s.spark = starPath(0.14);
        s.spark.setFillRule(Qt::WindingFill);
        s.spark2 = starPath(0.2);
        s.spark2.setFillRule(Qt::WindingFill);
        return s;
    }();
    return sh;
}

// Ile cząstek przy suwaku 1.0 i jak daleko od środka sięga rysunek
// (w jednostkach rozmiaru cząstki), żeby odświeżać tylko ten kawałek okna.
struct KindInfo
{
    const char *id;
    int count;
    double reach;
};

const KindInfo Kinds[] = {
    {"leaves", 10, 1.35},  {"petals", 14, 1.1},   {"snow", 36, 1.95},
    {"flakes", 16, 1.1},   {"rain", 60, 0},       {"stars", 28, 4.2},
    {"sparkles", 14, 1.1}, {"bubbles", 14, 1.15}, {"hearts", 12, 1.45},
    {"fireflies", 16, 5.1}, {"confetti", 22, 1.6}};

const KindInfo *kindInfo(const QString &id)
{
    for (const KindInfo &info : Kinds) {
        if (id == QLatin1String(info.id))
            return &info;
    }
    return nullptr;
}

QString seasonKind()
{
    const int m = QDate::currentDate().month() - 1;
    if (m >= 8 && m <= 10)
        return QStringLiteral("leaves");
    if (m == 11 || m <= 1)
        return QStringLiteral("flakes");
    if (m >= 2 && m <= 4)
        return QStringLiteral("petals");
    return QStringLiteral("fireflies");
}
}

// ---------- ustawienia ----------

void LookSettings::read(const QJsonObject &o)
{
    const LookSettings d;
    background = o.value("background").toString(d.background);
    panelOpacity = qBound(40, o.value("panelOpacity").toInt(d.panelOpacity), 100);
    particles = o.value("particles").toString(d.particles);
    count = qBound(0.2, o.value("count").toDouble(d.count), 3.0);
    size = qBound(0.5, o.value("size").toDouble(d.size), 2.5);
    speed = qBound(0.2, o.value("speed").toDouble(d.speed), 3.0);
    wind = qBound(0.0, o.value("wind").toDouble(d.wind), 3.0);
    color = o.value("color").toString(d.color);
}

QJsonObject LookSettings::toJson() const
{
    return {{"background", background}, {"panelOpacity", panelOpacity},
            {"particles", particles},   {"count", count},
            {"size", size},             {"speed", speed},
            {"wind", wind},             {"color", color}};
}

void LookSettings::resetSliders()
{
    const LookSettings d;
    count = d.count;
    size = d.size;
    speed = d.speed;
    wind = d.wind;
}

const QVector<NamedOption> &particleKinds()
{
    static const QVector<NamedOption> kinds = {
        {"auto", "Auto"},         {"leaves", "Liście"},
        {"petals", "Płatki"},     {"snow", "Śnieg"},
        {"flakes", "Śnieżynki"},  {"rain", "Deszcz"},
        {"stars", "Gwiazdki"},    {"sparkles", "Iskierki"},
        {"bubbles", "Bąbelki"},   {"hearts", "Serduszka"},
        {"fireflies", "Świetliki"}, {"confetti", "Konfetti"},
        {"off", "Brak"}};
    return kinds;
}

const QVector<NamedOption> &particleColors()
{
    static const QVector<NamedOption> colors = {
        {"iris", "#8F87F1"},  {"sky", "#6AA9D8"},   {"teal", "#4FB3A9"},
        {"sage", "#8DB580"},  {"lime", "#BACB5E"},  {"amber", "#E3A94F"},
        {"coral", "#E5825F"}, {"rose", "#DE7C9B"},  {"lilac", "#B48CDB"},
        {"sand", "#CDB894"},  {"slate", "#A0AAB8"}};
    return colors;
}

const QVector<NamedOption> &backgroundStyles()
{
    static const QVector<NamedOption> styles = {
        {"aurora", "Zorza"}, {"blocks", "Klocki"}, {"plain", "Jednolite"}};
    return styles;
}

// ---------- pole cząstek ----------

void ParticleField::apply(const LookSettings &settings, const QColor &accentColor,
                          const QSize &size, bool enabled)
{
    QString newKind = enabled ? settings.particles : QStringLiteral("off");
    if (newKind == QLatin1String("auto"))
        newKind = seasonKind();
    if (newKind != QLatin1String("off") && !kindInfo(newKind))
        newKind = seasonKind();

    countScale = settings.count;
    sizeScale = settings.size;
    speedScale = settings.speed;
    windScale = settings.wind;

    const bool restart = newKind != kind || settings.color != colorId ||
                         accentColor != accent || size != area;
    kind = newKind;
    colorId = settings.color;
    accent = accentColor;
    area = size;
    fixedColor = QColor();
    for (const NamedOption &option : particleColors()) {
        if (option.first == colorId)
            fixedColor = QColor(option.second);
    }

    if (kind == QLatin1String("off")) {
        parts.clear();
        return;
    }
    const int n = targetCount();
    if (restart) {
        parts.clear();
        for (int i = 0; i < n; ++i)
            parts.append(make(true));
        for (Particle &p : parts)
            updateDrawState(p);
        return;
    }
    // Suwaki na żywo: dobiera albo odejmuje cząstki.
    while (parts.size() < n) {
        parts.append(make(true));
        updateDrawState(parts.last());
    }
    if (parts.size() > n)
        parts.resize(n);
}

int ParticleField::targetCount() const
{
    const KindInfo *info = kindInfo(kind);
    return info ? qMax(1, qRound(info->count * countScale)) : 0;
}

// Kilka nałożonych fal: spokojne chwile i mocniejsze podmuchy; wieje w prawo.
double ParticleField::wind() const
{
    if (windScale <= 0)
        return 0;
    const double g = 0.5 + 0.5 * (std::sin(time * 0.11) * 0.55 +
                                  std::sin(time * 0.29 + 1.3) * 0.3 +
                                  std::sin(time * 0.83 + 2.1) * 0.15);
    return windScale * 32 * (0.25 + 1.5 * g * g);
}

// vy > 0 spada, vy < 0 leci w górę; drag = jak mocno łapie wiatr;
// v = wariant kształtu.
ParticleField::Particle ParticleField::make(bool initial) const
{
    Particle p;
    const QColor cold("#FFFFFF");
    if (kind == "leaves") {
        p.s = 6 + rnd() * 6; p.v = rnd() < 0.55 ? 0 : 1; p.vy = 14 + rnd() * 16;
        p.drag = 1; p.amp = 14 + rnd() * 22; p.freq = 1.1;
        p.vr = (rnd() - 0.5) * 1.4; p.flip = true; p.a = 0.35 + rnd() * 0.25;
        p.c = pick({"#C8743E", "#B5523B", "#D4A24C", "#9C6B3A", "#C98F4A",
                    "#A84A2E", "#D9B04F", "#8E7A3A"});
    } else if (kind == "petals") {
        p.s = 4 + rnd() * 3; p.vy = 12 + rnd() * 14; p.drag = 1.1;
        p.amp = 16 + rnd() * 20; p.freq = 1.3; p.vr = (rnd() - 0.5) * 2;
        p.flip = true; p.a = 0.4 + rnd() * 0.3;
        p.c = pick({"#F2C1CE", "#EDB2C4", "#F5D3DC", "#E9A3B8"});
    } else if (kind == "snow") {
        p.s = 0.7 + rnd() * 1.7; p.vy = 10 + rnd() * 20; p.drag = 0.8;
        p.amp = 5 + rnd() * 10; p.freq = 0.8; p.a = 0.25 + rnd() * 0.35;
        p.c = cold;
    } else if (kind == "flakes") {
        p.s = 4 + rnd() * 5; p.v = int(rnd() * 3) % 3; p.vy = 12 + rnd() * 16;
        p.drag = 0.7; p.amp = 8 + rnd() * 12; p.freq = 0.7;
        p.vr = (rnd() - 0.5) * 0.8; p.a = 0.3 + rnd() * 0.3; p.c = cold;
    } else if (kind == "rain") {
        p.s = 10 + rnd() * 12; p.vy = 420 + rnd() * 260; p.drag = 1.2;
        p.a = 0.15 + rnd() * 0.2; p.c = cold;
    } else if (kind == "stars") {
        p.s = 0.6 + rnd() * 1.1; p.vy = -(2 + rnd() * 5); p.drag = 0.15;
        p.amp = 4 + rnd() * 6; p.freq = 0.8; p.tw = 0.6 + rnd() * 1.2;
        p.a = 0.45 + rnd() * 0.4; p.c = accent;
    } else if (kind == "sparkles") {
        p.s = 3 + rnd() * 4; p.vy = -(3 + rnd() * 6); p.drag = 0.2;
        p.amp = 6 + rnd() * 8; p.freq = 0.6; p.vr = (rnd() - 0.5) * 0.6;
        p.tw = 0.8 + rnd() * 1.4; p.a = 0.4 + rnd() * 0.35; p.c = accent;
    } else if (kind == "bubbles") {
        p.s = 4 + rnd() * 8; p.vy = -(14 + rnd() * 20); p.drag = 0.5;
        p.amp = 6 + rnd() * 10; p.freq = 1.4; p.a = 0.7 + rnd() * 0.3;
        p.c = QColor("#BFD4F2");
    } else if (kind == "hearts") {
        p.s = 5 + rnd() * 4; p.vy = -(10 + rnd() * 14); p.drag = 0.6;
        p.amp = 10 + rnd() * 14; p.freq = 1; p.vr = (rnd() - 0.5) * 0.5;
        p.a = 0.35 + rnd() * 0.25;
        p.c = pick({"#E07A8F", "#D9738F", "#EE9AAE", "#C9627A"});
    } else if (kind == "fireflies") {
        p.s = 1.2 + rnd() * 1.2; p.vy = 0; p.drag = 0.3;
        p.amp = 10 + rnd() * 16; p.freq = 0.5 + rnd() * 0.5; p.wander = true;
        p.tw = 0.5 + rnd(); p.a = 0.5 + rnd() * 0.4;
        p.c = pick({"#E8D67A", "#D9E07C", "#F0C96B"});
    } else { // confetti
        p.s = 3 + rnd() * 2.5; p.v = int(rnd() * 3) % 3; p.vy = 20 + rnd() * 22;
        p.drag = 1.1; p.amp = 10 + rnd() * 14; p.freq = 1.2;
        p.vr = (rnd() - 0.5) * 5; p.flip = true; p.a = 0.5 + rnd() * 0.3;
        p.c = pick({"#8F87F1", "#6AA9D8", "#4FB3A9", "#E3A94F", "#E5825F",
                    "#DE7C9B", "#BACB5E"});
    }
    p.rot = rnd() * Tau;
    p.ph = rnd() * Tau;
    p.fl = rnd() * Tau;
    p.vx = wind() * p.drag;
    if (fixedColor.isValid())
        p.c = fixedColor;
    const double w = area.width(), h = area.height();
    p.x = rnd() * (w + 80) - 40;
    if (initial || p.wander)
        p.y = rnd() * h;
    else
        p.y = p.vy > 0 ? -20 - rnd() * 30 : h + 20 + rnd() * 30;
    return p;
}

void ParticleField::updateDrawState(Particle &p) const
{
    p.drawX = p.x + std::sin(p.ph) * p.amp;
    p.twinkle = p.tw ? 0.4 + 0.6 * std::abs(std::sin(p.ph * p.tw * 1.7)) : 1.0;
    p.flipScale = p.flip ? 0.3 + 0.7 * std::abs(std::cos(p.fl)) : 1.0;
    if (kind == QLatin1String("rain")) {
        const double len = p.s * sizeScale / qMax(1.0, std::hypot(p.vx, p.vy));
        const QPointF a(p.drawX, p.y);
        const QPointF b(p.drawX - p.vx * len, p.y - p.vy * len);
        p.bounds = QRectF(a, b).normalized().adjusted(-3, -3, 3, 3);
        return;
    }
    const KindInfo *info = kindInfo(kind);
    const double r = p.s * sizeScale * (info ? info->reach : 1.5) + 3;
    p.bounds = QRectF(p.drawX - r, p.y - r, r * 2, r * 2);
}

QRegion ParticleField::step(double dt)
{
    QRegion dirty = lastDirty;
    lastDirty = QRegion();
    if (parts.isEmpty())
        return dirty;

    const double d = dt * speedScale;
    time += d;
    const double w = wind();
    const double width = area.width(), height = area.height();
    for (Particle &p : parts) {
        dirty += p.bounds.toAlignedRect();
        if (p.wander) {
            p.vy += (rnd() - 0.5) * 40 * d;
            p.vy = qBound(-14.0, p.vy, 14.0);
        }
        p.vx += (w * p.drag - p.vx) * qMin(1.0, d * 1.5);
        p.ph += d * p.freq;
        p.x += p.vx * d;
        p.y += p.vy * d;
        p.rot += (p.vr + p.vx * 0.006 * p.drag) * d;
        if (p.flip)
            p.fl += d * 2.2;
        if (p.x < -60)
            p.x += width + 120;
        else if (p.x > width + 60)
            p.x -= width + 120;

        const bool off = p.wander ? (p.y < -30 || p.y > height + 30)
                         : p.vy > 0 ? p.y > height + 30
                                    : p.y < -30;
        if (off) {
            if (p.wander)
                p.y = p.y < 0 ? height + 20 : -20;
            else
                p = make(false);
        }
        updateDrawState(p);
        const QRect now = p.bounds.toAlignedRect();
        dirty += now;
        lastDirty += now;
    }
    return dirty;
}

void ParticleField::paint(QPainter &painter, const QRect &clip) const
{
    if (parts.isEmpty())
        return;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    for (const Particle &p : parts) {
        if (!p.bounds.intersects(clip))
            continue;
        drawParticle(painter, p);
    }
    painter.restore();
}

void ParticleField::drawParticle(QPainter &painter, const Particle &p) const
{
    const Shapes &sh = shapes();
    const double alpha = p.a * p.twinkle;
    const double sz = sizeScale;
    painter.save();
    painter.setOpacity(alpha);
    painter.setPen(Qt::NoPen);

    if (kind == QLatin1String("rain")) {
        const double len = p.s * sz / qMax(1.0, std::hypot(p.vx, p.vy));
        const QPointF a(p.drawX, p.y);
        const QPointF b(p.drawX - p.vx * len, p.y - p.vy * len);
        QLinearGradient gradient(a, b);
        gradient.setColorAt(0, withAlpha(p.c, 1));
        gradient.setColorAt(1, withAlpha(p.c, 0));
        painter.setPen(QPen(QBrush(gradient), qMax(0.8, 1.1 * sz),
                            Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(a, b);
        painter.restore();
        return;
    }

    painter.translate(p.drawX, p.y);
    if (p.vr)
        painter.rotate(qRadiansToDegrees(p.rot));
    painter.scale(sz, sz * p.flipScale);

    const auto circle = [&painter](double x, double y, double r,
                                   const QBrush &brush) {
        painter.setBrush(brush);
        painter.drawEllipse(QPointF(x, y), r, r);
    };
    const double s = p.s;

    if (kind == "leaves") {
        painter.scale(s, s);
        painter.fillPath(p.v ? sh.oval : sh.maple, p.c);
        painter.fillPath(p.v ? sh.ovalShade : sh.mapleShade,
                         QColor(0, 0, 0, 41));
        painter.fillPath(p.v ? sh.ovalLight : sh.mapleLight,
                         QColor(255, 255, 255, 18));
        painter.strokePath(p.v ? sh.ovalV : sh.mapleV,
                           QPen(QColor(40, 20, 5, 89), 0.05, Qt::SolidLine,
                                Qt::RoundCap));
    } else if (kind == "petals") {
        painter.scale(s, s);
        painter.fillPath(sh.petal, p.c);
        painter.fillPath(sh.petalBase, QColor(200, 70, 110, 89));
        painter.fillPath(sh.petalShine, QColor(255, 255, 255, 46));
        painter.setPen(QPen(QColor(255, 255, 255, 64), 0.05));
        painter.drawLine(QPointF(0, 0.9), QPointF(0, -0.55));
    } else if (kind == "snow") {
        if (s > 1.4) {
            painter.setOpacity(alpha * 0.25);
            circle(0, 0, s * 1.9, p.c);
            painter.setOpacity(alpha);
        }
        circle(0, 0, s, p.c);
    } else if (kind == "flakes") {
        painter.scale(s, s);
        painter.strokePath(sh.flakes[p.v],
                           QPen(p.c, qMax(0.09, 0.9 / s), Qt::SolidLine,
                                Qt::RoundCap, Qt::RoundJoin));
    } else if (kind == "stars") {
        circle(0, 0, s, p.c);
        const double a = p.twinkle;
        if (a > 0.55) { // błysk: cienki krzyżyk przy jasnej fazie
            const double g = (a - 0.55) / 0.45;
            painter.setOpacity(alpha * g * 0.8);
            painter.setPen(QPen(p.c, 0.6));
            painter.drawLine(QPointF(-s * 4, 0), QPointF(s * 4, 0));
            painter.drawLine(QPointF(0, -s * 4), QPointF(0, s * 4));
        }
    } else if (kind == "sparkles") {
        painter.scale(s, s);
        painter.save();
        painter.rotate(45);
        painter.scale(0.55, 0.55);
        painter.setOpacity(alpha * 0.5);
        painter.fillPath(sh.spark2, p.c);
        painter.restore();
        painter.fillPath(sh.spark, p.c);
        circle(0, 0, 0.12, QColor(Qt::white));
    } else if (kind == "bubbles") {
        QRadialGradient gradient(QPointF(0, 0), s, QPointF(-s * 0.35, -s * 0.35),
                                 s * 0.05);
        gradient.setColorAt(0, QColor(255, 255, 255, 56));
        gradient.setColorAt(0.7, withAlpha(p.c, 0.04));
        gradient.setColorAt(1, withAlpha(p.c, 0.22));
        painter.setPen(QPen(withAlpha(p.c, 0.55), 0.8));
        circle(0, 0, s, gradient);
        // odblask: łuk od 3.5 do 4.4 rad (kąty canvas idą zgodnie z zegarem)
        const double r = s * 0.68;
        QPainterPath arc;
        const QRectF box(-r, -r, r * 2, r * 2);
        arc.arcMoveTo(box, -qRadiansToDegrees(3.5));
        arc.arcTo(box, -qRadiansToDegrees(3.5), -qRadiansToDegrees(0.9));
        painter.strokePath(arc, QPen(QColor(255, 255, 255, 179),
                                     qMax(0.8, s * 0.12), Qt::SolidLine,
                                     Qt::RoundCap));
        painter.setPen(Qt::NoPen);
        circle(s * 0.38, s * 0.4, qMax(0.6, s * 0.08),
               QColor(255, 255, 255, 191));
    } else if (kind == "hearts") {
        painter.scale(s, s);
        painter.fillPath(sh.heart, p.c);
        painter.fillPath(sh.heartShade, QColor(0, 0, 0, 36));
        painter.fillPath(sh.heartShine, QColor(255, 255, 255, 115));
    } else if (kind == "fireflies") {
        const double a = p.twinkle;
        QRadialGradient glow(QPointF(0, 0), s * 5);
        glow.setColorAt(0, withAlpha(p.c, 0.55 * a));
        glow.setColorAt(1, withAlpha(p.c, 0));
        painter.setOpacity(1);
        circle(0, 0, s * 5, glow);
        painter.setOpacity(qMin(1.0, a * 1.4));
        circle(0, 0, s * 0.7, QColor("#FFF6C8"));
    } else { // confetti
        if (p.v == 0) {
            painter.fillRect(QRectF(-s, -s * 0.55, s * 2, s * 1.1), p.c);
        } else if (p.v == 1) {
            circle(0, 0, s * 0.75, p.c);
        } else { // skręcona wstążka
            QPainterPath ribbon;
            for (int i = 0; i <= 12; ++i) {
                const QPointF point((i / 12.0 - 0.5) * s * 3,
                                    std::sin(i / 12.0 * Tau * 1.2 + p.ph * 3) *
                                        s * 0.5);
                i ? ribbon.lineTo(point) : ribbon.moveTo(point);
            }
            painter.strokePath(ribbon, QPen(p.c, s * 0.45, Qt::SolidLine,
                                            Qt::RoundCap, Qt::RoundJoin));
        }
    }
    painter.restore();
}
