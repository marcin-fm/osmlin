#include "SolarWidgets.h"

#include "SunriseSunset.h"

#include <QLocale>

namespace {

QVariantMap describe(const QString &label, const QDateTime &time, const QDateTime &now)
{
    if (!time.isValid())
        return {{QStringLiteral("label"), label}};
    const auto minutes = now.msecsTo(time) / 60000;
    const auto locale = QLocale();
    const auto minutePart = minutes % 60;
    const auto minuteText = (minutePart < 10 ? locale.zeroDigit() : QString()) + locale.toString(minutePart);
    return {
        {QStringLiteral("label"), label},
        {QStringLiteral("clock"), locale.toString(time, QStringLiteral("HH:mm ddd"))},
        {QStringLiteral("remaining"), SolarWidgets::tr("%1:%2 h")
            .arg(locale.toString(minutes / 60), minuteText)}
    };
}

}

SolarWidgets::SolarWidgets(QObject *parent) : QObject(parent)
{
    m_settleTimer.setSingleShot(true);
    m_settleTimer.setInterval(150);
    m_clockTimer.setSingleShot(true);
    connect(&m_settleTimer, &QTimer::timeout, this, &SolarWidgets::refresh);
    connect(&m_clockTimer, &QTimer::timeout, this, &SolarWidgets::refresh);
}

void SolarWidgets::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    if (active) {
        refresh();
    } else {
        m_settleTimer.stop();
        m_clockTimer.stop();
    }
    emit activeChanged();
}

void SolarWidgets::setCenter(const QPointF &center)
{
    if (m_center == center)
        return;
    m_center = center;
    if (m_active)
        m_settleTimer.start();
    emit centerChanged();
}

void SolarWidgets::refresh()
{
    using namespace SunriseSunset;
    const QGeoCoordinate location(m_center.y(), m_center.x());
    const auto now = QDateTime::currentDateTime();
    constexpr int minuteMs = 60000;
    const bool locationChanged = !m_lastCenter.isValid() || m_lastCenter.distanceTo(location) >= 10;
    if (locationChanged || !location.isValid() || !m_calculatedAt.isValid()
        || m_calculatedAt > now || m_calculatedAt.date() != now.date()
        || m_calculatedAt.offsetFromUtc() != now.offsetFromUtc()
        || (m_sunrise.isValid() && m_sunrise <= now) || (m_sunset.isValid() && m_sunset <= now)) {
        m_lastCenter = location;
        m_calculatedAt = now;
        m_sunrise = nextEvent(location, now, Event::Sunrise);
        m_sunset = nextEvent(location, now, Event::Sunset);
    }

    const auto sunrise = describe(tr("Sunrise"), m_sunrise, now);
    const auto sunset = describe(tr("Sunset"), m_sunset, now);
    const bool daytime = isDaytime(location, now).value_or(false);
    const QVariantMap events{
        {QStringLiteral("day_night_mode_sunrise"), sunrise},
        {QStringLiteral("day_night_mode_sunset"), sunset},
        {QStringLiteral("day_night_mode_sun_position"), daytime ? sunset : sunrise}
    };
    if (m_events != events) {
        m_events = events;
        emit eventsChanged();
    }

    // Refresh when one of the displayed countdowns changes, or at least once
    // a minute so wall clock and time-zone changes don't leave stale values.
    int interval = minuteMs;
    for (const auto &event : {m_sunrise, m_sunset}) {
        if (event.isValid())
            interval = qMin(interval, int(now.msecsTo(event) % minuteMs) + 1);
    }
    m_clockTimer.start(interval);
}
