#include "LiveMonitoring.h"

#include "settings/ApplicationProfiles.h"
#include "tracks/TrackRecorder.h"

#include <QNetworkReply>
#include <QDateTime>
#include <QRegularExpression>
#include <QSettings>
#include <QVariantMap>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>

namespace {

bool validIntervals(int interval, int maximumAge)
{
    return interval >= 0 && interval <= 3600 && maximumAge >= 1 && maximumAge <= 86400;
}

QString number(double value)
{
    return QString::number(std::isfinite(value) ? value : 0, 'g', 12);
}

QString coordinateNumber(double value)
{
    auto formatted = QString::number(std::isfinite(value) ? value : 0, 'f', 7);
    while (formatted.endsWith(u'0') && formatted.size() - formatted.indexOf(u'.') - 1 > 2)
        formatted.chop(1);
    return formatted;
}

} // namespace

LiveMonitoring::LiveMonitoring(QSettings &settings, const ApplicationProfiles &profiles,
                               std::function<qint64()> wallClock)
    : m_settings(settings), m_profiles(profiles),
      m_wallClock(wallClock ? std::move(wallClock) : [] { return QDateTime::currentMSecsSinceEpoch(); })
{
    m_clock.start();
    restoreOptions();
    connect(&profiles, &ApplicationProfiles::activeChanged, this, &LiveMonitoring::restoreOptions);
}

QString LiveMonitoring::settingsKey() const
{
    return QStringLiteral("recording/live/") + m_profiles.active();
}

void LiveMonitoring::restoreOptions()
{
    clearPending();
    const auto options = m_settings.value(settingsKey()).toMap();
    m_template = options.value(QStringLiteral("url")).toString();
    m_interval = options.value(QStringLiteral("interval"), 5).toInt();
    m_maximumAge = options.value(QStringLiteral("maximumAge"), 900).toInt();
    if (!validIntervals(m_interval, m_maximumAge)) {
        m_interval = 5;
        m_maximumAge = 900;
    }
    m_enabled = options.value(QStringLiteral("enabled")).toBool() && expand(m_template, {}, {}, 0).isValid();
    setError({});
    emit optionsChanged();
}

bool LiveMonitoring::setOptions(bool enabled, const QString &urlTemplate, int interval, int maximumAge)
{
    const auto url = urlTemplate.trimmed();
    if (!validIntervals(interval, maximumAge)) {
        setError(tr("Choose an interval from 0 to 3600 seconds and a maximum age from 1 to 86400 seconds."));
        return false;
    }
    if (enabled && !expand(url, {}, {}, 0).isValid()) {
        setError(tr("Enter a valid HTTP or HTTPS address. Use placeholders {0} to {11} in the path or query."));
        return false;
    }
    if (m_enabled != enabled || m_template != url)
        clearPending();
    m_enabled = enabled;
    m_template = url;
    m_interval = interval;
    m_maximumAge = maximumAge;
    m_settings.setValue(settingsKey(), QVariantMap{{QStringLiteral("enabled"), enabled},
        {QStringLiteral("url"), url}, {QStringLiteral("interval"), interval},
        {QStringLiteral("maximumAge"), maximumAge}});
    setError({});
    emit optionsChanged();
    return true;
}

QUrl LiveMonitoring::expand(const QString &urlTemplate, const QGeoPositionInfo &fix,
                            const Navigation &navigation, qint64 time)
{
    static const QRegularExpression authority(QStringLiteral("^https?://[^/?#]+"),
                                               QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression placeholder(QStringLiteral("\\{([0-9]{1,2})\\}"));
    const auto prefix = authority.match(urlTemplate);
    if (!prefix.hasMatch() || urlTemplate.size() > 4096)
        return {};

    const auto point = fix.coordinate();
    const std::array<QString, 12> fields{
        coordinateNumber(point.latitude()), coordinateNumber(point.longitude()),
        QString::number(time),
        number(fix.attribute(QGeoPositionInfo::HorizontalAccuracy)), number(point.altitude()),
        number(fix.attribute(QGeoPositionInfo::GroundSpeed)), number(fix.attribute(QGeoPositionInfo::Direction)),
        QString::number(navigation.hasRoute ? time + navigation.arrivalDuration : 0),
        QString::number(navigation.hasRoute ? time + navigation.nextStopDuration : 0),
        QString::number(navigation.remainingDistance), QString::number(navigation.nextStopDistance),
        QString::number(navigation.batteryLevel)
    };
    QString expanded;
    qsizetype start = 0;
    auto matches = placeholder.globalMatch(urlTemplate);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto field = match.captured(1).toUInt();
        if (match.capturedStart() < prefix.capturedEnd() || field >= fields.size())
            return {};
        expanded += QStringView(urlTemplate).sliced(start, match.capturedStart() - start);
        expanded += fields[field];
        start = match.capturedEnd();
    }
    expanded += QStringView(urlTemplate).sliced(start);
    if (expanded.contains(u'{') || expanded.contains(u'}'))
        return {};
    const QUrl url(expanded, QUrl::StrictMode);
    if (url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasFragment())
        return {};
    return url;
}

