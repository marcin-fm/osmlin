#include "TrackList.h"
#include "TrackFilters.h"
#include "TrackActivity.h"
#include "TrackOrganization.h"

#include <QDateTime>
#include <QColor>
#include <QLocale>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace {
struct SortOption {
    Tracks::SortMode mode;
    const char *label;
};
constexpr SortOption sortChoices[] = {
    {Tracks::Nearest, QT_TRANSLATE_NOOP("TrackList", "Nearest to current location")},
    {Tracks::NearestToMapCenter, QT_TRANSLATE_NOOP("TrackList", "Nearest to map center")},
    {Tracks::LastModified, QT_TRANSLATE_NOOP("TrackList", "Last modified")},
    {Tracks::NameAscending, QT_TRANSLATE_NOOP("TrackList", "Name: A – Z")},
    {Tracks::NameDescending, QT_TRANSLATE_NOOP("TrackList", "Name: Z – A")},
    {Tracks::ValueDescending, QT_TRANSLATE_NOOP("TrackList", "Highest first")},
    {Tracks::ValueAscending, QT_TRANSLATE_NOOP("TrackList", "Lowest first")},
    {Tracks::DateAscending, QT_TRANSLATE_NOOP("TrackList", "Newest date first")},
    {Tracks::DateDescending, QT_TRANSLATE_NOOP("TrackList", "Oldest date first")},
    {Tracks::DistanceDescending, QT_TRANSLATE_NOOP("TrackList", "Longest distance first")},
    {Tracks::DistanceAscending, QT_TRANSLATE_NOOP("TrackList", "Shortest distance first")},
    {Tracks::DurationDescending, QT_TRANSLATE_NOOP("TrackList", "Longest duration first")},
    {Tracks::DurationAscending, QT_TRANSLATE_NOOP("TrackList", "Shortest duration first")},
};
}

TrackList::TrackList(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    m_collator.setCaseSensitivity(Qt::CaseInsensitive);
    setDynamicSortFilter(true);
    sort(0);
    connect(this, &QAbstractItemModel::modelReset, this, &TrackList::groupsChanged);
    connect(this, &QAbstractItemModel::rowsInserted, this, &TrackList::groupsChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &TrackList::groupsChanged);
    connect(this, &QAbstractItemModel::dataChanged, this, &TrackList::groupsChanged);
}

Tracks *TrackList::tracks() const
{
    return qobject_cast<Tracks *>(sourceModel());
}

void TrackList::setTracks(Tracks *tracks)
{
    if (tracks == this->tracks())
        return;
    disconnect(m_sortModeConnection);
    disconnect(m_nearestCitiesConnection);
    for (const auto &connection : std::as_const(m_statisticsConnections))
        disconnect(connection);
    m_statisticsConnections.clear();
    setSourceModel(tracks);
    if (tracks) {
        m_sortModeConnection = connect(tracks, &Tracks::sortModeChanged, this, [this] {
            invalidate();
            emit sortModeChanged();
            emit groupsChanged();
        });
        m_nearestCitiesConnection = connect(tracks, &Tracks::nearestCitiesChanged, this, [this] {
            emit statisticsChanged();
            if (m_organization.value(QStringLiteral("type")).toString() == u"NEAREST_CITY"
                || m_criteria.contains(QStringLiteral("cities"))) {
                invalidate();
                emit groupsChanged();
            }
        });
        m_statisticsConnections = {
            connect(tracks, &Tracks::modelReset, this, &TrackList::statisticsChanged),
            connect(tracks, &Tracks::rowsInserted, this, &TrackList::statisticsChanged),
            connect(tracks, &Tracks::rowsRemoved, this, &TrackList::statisticsChanged),
            connect(tracks, &Tracks::dataChanged, this, &TrackList::statisticsChanged)
        };
        if (m_organization.value(QStringLiteral("type")).toString() == u"NEAREST_CITY"
            || m_criteria.contains(QStringLiteral("cities")))
            tracks->requestNearestCities();
    }
    emit tracksChanged();
    emit sortModeChanged();
    emit statisticsChanged();
}

void TrackList::setReference(const QGeoCoordinate &coordinate)
{
    if (coordinate == m_reference)
        return;
    m_reference = coordinate;
    if (sortMode() == Tracks::Nearest || sortMode() == Tracks::NearestToMapCenter)
        invalidate();
    emit referenceChanged();
}

