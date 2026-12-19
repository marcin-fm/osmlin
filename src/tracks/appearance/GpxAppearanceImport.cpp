#include "GpxAppearanceImport.h"

#include "TrackAppearancePolicy.h"

#include <QColor>

namespace GpxAppearanceImport {
Result fromExtensions(const QMultiHash<QString, QVariant> &extensions)
{
    Result result;
    const auto importedPalette = extensions.value(QStringLiteral("color_palette")).toString();
    if (!importedPalette.isEmpty())
        result.appearance.insert(QStringLiteral("gradientPalette"), importedPalette);

    const auto importedColoring = extensions.value(QStringLiteral("coloring_type")).toString();
    const auto prefix = QStringLiteral("route_info_");
    const auto coloring = importedColoring.startsWith(prefix)
        ? QStringLiteral("routeInfo_") + importedColoring.mid(prefix.size()) : importedColoring;
    if (coloring == QStringLiteral("speed") || coloring == QStringLiteral("slope")
        || TrackAppearancePolicy::routeInfoColoring(coloring))
        result.appearance.insert(QStringLiteral("coloring"), coloring);
    else if (coloring == QStringLiteral("altitude"))
        result.appearance.insert(QStringLiteral("coloring"), QStringLiteral("elevation"));
    else if (coloring.startsWith(QStringLiteral("routeInfo_")))
        result.appearance.insert(QStringLiteral("unsupportedColoring"), importedColoring);

    const auto importedColor = extensions.value(QStringLiteral("color")).toString();
    if (QColor::isValidColorName(importedColor))
        result.appearance.insert(QStringLiteral("color"), importedColor);

    const auto importedWidth = extensions.value(QStringLiteral("width")).toString();
    if (!importedWidth.isEmpty() && TrackAppearancePolicy::validWidth(importedWidth))
        result.appearance.insert(QStringLiteral("width"), importedWidth);

    for (const auto &entry : {qMakePair("show_arrows", "showArrows"),
                              qMakePair("show_start_finish", "showStartFinish")}) {
        const auto key = QString::fromLatin1(entry.first);
        if (extensions.contains(key))
            result.appearance.insert(QString::fromLatin1(entry.second),
                                     extensions.value(key).toString().compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0);
    }

    for (const auto &entry : {qMakePair("line_3d_visualization_by_type", "visualization"),
                              qMakePair("line_style", "lineStyle"),
                              qMakePair("line_3d_visualization_position_type", "linePosition"),
                              qMakePair("line_3d_visualization_wall_color_type", "wallColor"),
                              qMakePair("vertical_exaggeration_scale", "exaggeration"),
                              qMakePair("elevation_meters", "fixedHeight")}) {
        const auto key = QString::fromLatin1(entry.first);
        if (!extensions.contains(key))
            continue;
        auto value = extensions.value(key).toString();
        if (value == QStringLiteral("none") && key.endsWith(QStringLiteral("by_type")))
            value.clear();
        if (key.endsWith(QStringLiteral("by_type"))) {
            if (value == QStringLiteral("shared_string_speed"))
                value = QStringLiteral("speed");
            else if (value == QStringLiteral("map_widget_ant_heart_rate"))
                value = QStringLiteral("heart_rate");
            else if (value == QStringLiteral("map_widget_ant_bicycle_cadence"))
                value = QStringLiteral("cadence");
            else if (value == QStringLiteral("map_widget_ant_bicycle_power"))
                value = QStringLiteral("power");
            else if (value == QStringLiteral("shared_string_temperature"))
                value = QStringLiteral("temperature");
        }
        result.appearance.insert(QString::fromLatin1(entry.second), value);
    }

    result.split = TrackAppearancePolicy::validatedSplit(
        extensions.value(QStringLiteral("split_type")).toString().toLower(),
        extensions.value(QStringLiteral("split_interval")).toDouble());
    return result;
}
}
