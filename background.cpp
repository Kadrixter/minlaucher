#include "background.h"

#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>
#include <QtMath>

#include <cmath>

namespace
{
QColor alpha(QColor color, int value)
{
    color.setAlpha(value);
    return color;
}

QColor mix(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                            a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

// Stały pseudolosowy szum, żeby tło wyglądało tak samo przy każdym starcie.
double hash(int n)
{
    const double x = std::sin(n * 12.9898 + 78.233) * 43758.5453;
    return x - std::floor(x);
}

void glow(QPainter &painter, const QSize &size, QPointF center, double radius,
          const QColor &color)
{
    QRadialGradient gradient(center, radius);
    gradient.setColorAt(0.0, color);
    gradient.setColorAt(0.55, alpha(color, color.alpha() / 3));
    gradient.setColorAt(1.0, alpha(color, 0));
    painter.fillRect(QRect(QPoint(0, 0), size), gradient);
}

// Zorza: pionowy gradient, miękkie poświaty w kolorze motywu, drobne
// piksele-gwiazdki i dwie warstwy wzgórz z klocków na dole.
void paintAurora(QPainter &painter, const QSize &size, const BackgroundColors &c)
{
    const int w = size.width(), h = size.height();
    QLinearGradient sky(0, 0, 0, h);
    sky.setColorAt(0.0, mix(c.background, c.accent, 0.10).lighter(118));
    sky.setColorAt(0.55, c.background);
    sky.setColorAt(1.0, c.background.darker(135));
    painter.fillRect(QRect(0, 0, w, h), sky);

    QColor second = c.accent.toHsv();
    second.setHsv((second.hue() + 40) % 360, second.saturation(),
                  second.value());
    glow(painter, size, QPointF(w * 0.16, h * 0.08), w * 0.55,
         alpha(c.accent, 52));
    glow(painter, size, QPointF(w * 0.88, h * 0.30), w * 0.48,
         alpha(second, 34));
    glow(painter, size, QPointF(w * 0.52, h * 1.02), w * 0.62,
         alpha(c.accent, 30));

    // piksele-gwiazdki w górnej części
    for (int i = 0; i < 90; ++i) {
        const int x = int(hash(i * 3 + 1) * w);
        const int y = int(std::pow(hash(i * 3 + 2), 1.6) * h * 0.7);
        const int a = 14 + int(hash(i * 3 + 3) * 34);
        const int d = hash(i * 7) > 0.85 ? 3 : 2;
        painter.fillRect(x, y, d, d, alpha(c.foreground, a));
    }

    // wzgórza z klocków: dalsza warstwa jaśniejsza, bliższa ciemniejsza
    const auto hills = [&](int block, double base, double height,
                           double seed, const QColor &fill,
                           const QColor &edge) {
        for (int column = 0; column <= w / block; ++column) {
            const double t = column * block / double(w);
            const double wave = std::sin(t * 6.2 + seed) * 0.5 +
                                std::sin(t * 13.7 + seed * 2.1) * 0.3 +
                                std::sin(t * 29.0 + seed * 3.3) * 0.2;
            const int blocks = qMax(1, int(std::round(
                                           (base + wave * height) / block)));
            const int top = h - blocks * block;
            painter.fillRect(column * block, top, block, h - top, fill);
            painter.fillRect(column * block, top, block, 2, edge);
        }
    };
    hills(14, 58, 26, 1.7, alpha(mix(c.background, c.accent, 0.22), 70),
          alpha(c.accent, 46));
    hills(18, 30, 16, 4.2, alpha(c.edgeDark, 150), alpha(c.edgeLight, 70));
}

// Dawne tło: kafelki, formacje z klocków i grzbiet na dole.
void paintBlocks(QPainter &painter, const QSize &size, const BackgroundColors &c)
{
    const int w = size.width(), h = size.height();
    painter.fillRect(QRect(0, 0, w, h), c.background);

    const QColor tileColor = alpha(c.accent, 11);
    const QColor stone = alpha(c.foreground, 7);
    for (int y = 0; y < h; y += 16) {
        for (int x = 0; x < w; x += 16) {
            const int tile = (x / 16) * 17 + (y / 16) * 31;
            if (tile % 5 == 0) {
                painter.fillRect(x + 2, y + 2, 4, 4, tileColor);
                painter.fillRect(x + 8, y + 8, 2, 2, tileColor);
            } else if (tile % 11 == 0) {
                painter.fillRect(x + 3, y + 3, 9, 2, stone);
                painter.fillRect(x + 3, y + 5, 2, 7, stone);
                painter.fillRect(x + 10, y + 5, 2, 7, stone);
            }
        }
    }

    const auto formation = [&](int x, int y, int s) {
        const QColor light = alpha(c.edgeLight, 24);
        const QColor shade = alpha(c.edgeDark, 36);
        painter.fillRect(x + s, y, s, s, light);
        painter.fillRect(x, y + s, s, s, light);
        painter.fillRect(x + s, y + s, s, s, shade);
        painter.fillRect(x + s * 2, y + s, s, s, shade);
        painter.fillRect(x + s, y + s * 2, s, s, shade);
    };
    formation(w / 2 - 40, 8, 6);
    formation(w - 180, 14, 5);
    formation(2, h / 3, 6);
    formation(w - 20, h * 2 / 3, 5);

    const int blockSize = 16;
    const int ridgeBase = h - 1;
    const QColor ridge = alpha(c.accent, 13);
    const QColor ridgeShade = alpha(c.edgeDark, 38);
    const QColor ridgeEdge = alpha(c.edgeLight, 60);
    for (int column = 0; column <= w / blockSize; ++column) {
        const int pattern = (column * 7 + 3) % 9;
        const int blocksHigh = pattern == 0 ? 3 : (pattern < 3 ? 2 : 1);
        for (int block = 0; block < blocksHigh; ++block) {
            const QRect tile(column * blockSize,
                             ridgeBase - (block + 1) * blockSize,
                             blockSize, blockSize);
            painter.fillRect(tile, block == 0 ? ridge : ridgeShade);
            painter.fillRect(tile.x(), tile.y(), tile.width(), 2, ridgeEdge);
        }
    }
}
}

void paintBackground(QPainter &painter, const QSize &size,
                     const QString &style, const BackgroundColors &colors)
{
    painter.setRenderHint(QPainter::Antialiasing, false);
    if (style == QLatin1String("blocks"))
        paintBlocks(painter, size, colors);
    else if (style == QLatin1String("plain"))
        painter.fillRect(QRect(QPoint(0, 0), size), colors.background);
    else
        paintAurora(painter, size, colors);

    const QRect area(QPoint(0, 0), size);
    QRadialGradient vignette(area.center(),
                             qMax(size.width(), size.height()) * 0.78);
    vignette.setColorAt(0.0, QColor(0, 0, 0, 0));
    vignette.setColorAt(1.0, QColor(0, 0, 0, 70));
    painter.fillRect(area, vignette);
}
