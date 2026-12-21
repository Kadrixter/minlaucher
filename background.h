#pragma once

#include <QColor>
#include <QSize>
#include <QString>

class QPainter;

struct BackgroundColors
{
    QColor background;
    QColor accent;
    QColor foreground;
    QColor edgeLight;
    QColor edgeDark;
};

// Rysuje statyczne tło launchera do bufora. style: "aurora" (zorza
// z poświatą i pikselowymi wzgórzami), "blocks" (dawne kafelki i grzbiet
// z klocków) albo "plain" (jednolity kolor z winietą).
void paintBackground(QPainter &painter, const QSize &size,
                     const QString &style, const BackgroundColors &colors);