void TrackList::requestFilterCities()
{
    if (tracks())
        tracks()->requestNearestCities();
}

QVariantMap TrackList::filterValues() const
{
    QStringList cities{QString()}, colors{QString()}, widths{QString()};
    if (tracks()) {
        for (const auto &track : tracks()->m_tracks) {
            if (tracks()->m_nearestCities.contains(track.analysisStart)) {
                const auto city = tracks()->m_nearestCities.value(track.analysisStart);
                if (!cities.contains(city))
                    cities.append(city);
            }
            const auto color = QColor::fromString(track.appearance.value(QStringLiteral("color")).toString());
            const auto colorText = color.isValid()
                ? color.name(color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb).toUpper()
                : track.overview.value(QStringLiteral("filterColor")).toString();
            if (!colors.contains(colorText))
                colors.append(colorText);
            const auto width = track.appearance.value(QStringLiteral("width"), track.overview.value(QStringLiteral("filterWidth"))).toString();
            if (!widths.contains(width))
                widths.append(width);
        }
    }
    return {{QStringLiteral("cities"), cities}, {QStringLiteral("colors"), colors},
            {QStringLiteral("widths"), widths}};
}

void TrackList::setFolder(const QString &folder)
{
    if (m_folder == folder)
        return;
    m_folder = folder;
    invalidate();
    emit folderChanged();
    emit sortModeChanged();
    emit statisticsChanged();
}

void TrackList::setSmartFolder(const QString &folder)
{
    if (m_smartFolder == folder)
        return;
    const auto previousScope = sortScope();
    m_smartFolder = folder;
    invalidate();
    emit smartFolderChanged();
    emit sortModeChanged();
    emit statisticsChanged();
    if (sortScope() != previousScope)
        emit sortScopeChanged();
}

Tracks::SortScope TrackList::sortScope() const
{
    using Scope = Tracks::SortScope;
    if (m_smartFolder.isEmpty() || m_organization.isEmpty() || !m_group.isEmpty())
        return Scope::Tracks;
    const auto type = m_organization.value(QStringLiteral("type")).toString();
    return type == u"ACTIVITY" || type == u"NEAREST_CITY" ? Scope::OrganizedByName : Scope::OrganizedByValue;
}

Tracks::SortMode TrackList::sortMode() const
{
    if (!tracks())
        return Tracks::defaultSortMode(m_smartFolder, sortScope());
    if (m_smartFolder.isEmpty())
        return tracks()->folderSortMode(m_folder);
    return tracks()->smartSortMode(m_smartFolder, sortScope(),
                                   m_organization.value(QStringLiteral("type")).toString(), m_group);
}

QVariantList TrackList::sortOptions() const
{
    const auto scope = sortScope();
    QVariantList options;
    for (const auto &choice : sortChoices) {
        if (Tracks::isSortModeAllowed(choice.mode, scope))
            options.append(QVariantMap{{"mode", int(choice.mode)}, {"label", tr(choice.label)}});
    }
    return options;
}

bool TrackList::setSortMode(Tracks::SortMode mode)
{
    if (!tracks())
        return false;
    if (m_smartFolder.isEmpty())
        return tracks()->setFolderSortMode(m_folder, mode);
    return tracks()->setSmartSortMode(m_smartFolder, sortScope(),
                                     m_organization.value(QStringLiteral("type")).toString(), m_group, mode);
}

void TrackList::setCriteria(const QVariantMap &criteria)
{
    const auto normalized = TrackFilters::normalize(criteria);
    if (m_validCriteria == normalized.has_value() && (!normalized || *normalized == m_criteria))
        return;
    m_validCriteria = normalized.has_value();
    m_criteria = normalized.value_or(QVariantMap{});
    if (tracks() && m_criteria.contains(QStringLiteral("cities")))
        tracks()->requestNearestCities();
    invalidate();
    emit criteriaChanged();
    emit statisticsChanged();
}

void TrackList::setSearching(bool searching)
{
    if (m_searching == searching)
        return;
    m_searching = searching;
    invalidate();
    emit searchingChanged();
    emit statisticsChanged();
}

bool TrackList::checkCriteria(const QVariantMap &criteria) const
{
    return TrackFilters::normalize(criteria).has_value();
}

QStringList TrackList::fileNames() const
{
    QStringList files;
    for (int row = 0; row < rowCount(); ++row)
        files.append(index(row, 0).data(Tracks::FileName).toString());
    return files;
}

