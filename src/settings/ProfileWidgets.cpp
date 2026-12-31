#include "ApplicationProfiles.h"

#include <QHash>
#include <QSet>
#include <QSettings>
#include <algorithm>
#include <utility>

namespace {
struct Widget {
    const char *id;
    const char *label;
    const char *panel;
    bool enabledByDefault = true;
};

constexpr Widget widgetsCatalog[] = {
    {"nextTurn", QT_TRANSLATE_NOOP("ApplicationProfiles", "Next turn"), "maneuvers"},
    {"followingTurn", QT_TRANSLATE_NOOP("ApplicationProfiles", "Following turn"), "maneuvers"},
    {"streetName", QT_TRANSLATE_NOOP("ApplicationProfiles", "Street name"), "maneuvers", false},
    {"lanes", QT_TRANSLATE_NOOP("ApplicationProfiles", "Lanes"), "maneuvers"},
    {"distance", QT_TRANSLATE_NOOP("ApplicationProfiles", "Distance to destination"), "trip"},
    {"time", QT_TRANSLATE_NOOP("ApplicationProfiles", "Arrival time"), "trip"},
    {"intermediate_distance", QT_TRANSLATE_NOOP("ApplicationProfiles", "Distance to intermediate destination"), "trip", false},
    {"time_to_intermediate", QT_TRANSLATE_NOOP("ApplicationProfiles", "Time to intermediate destination"), "trip", false},
    {"speedLimit", QT_TRANSLATE_NOOP("ApplicationProfiles", "Speed limit"), "trip"},
    {"speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Current speed"), "trip"},
    {"average_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Average speed"), "device", false},
    {"max_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Maximum speed"), "device", false},
    {"altitude", QT_TRANSLATE_NOOP("ApplicationProfiles", "Altitude at current location"), "location", false},
    {"trueBearing", QT_TRANSLATE_NOOP("ApplicationProfiles", "True bearing"), "location", false},
    {"magnetic_bearing", QT_TRANSLATE_NOOP("ApplicationProfiles", "Magnetic bearing"), "location", false},
    {"relative_bearing", QT_TRANSLATE_NOOP("ApplicationProfiles", "Relative bearing"), "location", false},
    {"coordinates_map_center", QT_TRANSLATE_NOOP("ApplicationProfiles", "Map center coordinates"), "coordinates", false},
    {"coordinates_current_location", QT_TRANSLATE_NOOP("ApplicationProfiles", "Current location coordinates"), "coordinates", false},
    {"side_marker_1", QT_TRANSLATE_NOOP("ApplicationProfiles", "First map marker"), "markers", false},
    {"side_marker_2", QT_TRANSLATE_NOOP("ApplicationProfiles", "Second map marker"), "markers", false},
    {"day_night_mode_sun_position", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sun position"), "solar", false},
    {"day_night_mode_sunrise", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sunrise"), "solar", false},
    {"day_night_mode_sunset", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sunset"), "solar", false},
    {"plain_time", QT_TRANSLATE_NOOP("ApplicationProfiles", "Current time"), "device", false},
    {"battery", QT_TRANSLATE_NOOP("ApplicationProfiles", "Battery level"), "device", false},
    {"gps_info", QT_TRANSLATE_NOOP("ApplicationProfiles", "GPS information"), "device", false},
    {"monitoring", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording distance"), "recording", false},
    {"trip_recording_time", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording duration"), "recording", false},
    {"trip_recording_max_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording maximum speed"), "recording", false},
    {"trip_recording_avg_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording average speed"), "recording", false},
    {"trip_recording_moving_time", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording moving time"), "recording", false},
    {"trip_recording_uphill", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording ascent"), "recording", false},
    {"trip_recording_downhill", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording descent"), "recording", false},
    {"trip_recording_slope", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording average slope"), "recording", false},
    {"sensor_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sensor speed"), "sensors", false},
    {"sensor_cadence", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sensor cadence"), "sensors", false},
    {"sensor_distance", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sensor distance"), "sensors", false},
    {"radius_ruler", QT_TRANSLATE_NOOP("ApplicationProfiles", "Radius ruler"), "location", false},
    {"obd_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Vehicle speed"), "obd", false},
    {"obd_rpm", QT_TRANSLATE_NOOP("ApplicationProfiles", "Engine speed"), "obd", false},
    {"fps", QT_TRANSLATE_NOOP("ApplicationProfiles", "FPS"), "development", false},
    {"memory", QT_TRANSLATE_NOOP("ApplicationProfiles", "Process memory"), "development", false},
    {"dev_zoom_level", QT_TRANSLATE_NOOP("ApplicationProfiles", "Zoom level"), "development", false},
    {"dev_camera_tilt", QT_TRANSLATE_NOOP("ApplicationProfiles", "Camera tilt"), "development", false},
    {"dev_camera_distance", QT_TRANSLATE_NOOP("ApplicationProfiles", "Camera height"), "development", false},
    {"dev_target_distance", QT_TRANSLATE_NOOP("ApplicationProfiles", "Target distance"), "development", false},
};

const auto sunPositionId = QStringLiteral("day_night_mode_sun_position");

bool validSolarEvent(const QString &event)
{
    return event.isEmpty() || event == QLatin1String("day_night_mode_sunrise")
        || event == QLatin1String("day_night_mode_sunset");
}

const Widget *findWidget(const QString &id)
{
    const auto found = std::find_if(std::begin(widgetsCatalog), std::end(widgetsCatalog),
        [&id](const Widget &widget) { return id == QLatin1String(widget.id); });
    return found == std::end(widgetsCatalog) ? nullptr : found;
}

bool supportsPlacement(const Widget *widget)
{
    return widget && (QLatin1String(widget->id) == QLatin1String("trueBearing")
                      || QLatin1String(widget->id) == QLatin1String("magnetic_bearing")
                      || QLatin1String(widget->id) == QLatin1String("relative_bearing")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_max_speed")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_avg_speed")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_moving_time")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_uphill")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_downhill")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_slope")
                      || QLatin1String(widget->panel) == QLatin1String("device")
                      || QLatin1String(widget->panel) == QLatin1String("development"));
}

bool validPlacement(const QString &panel)
{
    return panel == QLatin1String("left") || panel == QLatin1String("right")
        || panel == QLatin1String("top") || panel == QLatin1String("bottom");
}

// Refill known slots in their new order, leaving future/plugin IDs in place.
QStringList mergeWidgetOrder(const QStringList &saved, const QStringList &order)
{
    QStringList merged;
    QSet<QString> seen;
    int next = 0;
    for (const auto &id : saved) {
        if (!findWidget(id)) {
            merged.append(id);
        } else if (order.contains(id) && !seen.contains(id)) {
            merged.append(order.at(next++));
            seen.insert(id);
        }
    }
    while (next < order.size())
        merged.append(order.at(next++));
    return merged;
}
}

QStringList ApplicationProfiles::widgetOrder() const
{
    QStringList order;
    const auto saved = m_settings.value(widgetKey(QStringLiteral("order"))).toStringList();
    for (const auto &id : saved) {
        if (findWidget(id) && !order.contains(id))
            order.append(id);
    }
    for (const auto &widget : widgetsCatalog) {
        const auto id = QString::fromLatin1(widget.id);
        if (!order.contains(id))
            order.append(id);
    }
    return order;
}

QVariantList ApplicationProfiles::widgets() const
{
    QVariantList result;
    const auto hidden = m_settings.value(widgetKey(QStringLiteral("hidden"))).toStringList();
    const auto enabled = m_settings.value(widgetKey(QStringLiteral("enabled"))).toStringList();
    for (const auto &id : widgetOrder()) {
        const auto *widget = findWidget(id);
        QVariantMap entry{
            {QStringLiteral("id"), id},
            {QStringLiteral("label"), tr(widget->label)},
            {QStringLiteral("panel"), QString::fromLatin1(widget->panel)},
            {QStringLiteral("enabled"), widget->enabledByDefault ? !hidden.contains(id) : enabled.contains(id)}
        };
        if (supportsPlacement(widget)) {
            const auto placement = m_settings.value(widgetKey(QStringLiteral("placement/") + id)).toString();
            entry.insert(QStringLiteral("placement"), validPlacement(placement) ? placement : QStringLiteral("right"));
        }
        if (entry.value(QStringLiteral("panel")) == QLatin1String("coordinates"))
            entry.insert(QStringLiteral("format"), m_settings.value(widgetKey(QStringLiteral("format/") + id)).toString());
        if (id == QLatin1String("average_speed")) {
            entry.insert(QStringLiteral("interval"), m_settings.value(widgetKey(QStringLiteral("averageSpeed/interval")), 1800).toInt());
            entry.insert(QStringLiteral("skipStops"), m_settings.value(widgetKey(QStringLiteral("averageSpeed/skipStops")), true).toBool());
        }
        if (id == QLatin1String("memory")) {
            const auto mode = m_settings.value(widgetKey(QStringLiteral("memoryMode")), 0).toInt();
            entry.insert(QStringLiteral("memoryMode"), qBound(0, mode, 2));
        }
        if (id == QLatin1String("dev_zoom_level"))
            entry.insert(QStringLiteral("mapScale"), m_settings.value(widgetKey(QStringLiteral("zoomMapScale")), false).toBool());
        if (id == QLatin1String("trip_recording_slope"))
            entry.insert(QStringLiteral("downhill"), m_settings.value(widgetKey(QStringLiteral("recordingSlopeDownhill")), false).toBool());
        if (id == QLatin1String("trip_recording_moving_time"))
            entry.insert(QStringLiteral("movingTimeMode"), qBound(0, m_settings.value(widgetKey(QStringLiteral("recordingMovingTimeMode")), 0).toInt(), 2));
        if (id == QLatin1String("trip_recording_max_speed") || id == QLatin1String("trip_recording_avg_speed"))
            entry.insert(QStringLiteral("speedMode"), qBound(0, m_settings.value(widgetKey(QStringLiteral("recordingSpeedMode/") + id), 0).toInt(), 2));
        if (QLatin1String(widget->panel) == QLatin1String("solar")) {
            entry.insert(QStringLiteral("timeLeft"),
                m_settings.value(widgetKey(QStringLiteral("solar/timeLeft/") + id), true).toBool());
            if (id == sunPositionId) {
                const auto event = m_settings.value(widgetKey(QStringLiteral("solar/event"))).toString();
                entry.insert(QStringLiteral("solarEvent"), validSolarEvent(event) ? event : QString());
            }
        }
        if (QLatin1String(widget->panel) == QLatin1String("markers")) {
            entry.insert(QStringLiteral("markerMode"), m_settings.value(widgetKey(QStringLiteral("markers/") + id + QStringLiteral("/mode")), QStringLiteral("distance")).toString());
            entry.insert(QStringLiteral("markerClick"), m_settings.value(widgetKey(QStringLiteral("markers/") + id + QStringLiteral("/click")), QStringLiteral("switch")).toString());
        }
        result.append(entry);
    }
    return result;
}

QVariantList ApplicationProfiles::widgetsForLayout(const QString &layout) const
{
    auto result = widgets();
    if (layout != QLatin1String("portrait") && layout != QLatin1String("landscape"))
        return result;
    auto saved = m_settings.value(widgetKey(QStringLiteral("panelOrder/") + layout)).toStringList();
    if (saved.isEmpty())
        return result;
    // Replace only movable entries, preserving the positions of other widget categories.
    // Legacy layouts predate placement for recording widgets: keep their old
    // order slots until the layout explicitly saves them as movable.
    const QSet<QString> savedIds(saved.cbegin(), saved.cend());
    // widgets() returns one entry per catalog ID; remove each as it is ordered.
    QHash<QString, QVariant> remaining;
    QList<qsizetype> positions;
    for (qsizetype i = 0; i < result.size(); ++i) {
        const auto map = result.at(i).toMap();
        const auto id = map.value(QStringLiteral("id")).toString();
        const auto recording = map.value(QStringLiteral("panel")) == QLatin1String("recording");
        if (map.contains(QStringLiteral("placement")) && (!recording || savedIds.contains(id))) {
            positions.append(i);
            saved.append(id); // Unlisted widgets follow the saved order in their original sequence.
            remaining.insert(id, result.at(i));
        }
    }
    qsizetype next = 0;
    for (const auto &id : std::as_const(saved)) {
        const auto entry = remaining.take(id);
        if (entry.isValid())
            result[positions.at(next++)] = entry;
    }
    return result;
}

bool ApplicationProfiles::moveWidgetInPanel(const QString &id, int offset, const QString &layout)
{
    if (!supportsPlacement(findWidget(id)) || (offset != -1 && offset != 1)
        || (layout != QLatin1String("portrait") && layout != QLatin1String("landscape")))
        return false;
    const auto entries = widgetsForLayout(layout);
    QStringList order;
    QString panel;
    for (const auto &entry : entries) {
        const auto map = entry.toMap();
        if (map.contains(QStringLiteral("placement"))) {
            order.append(map.value(QStringLiteral("id")).toString());
            if (order.last() == id)
                panel = map.value(QStringLiteral("placement")).toString();
        }
    }
    const int from = order.indexOf(id);
    for (int to = from + offset; to >= 0 && to < order.size(); to += offset) {
        const auto other = order.at(to);
        const auto key = widgetKey(QStringLiteral("placement/") + other);
        const auto stored = m_settings.value(key).toString();
        const auto placement = validPlacement(stored) ? stored : QStringLiteral("right");
        if (placement == panel) {
            order.swapItemsAt(from, to);
            const auto orderKey = widgetKey(QStringLiteral("panelOrder/") + layout);
            const auto saved = m_settings.value(orderKey).toStringList();
            m_settings.setValue(orderKey, mergeWidgetOrder(saved, order));
            emit widgetsChanged();
            return true;
        }
    }
    return false;
}

bool ApplicationProfiles::moveVisibleWidgetInPanel(const QString &id, int offset, const QString &layout)
{
    if ((offset != -1 && offset != 1)
        || (layout != QLatin1String("portrait") && layout != QLatin1String("landscape")))
        return false;
    const auto entries = widgetsForLayout(layout);
    QStringList order;
    QStringList visible;
    QString panel;
    for (const auto &entry : entries) {
        const auto values = entry.toMap();
        if (!values.contains(QStringLiteral("placement")))
            continue;
        order.append(values.value(QStringLiteral("id")).toString());
        if (order.last() == id && values.value(QStringLiteral("enabled")).toBool())
            panel = values.value(QStringLiteral("placement")).toString();
    }
    if (panel.isEmpty())
        return false;
    for (const auto &entry : entries) {
        const auto values = entry.toMap();
        if (values.value(QStringLiteral("placement")).toString() == panel
            && values.value(QStringLiteral("enabled")).toBool())
            visible.append(values.value(QStringLiteral("id")).toString());
    }
    const int from = visible.indexOf(id);
    const int to = from + offset;
    if (from < 0 || to < 0 || to >= visible.size())
        return false;
    order.swapItemsAt(order.indexOf(id), order.indexOf(visible.at(to)));
    const auto key = widgetKey(QStringLiteral("panelOrder/") + layout);
    m_settings.setValue(key, mergeWidgetOrder(m_settings.value(key).toStringList(), order));
    emit widgetsChanged();
    return true;
}

bool ApplicationProfiles::setWidgetVisible(const QString &id, bool visible)
{
    const auto *widget = findWidget(id);
    if (!widget)
        return false;
    const auto key = widgetKey(widget->enabledByDefault ? QStringLiteral("hidden") : QStringLiteral("enabled"));
    auto overrides = m_settings.value(key).toStringList();
    const bool overridden = visible != widget->enabledByDefault;
    if (overridden == overrides.contains(id))
        return true;
    if (overridden)
        overrides.append(id);
    else
        overrides.removeAll(id);
    m_settings.setValue(key, overrides);
    emit widgetsChanged();
    return true;
}

bool ApplicationProfiles::setWidgetCoordinateFormat(const QString &id, const QString &format)
{
    const auto *widget = findWidget(id);
    if (!widget || QLatin1String(widget->panel) != QLatin1String("coordinates"))
        return false;
    const auto key = widgetKey(QStringLiteral("format/") + id);
    if (m_settings.value(key).toString() == format)
        return true;
    if (!format.isEmpty() && !coordinateFormatIds().contains(format))
        return false;
    if (format.isEmpty())
        m_settings.remove(key);
    else
        m_settings.setValue(key, format);
    emit widgetsChanged();
    return true;
}

bool ApplicationProfiles::setSolarWidgetTimeLeft(const QString &id, bool showTimeLeft)
{
    const auto *widget = findWidget(id);
    if (!widget || QLatin1String(widget->panel) != QLatin1String("solar"))
        return false;
    const auto key = widgetKey(QStringLiteral("solar/timeLeft/") + id);
    if (m_settings.value(key, true).toBool() != showTimeLeft) {
        m_settings.setValue(key, showTimeLeft);
        emit widgetsChanged();
    }
    return true;
}

bool ApplicationProfiles::setSolarWidgetEvent(const QString &event)
{
    if (!validSolarEvent(event))
        return false;
    const auto key = widgetKey(QStringLiteral("solar/event"));
    if (m_settings.value(key).toString() != event) {
        m_settings.setValue(key, event);
        emit widgetsChanged();
    }
    return true;
}

bool ApplicationProfiles::setMarkerWidgetOption(const QString &id, const QString &option, const QString &value)
{
    const auto *widget = findWidget(id);
    if (!widget || QLatin1String(widget->panel) != QLatin1String("markers")
        || !((option == QLatin1String("mode") && (value == QLatin1String("distance") || value == QLatin1String("eta")))
             || (option == QLatin1String("click") && (value == QLatin1String("switch") || value == QLatin1String("location")))))
        return false;
    const auto key = widgetKey(QStringLiteral("markers/") + id + u'/' + option);
    if (m_settings.value(key).toString() != value) {
        m_settings.setValue(key, value);
        emit widgetsChanged();
    }
    return true;
}

bool ApplicationProfiles::moveWidget(const QString &id, int offset)
{
    const auto *widget = findWidget(id);
    if (!widget || (offset != -1 && offset != 1))
        return false;
    auto order = widgetOrder();
    const auto from = order.indexOf(id);
    auto to = from + offset;
    while (to >= 0 && to < order.size()) {
        if (QLatin1String(findWidget(order.at(to))->panel) == QLatin1String(widget->panel)) {
            order.swapItemsAt(from, to);
            const auto key = widgetKey(QStringLiteral("order"));
            const auto saved = m_settings.value(key).toStringList();
            m_settings.setValue(key, mergeWidgetOrder(saved, order));
            emit widgetsChanged();
            return true;
        }
        to += offset;
    }
    return false;
}

bool ApplicationProfiles::setWidgetPlacement(const QString &id, const QString &panel)
{
    if (!supportsPlacement(findWidget(id)) || !validPlacement(panel))
        return false;
    const auto key = widgetKey(QStringLiteral("placement/") + id);
    if (panel == QLatin1String("right"))
        m_settings.remove(key);
    else
        m_settings.setValue(key, panel);
    emit widgetsChanged();
    return true;
}
