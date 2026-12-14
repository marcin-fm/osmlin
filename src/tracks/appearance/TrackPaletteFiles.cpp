#include "TrackPaletteFiles.h"
#include "TrackPathName.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <cmath>

namespace {

QString prefixFor(const QString &coloring)
{
    if (coloring == u"speed")
        return QStringLiteral("route_speed_");
    if (coloring == u"elevation")
        return QStringLiteral("route_elevation_");
    if (coloring == u"slope")
        return QStringLiteral("route_slope_");
    return {};
}

enum class Range { Relative, FixedSlope, RelativeSlope };
const auto relativeSlopePrefix = QStringLiteral("route_relative_slope_");

bool fixedPaletteTakesPrecedence(const QFileInfo &fixed)
{
    return fixed.exists() || fixed.isSymLink();
}

TrackPaletteFiles::Palette readPalette(const QString &path, Range range)
{
    QFile file(path);
    TrackPaletteFiles::Palette palette;
    if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > 65536)
        return {};
    const double minimum = range == Range::Relative ? 0.0
        : range == Range::FixedSlope ? -5.0 : -1.0;
    const double maximum = range == Range::FixedSlope ? 5.0 : 1.0;
    for (const auto &line : QString::fromUtf8(file.readAll()).split(u'\n')) {
        const auto text = line.trimmed();
        if (text.isEmpty() || text.startsWith(u'#'))
            continue;
        const auto fields = text.split(u',');
        if (fields.size() < 4 || fields.size() > 5)
            return {};
        bool ok = false;
        const auto stop = fields[0].trimmed();
        const bool missing = range != Range::Relative && stop == u"NaN";
        const double value = stop.toDouble(&ok);
        if (!missing && (!ok || !std::isfinite(value) || value < minimum || value > maximum))
            return {};
        int components[4] = {0, 0, 0, 255};
        for (int i = 1; i < fields.size(); ++i) {
            components[i - 1] = fields[i].trimmed().toInt(&ok);
            if (!ok || components[i - 1] < 0 || components[i - 1] > 255)
                return {};
        }
        const QColor color(components[0], components[1], components[2], components[3]);
        if (missing)
            palette.missingColor = color.rgba();
        else
            palette.stops.append({value, color});
    }
    auto &stops = palette.stops;
    std::sort(stops.begin(), stops.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (qsizetype i = 1; i < stops.size(); ++i)
        if (stops[i - 1].first == stops[i].first)
            return {};
    return stops.size() >= 2 ? palette : TrackPaletteFiles::Palette{};
}

}

QStringList TrackPaletteFiles::names(const QString &directory, const QString &coloring)
{
    QStringList result;
    const auto prefix = prefixFor(coloring);
    if (prefix.isEmpty())
        return result;
    const QDir folder(directory);
    for (const auto &name : folder.entryList({prefix + QStringLiteral("*.txt")}, QDir::Files | QDir::NoSymLinks)) {
        const auto key = name.mid(prefix.size(), name.size() - prefix.size() - 4);
        if (TrackPathName::validPathName(key)
            && (coloring == u"slope" || !key.startsWith(QStringLiteral("fixed_"))))
            result.append(key);
    }
    if (coloring == u"slope") {
        for (const auto &name : folder.entryList({relativeSlopePrefix + QStringLiteral("*.txt")},
                                                QDir::Files | QDir::NoSymLinks)) {
            const auto key = name.mid(relativeSlopePrefix.size(), name.size() - relativeSlopePrefix.size() - 4);
            const QFileInfo fixed(folder.filePath(prefix + key + QStringLiteral(".txt")));
            if (TrackPathName::validPathName(key) && !fixedPaletteTakesPrecedence(fixed))
                result.append(key);
        }
    }
    return result;
}

TrackPaletteFiles::Palette TrackPaletteFiles::load(const QString &directory, const QString &coloring,
                                                   const QString &name)
{
    const auto prefix = prefixFor(coloring);
    if (prefix.isEmpty() || !TrackPathName::validPathName(name))
        return {};
    const QDir folder(directory);
    const auto suffix = name + QStringLiteral(".txt");
    const auto path = folder.filePath(prefix + suffix);
    // Preserve fixed palettes and their saved names if both files have the same name.
    const QFileInfo fixed(path);
    const bool relativeSlope = coloring == u"slope" && !fixedPaletteTakesPrecedence(fixed);
    auto palette = relativeSlope
        ? readPalette(folder.filePath(relativeSlopePrefix + suffix), Range::RelativeSlope)
        : readPalette(path, coloring == u"slope" ? Range::FixedSlope : Range::Relative);
    palette.relativeSlope = relativeSlope && !palette.stops.isEmpty();
    return palette;
}