QStringList TrackList::filesInGroups(const QStringList &keys) const
{
    if (keys.isEmpty() || !tracks() || m_organization.isEmpty())
        return {};

    const QSet<QString> selected(keys.cbegin(), keys.cend());
    QStringList files;
    for (int row = 0; row < rowCount(); ++row) {
        const auto &track = tracks()->m_tracks.at(mapToSource(index(row, 0)).row());
        if (selected.contains(groupFor(track).key))
            files.append(track.file);
    }
    return files;
}

QVariantMap TrackList::statistics() const
{
    const auto *source = tracks();
    if (!source || (m_searching && m_smartFolder.isEmpty()))
        return {};

    int count = 0;
    double distance = 0;
    double uphill = 0;
    double downhill = 0;
    qint64 duration = 0;
    qint64 fileSize = 0;
    const auto add = [&](const Tracks::Track &track) {
        ++count;
        distance += track.overview.value(QStringLiteral("distance")).toDouble();
        uphill += track.overview.value(QStringLiteral("elevationGain")).toDouble();
        downhill += track.overview.value(QStringLiteral("elevationLoss")).toDouble();
        duration += qRound64(track.overview.value(QStringLiteral("duration")).toDouble());
        fileSize += track.fileSize;
    };
    if (m_searching) {
        for (int row = 0; row < rowCount(); ++row)
            add(source->m_tracks.at(mapToSource(index(row, 0)).row()));
    } else {
        const auto prefix = m_folder + u'/';
        for (const auto &track : source->m_tracks) {
            if (m_folder.isEmpty() || track.file.startsWith(prefix))
                add(track);
        }
    }

    if (count == 0)
        return {};
    return {{QStringLiteral("count"), count}, {QStringLiteral("distance"), distance},
            {QStringLiteral("uphill"), uphill}, {QStringLiteral("downhill"), downhill},
            {QStringLiteral("duration"), duration}, {QStringLiteral("fileSize"), fileSize}};
}

void TrackList::setOrganization(const QVariantMap &parameters)
{
    const auto supported = TrackOrganization::isSupported(QJsonObject::fromVariantMap(parameters))
        ? parameters : QVariantMap{};
    if (m_organization == supported)
        return;
    const auto previousScope = sortScope();
    m_organization = supported;
    if (tracks() && m_organization.value(QStringLiteral("type")).toString() == u"NEAREST_CITY")
        tracks()->requestNearestCities();
    invalidate();
    emit organizationChanged();
    emit groupsChanged();
    emit sortModeChanged();
    emit statisticsChanged();
    if (sortScope() != previousScope)
        emit sortScopeChanged();
}

void TrackList::setGroup(const QString &key)
{
    if (m_group == key)
        return;
    const auto previousScope = sortScope();
    m_group = key;
    invalidate();
    emit groupChanged();
    emit groupsChanged();
    emit sortModeChanged();
    emit statisticsChanged();
    if (sortScope() != previousScope)
        emit sortScopeChanged();
}

TrackList::Group TrackList::groupFor(const Tracks::Track &track) const
{
    const auto type = m_organization.value(QStringLiteral("type")).toString();
    if (type == u"ACTIVITY") {
        const auto label = TrackActivity::label(track.activity);
        return label.isEmpty() ? Group{QStringLiteral("-"), tr("None")} : Group{track.activity, label};
    }
    if (type == u"NEAREST_CITY") {
        const auto city = tracks()->m_nearestCities.value(track.analysisStart);
        return city.isEmpty() ? Group{QStringLiteral("-"), tr("None")} : Group{city, city};
    }
    if (type == u"YEAR_OF_CREATION" || type == u"MONTH_AND_YEAR") {
        const auto timestamp = track.created > 0 ? track.created : track.modified;
        const auto date = QDateTime::fromMSecsSinceEpoch(timestamp).date();
        const auto start = QDate(date.year(), type == u"YEAR_OF_CREATION" ? 1 : date.month(), 1);
        if (!start.isValid())
            return {QStringLiteral("-"), tr("No date")};
        const auto label = type == u"YEAR_OF_CREATION" ? QString::number(start.year())
            : QLocale().toString(start, QStringLiteral("MMMM yyyy"));
        return {start.toString(Qt::ISODate), label, double(start.toJulianDay())};
    }
    const auto *range = TrackOrganization::range(type);
    if (!range)
        return {};

    double value = track.overview.value(QString::fromLatin1(range->field)).toDouble();
    if (type == u"DURATION")
        value *= 1000;
    if (type == u"MAX_ALTITUDE")
        value = std::max(-100.0, value);
    const double step = m_organization.value(QStringLiteral("stepSize")).toDouble();
    const double start = std::floor(value / step) * step;
    const double end = start + step;
    if (!std::isfinite(start) || !std::isfinite(end) || end <= start)
        return {};
    const QLocale locale;
    return {QString::number(start, 'g', 17), tr("%1–%2 %3").arg(
        locale.toString(start * range->displayScale, 'g', 8),
        locale.toString(end * range->displayScale, 'g', 8),
        TrackOrganization::unitLabel(*range)), start};
}