int LiveMonitoring::distanceToMarker(const QGeoCoordinate &location, const QGeoCoordinate &marker)
{
    if (!location.isValid() || !marker.isValid())
        return 0;

    // Match the radius and whole-meter truncation used by OsmAnd live monitoring.
    constexpr double earthRadiusMeters = 6372800.0;
    const double sinHalfLatitude = std::sin(qDegreesToRadians(marker.latitude() - location.latitude()) / 2);
    const double sinHalfLongitude = std::sin(qDegreesToRadians(marker.longitude() - location.longitude()) / 2);
    const double haversine = sinHalfLatitude * sinHalfLatitude
        + std::cos(qDegreesToRadians(location.latitude())) * std::cos(qDegreesToRadians(marker.latitude()))
            * sinHalfLongitude * sinHalfLongitude;
    return static_cast<int>(2 * earthRadiusMeters * std::asin(std::sqrt(std::clamp(haversine, 0.0, 1.0))));
}

void LiveMonitoring::setRecording(bool recording)
{
    if (m_recording == recording)
        return;
    m_recording = recording;
    if (!recording)
        clearPending();
}

void LiveMonitoring::clearPending()
{
    m_pending.clear();
    m_lastPoint = {};
    m_lastSampleTime = 0;
    if (auto *reply = m_reply.data()) {
        m_reply.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

bool LiveMonitoring::acceptsFix(const QGeoPositionInfo &fix, const TrackRecorder &recorder)
{
    if (!m_enabled || !m_recording || recorder.state() != TrackRecorder::Recording)
        return false;
    if (recorder.passesQualityFilters(fix))
        return true;

    // A rejected fix can retry an earlier sample without recording its own position.
    sendNext();
    return false;
}

void LiveMonitoring::reportFix(const QGeoPositionInfo &fix, int minimumDistance, const Navigation &navigation)
{
    if (!m_enabled || !m_recording || !fix.isValid())
        return;
    const auto time = m_wallClock();
    const bool intervalElapsed = time - m_lastSampleTime > qint64(m_interval) * 1000;
    const bool movedFarEnough = !m_lastPoint.isValid()
        || m_lastPoint.distanceTo(fix.coordinate()) >= minimumDistance;
    if (intervalElapsed && movedFarEnough) {
        // Keep the backlog bounded if an endpoint cannot be reached for a long time.
        if (m_pending.size() == 1024) {
            if (!m_reply)
                m_pending.dequeue();
            else
                m_pending.removeAt(1);
        }
        m_pending.enqueue({expand(m_template, fix, navigation, time), m_clock.elapsed()});
        m_lastPoint = fix.coordinate();
        m_lastSampleTime = time;
    }
    sendNext();
}

void LiveMonitoring::sendNext()
{
    if (m_reply)
        return;
    const auto cutoff = m_clock.elapsed() - qint64(m_maximumAge) * 1000;
    while (!m_pending.isEmpty() && m_pending.head().queuedAt < cutoff)
        m_pending.dequeue();
    if (m_pending.isEmpty())
        return;

    QNetworkRequest request(m_pending.head().url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setTransferTimeout(10000);
    auto *reply = m_network.get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [reply] { reply->readAll(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool sent = reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
        m_reply.clear();
        reply->deleteLater();
        if (!sent) {
            setError(tr("Could not send the live location. The app will retry after another fix."));
            return;
        }
        m_pending.dequeue();
        setError({});
        sendNext();
    });
}

void LiveMonitoring::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}
