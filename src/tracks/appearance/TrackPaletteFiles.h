#pragma once

#include <QColor>
#include <QList>
#include <QPair>
#include <QStringList>

namespace TrackPaletteFiles {

using Stops = QList<QPair<double, QColor>>;

struct Palette
{
    Stops stops;
    QRgb missingColor = 0xffc8c8c8;
    bool relativeSlope = false;
};

QStringList names(const QString &directory, const QString &coloring);
Palette load(const QString &directory, const QString &coloring, const QString &name);

}