QVariantList TrackList::organizationOptions() const
{
    return TrackOrganization::options();
}

QVariantList TrackList::groups() const
{
    if (m_organization.isEmpty() || !tracks() || !m_group.isEmpty())
        return {};

    QHash<QString, Group> grouped;
    for (int row = 0; row < rowCount(); ++row) {
        auto group = groupFor(tracks()->m_tracks.at(mapToSource(index(row, 0)).row()));
        if (group.key.isEmpty())
            continue;
        auto &entry = grouped[group.key];
        if (entry.count == 0)
            entry = std::move(group);
        ++entry.count;
    }
    auto sorted = grouped.values();
    const auto mode = m_smartFolder.isEmpty() ? Tracks::ValueAscending : sortMode();
    std::sort(sorted.begin(), sorted.end(), [this, mode](const Group &left, const Group &right) {
        if (left.order != right.order && (mode == Tracks::ValueDescending || mode == Tracks::ValueAscending))
            return mode == Tracks::ValueDescending ? left.order > right.order : left.order < right.order;
        const int nameOrder = m_collator.compare(left.name, right.name);
        const int order = nameOrder != 0 ? nameOrder : left.key.compare(right.key);
        return mode == Tracks::NameDescending ? order > 0 : order < 0;
    });

    QVariantList result;
    for (const auto &group : sorted)
        result.append(QVariantMap{{"key", group.key}, {"name", group.name}, {"count", group.count}});
    return result;
}

bool TrackList::filterAcceptsRow(int row, const QModelIndex &) const
{
    const auto &track = tracks()->m_tracks.at(row);
    const auto &file = track.file;
    if (m_searching) {
        if (!m_validCriteria)
            return false;
        if (!m_group.isEmpty() && groupFor(track).key != m_group)
            return false;
        if (m_criteria.isEmpty())
            return true;

        const auto created = track.created > 0 ? track.created : track.modified;
        const auto date = created > 0 ? QDateTime::fromMSecsSinceEpoch(created).date() : QDate();
        const auto distance = track.overview.value(QStringLiteral("distance")).toDouble();
        const auto duration = track.overview.value(QStringLiteral("duration")).toDouble();
        const auto altitude = track.overview.value(QStringLiteral("maxElevation")).toDouble();
        const bool hasElevation = track.overview.value(QStringLiteral("hasElevation")).toBool();
        TrackFilters::Track parameters{file, track.name, date, distance, duration,
                                       hasElevation ? altitude : -100.0,
                                       track.shown, !track.waypoints.isEmpty()};
        parameters.activity = track.activity;
        parameters.creationTime = created;
        parameters.hasCreationTime = created > 0;
        parameters.hasMaximumAltitude = hasElevation;
        parameters.cityKnown = !track.analysisStart.isValid() || tracks()->m_nearestCities.contains(track.analysisStart);
        parameters.city = tracks()->m_nearestCities.value(track.analysisStart);
        const auto color = track.appearance.value(QStringLiteral("color")).toString();
        const auto parsedColor = QColor::fromString(color);
        parameters.color = parsedColor.isValid()
            ? parsedColor.name(parsedColor.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb).toUpper()
            : track.overview.value(QStringLiteral("filterColor")).toString();
        parameters.width = track.appearance.value(QStringLiteral("width"), track.overview.value(QStringLiteral("filterWidth"))).toString();
        parameters.hasVehicleMetrics = track.overview.value(QStringLiteral("hasVehicleMetrics")).toBool();
        parameters.metrics.insert(QStringLiteral("movingTime"), track.overview.value(QStringLiteral("movingMillis")).toDouble() / 1000);
        if (track.overview.value(QStringLiteral("hasSpeed")).toBool()
            && track.overview.value(QStringLiteral("avgSpeed")).toDouble() >= 0) {
            parameters.metrics.insert(QStringLiteral("averageSpeed"), track.overview.value(QStringLiteral("avgSpeed")));
            parameters.metrics.insert(QStringLiteral("maximumSpeed"), track.overview.value(QStringLiteral("maxSpeed")));
        }
        if (hasElevation) {
            parameters.metrics.insert(QStringLiteral("averageAltitude"), track.overview.value(QStringLiteral("avgElevation")));
            parameters.metrics.insert(QStringLiteral("uphill"), track.overview.value(QStringLiteral("elevationGain")));
            parameters.metrics.insert(QStringLiteral("downhill"), track.overview.value(QStringLiteral("elevationLoss")));
        }
        for (const auto &pair : {qMakePair("avgSensorSpeed", "avgSensorSpeed"),
                                 qMakePair("maxSensorSpeed", "avgSensorSpeed"),
                                 qMakePair("avgHeartRate", "avgHeartRate"), qMakePair("maxHeartRate", "avgHeartRate"),
                                 qMakePair("avgCadence", "avgCadence"), qMakePair("maxCadence", "avgCadence"),
                                 qMakePair("avgPower", "avgPower"), qMakePair("maxPower", "avgPower")}) {
            if (track.overview.contains(QLatin1String(pair.second))
                && track.overview.contains(QLatin1String(pair.first))
                && track.overview.value(QLatin1String(pair.second)).toDouble() != -1)
                parameters.metrics.insert(QLatin1String(pair.first), track.overview.value(QLatin1String(pair.first)));
        }
        if (track.overview.value(QStringLiteral("hasTemperature")).toBool()) {
            parameters.metrics.insert(QStringLiteral("avgTemperature"), track.overview.value(QStringLiteral("avgTemperature")));
            parameters.metrics.insert(QStringLiteral("maxTemperature"), track.overview.value(QStringLiteral("maxTemperature")));
        }
        return TrackFilters::matches(m_criteria, parameters);
    }
    const auto separator = file.lastIndexOf(u'/');
    return separator < 0 ? m_folder.isEmpty() : file.left(separator) == m_folder;
}

bool TrackList::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    const auto mode = sortMode();
    const auto nameOrder = [&] {
        const int byName = m_collator.compare(left.data(Tracks::Name).toString(),
                                              right.data(Tracks::Name).toString());
        if (byName != 0)
            return byName;
        return left.data(Tracks::FileName).toString().compare(right.data(Tracks::FileName).toString());
    };
    const auto compareTimes = [&](int role, bool newestFirst) {
        const qint64 a = left.data(role).toLongLong();
        const qint64 b = right.data(role).toLongLong();
        if (a == b || (a <= 0 && b <= 0))
            return nameOrder() < 0;
        if (a <= 0 || b <= 0)
            return a > b;
        return newestFirst ? a > b : a < b;
    };
    const auto compareMetrics = [&](int role, bool longestFirst) {
        const double a = left.data(role).toDouble();
        const double b = right.data(role).toDouble();
        if (a == b)
            return nameOrder() < 0;
        return longestFirst ? a > b : a < b;
    };
    switch (mode) {
    case Tracks::Nearest:
    case Tracks::NearestToMapCenter: {
        if (m_reference.isValid()) {
            const auto distance = [&](const QModelIndex &index) {
                const auto point = index.data(Tracks::Start).toPointF();
                return m_reference.distanceTo(QGeoCoordinate(point.y(), point.x()));
            };
            const double a = distance(left);
            const double b = distance(right);
            if (a != b)
                return a < b;
        }
        return nameOrder() < 0;
    }
    case Tracks::LastModified:
        return compareTimes(Tracks::Modified, true);
    case Tracks::NameAscending:
    case Tracks::ValueAscending:
    case Tracks::ValueDescending:
        return nameOrder() < 0;
    case Tracks::NameDescending:
        return nameOrder() > 0;
    case Tracks::DateAscending:
        return compareTimes(Tracks::Created, true);
    case Tracks::DateDescending:
        return compareTimes(Tracks::Created, false);
    case Tracks::DistanceDescending:
    case Tracks::DistanceAscending:
        return compareMetrics(Tracks::Distance, mode == Tracks::DistanceDescending);
    case Tracks::DurationDescending:
    case Tracks::DurationAscending:
        return compareMetrics(Tracks::Duration, mode == Tracks::DurationDescending);
    }
    return false;
}
