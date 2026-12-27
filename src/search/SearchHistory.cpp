#include <OsmAndCore/CollatorStringMatcher.h>

#include "SearchHistory.h"
#include "PoiConditions.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGeoCoordinate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QSettings>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

QVariantMap historyPoiDetails(const QJsonObject &metadata)
{
    const auto hours = metadata.value(QStringLiteral("openingHours")).toString();
    if (hours.isEmpty() || metadata.value(QStringLiteral("objectType")).toString() != QLatin1String("POI")
        || metadata.value(QStringLiteral("poiSubtypeKey")).toString().isEmpty())
        return {};
    QVariantMap details{{QStringLiteral("openingHours"), hours}};
    if (const auto open = PoiConditions::openingStatus(hours, QDateTime::currentDateTime()))
        details.insert(QStringLiteral("openNow"), *open);
    return details;
}

// Android HistoryEntry.DEF_INTERVALS_MIN and SearchHistoryHelper.HISTORY_LIMIT.
constexpr std::array<int, 6> intervals{5, 60, 1440, 7200, 14400, 43200};
constexpr int historyLimit = 1500;
constexpr qint64 millisPerMinute = 60'000;
QString enabledKey(SearchHistory::Source source)
{
    return source == SearchHistory::Source::Search ? QStringLiteral("search/historyEnabled")
                                                  : QStringLiteral("navigation/historyEnabled");
}

// Mirrors PointDescription.deserializeFromString and equals on Android.
struct HistoryDescription {
    QString type;
    QString typeName;
    QString name;
    double latitude = 0;
    double longitude = 0;

    bool operator==(const HistoryDescription &other) const
    {
        return type == other.type && typeName == other.typeName && name == other.name
            && latitude == other.latitude && longitude == other.longitude;
    }
};

HistoryDescription historyDescription(const QString &serialized, const QPointF &location)
{
    HistoryDescription result;
    const auto separator = serialized.indexOf(u'#');
    if (separator < 0) {
        result.type = QStringLiteral("location");
    } else {
        const auto type = serialized.left(separator);
        const auto dot = type.indexOf(u'.');
        result.type = dot < 0 ? type : type.left(dot);
        if (dot >= 0)
            result.typeName = type.mid(dot + 1);
        const auto icon = serialized.indexOf(u'#', separator + 1);
        result.name = (icon < 0 ? serialized.mid(separator + 1)
                                : serialized.mid(separator + 1, icon - separator - 1)).trimmed();
    }
    if (result.type == QLatin1String("location")) {
        result.latitude = location.y();
        result.longitude = location.x();
    }
    return result;
}

bool isTrack(const QJsonObject &metadata)
{
    return metadata.value(QStringLiteral("objectType")).toString() == QLatin1String("GPX_TRACK")
        || metadata.value(QStringLiteral("pointDescription")).toString().section(u'#', 0, 0)
               .section(u'.', 0, 0) == QLatin1String("gpx_file");
}

bool requiresSource(const QJsonObject &metadata)
{
    const auto type = metadata.value(QStringLiteral("pointDescription")).toString()
                          .section(u'#', 0, 0).section(u'.', 0, 0);
    return isTrack(metadata) || type == QLatin1String("poi_type")
        || type == QLatin1String("custom_poi_filter")
        || metadata.value(QStringLiteral("objectType")).toString() == QLatin1String("POI_TYPE")
        || metadata.value(QStringLiteral("objectType")).toString() == QLatin1String("INDEX_ITEM");
}

QString trackFile(const QJsonObject &metadata)
{
    if (!isTrack(metadata))
        return {};
    return metadata.value(QStringLiteral("pointDescription")).toString().section(u'#', 1, 1).trimmed();
}

// SearchHistoryAPI.createSearchResult resolves these from persisted metadata
// unless an earlier POI-type, custom-filter or GPX branch takes precedence.
bool resolvesAddress(const QJsonObject &metadata, const QString &title, const QPointF &location)
{
    const auto description = historyDescription(metadata.value(QStringLiteral("pointDescription")).toString(), location);
    if (title.isEmpty() || description.type == QLatin1String("poi_type")
        || description.type == QLatin1String("custom_poi_filter") || description.type == QLatin1String("gpx_file"))
        return false;
    const auto type = metadata.value(QStringLiteral("objectType")).toString();
    return type == QLatin1String("CITY") || type == QLatin1String("VILLAGE")
        || type == QLatin1String("BOUNDARY") || type == QLatin1String("POSTCODE")
        || type == QLatin1String("STREET") || type == QLatin1String("HOUSE")
        || type == QLatin1String("STREET_INTERSECTION");
}
}

void SearchHistory::Entry::markAccessed(qint64 now)
{
    std::array<double, intervals.size()> updated;
    for (size_t i = 0; i < intervals.size(); ++i) {
        const qint64 overlap = lastAccessed - (now - intervals[i] * millisPerMinute);
        double usage = 0;
        if (overlap > 0) {
            for (size_t j = 0; j < intervals.size(); ++j) {
                const double fraction = std::min(1.0, double(overlap) / (intervals[j] * millisPerMinute));
                usage = std::max(usage, frequency[j] * fraction);
            }
        }
        updated[i] = usage + 1;
    }
    frequency = updated;
    lastAccessed = now;
}

double SearchHistory::Entry::rank(qint64 now) const
{
    const double age = (now - lastAccessed) / 1000 + 1;
    const auto weight = [](double usage, double elapsed) { return elapsed > 0 ? usage / elapsed : 0; };
    double previousInterval = 0;
    double usage = 1;
    double result = weight(usage, age);
    for (size_t i = 0; i < intervals.size(); ++i) {
        if (frequency[i] <= usage)
            continue;
        const double interval = intervals[i] * millisPerMinute;
        usage = frequency[i] - usage;
        result += weight(usage, age + (interval + previousInterval) / 2);
        previousInterval = interval;
    }
    return result;
}

void SearchHistory::sort(QList<Entry> &entries, qint64 now)
{
    struct RankedEntry { double score; qsizetype index; };
    QList<RankedEntry> order;
    order.reserve(entries.size());
    for (qsizetype i = 0; i < entries.size(); ++i)
        order.append({entries.at(i).rank(now), i});
    std::stable_sort(order.begin(), order.end(), [](const RankedEntry &a, const RankedEntry &b) {
        return a.score > b.score;
    });
    QList<Entry> sorted;
    sorted.reserve(entries.size());
    for (const auto &row : std::as_const(order))
        sorted.append(std::move(entries[row.index]));
    entries.swap(sorted);
}

SearchHistory::SearchHistory(const QString &path, QSettings *settings, QObject *parent, Source source)
    : QAbstractListModel(parent), m_path(path), m_source(source), m_settings(settings),
      m_enabled(!settings || settings->value(enabledKey(source), true).toBool())
{
    QFile file(path);
    if (!file.exists())
        return;
    const auto document = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()) : QJsonDocument();
    if (document.isArray()) {
        const auto entries = document.array();
        for (const auto &value : entries) {
            const auto object = value.toObject();
            const QGeoCoordinate coordinate(object.value(QStringLiteral("latitude")).toDouble(91),
                                            object.value(QStringLiteral("longitude")).toDouble(181));
            const auto lastAccessed = object.value(QStringLiteral("lastAccessed")).toInteger();
            const auto frequency = object.value(QStringLiteral("frequency")).toArray();
            const auto title = object.value(QStringLiteral("title")).toString();
            if (!coordinate.isValid() || title.isEmpty() || lastAccessed <= 0 ||
                frequency.size() != qsizetype(intervals.size()))
                break;
            if (!std::all_of(frequency.begin(), frequency.end(), [](const QJsonValue &value) {
                    return value.isDouble() && std::isfinite(value.toDouble()) && value.toDouble() >= 0;
                }))
                break;

            Entry entry{title, object.value(QStringLiteral("detail")).toString(),
                        {coordinate.longitude(), coordinate.latitude()}, lastAccessed};
            entry.backupMetadata = object.value(QStringLiteral("backupMetadata")).toObject();
            for (size_t i = 0; i < intervals.size(); ++i)
                entry.frequency[i] = frequency.at(i).toDouble();
            m_entries.append(std::move(entry));
        }
        if (m_entries.size() == entries.size()) {
            sort(m_entries, QDateTime::currentMSecsSinceEpoch());
            return;
        }
    }
    m_entries.clear();
    m_loadFailed = true;
    fail(tr("Could not read search history."));
}

int SearchHistory::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

QVariant SearchHistory::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    const auto &entry = m_entries.at(index.row());
    switch (role) {
    case Title: return entry.title;
    case Detail: return entry.detail;
    case Location: return entry.location;
    case CanEnterAddress: return false;
    case RequiresSource: return requiresSource(entry.backupMetadata);
    case TrackFile: return trackFile(entry.backupMetadata);
    default: return {};
    }
}

QHash<int, QByteArray> SearchHistory::roleNames() const
{
    return {{Title, "placeTitle"}, {Detail, "placeDetail"}, {Location, "placeLocation"},
            {CanEnterAddress, "canEnterAddress"}, {RequiresSource, "historyRequiresSource"},
            {TrackFile, "historyTrackFile"}};
}

void SearchHistory::setEnabled(bool enabled)
{
    if (QThread::currentThread() != thread())
        return;
    if (m_enabled == enabled)
        return;
    if (m_settings)
        m_settings->setValue(enabledKey(m_source), enabled);
    m_enabled = enabled;
    emit enabledChanged();
}

bool SearchHistory::record(const QString &title, const QString &detail, const QPointF &location)
{
    if (QThread::currentThread() != thread())
        return false;
    if (!m_enabled)
        return true;
    if (title.isEmpty() || !QGeoCoordinate(location.y(), location.x()).isValid())
        return false;
    auto entries = m_entries;
    const auto identity = historyDescription(QStringLiteral("location#") + title, location);
    const auto found = std::find_if(entries.begin(), entries.end(), [&](const Entry &entry) {
        const auto description = entry.backupMetadata.contains("pointDescription")
            ? entry.backupMetadata.value("pointDescription").toString()
            : QStringLiteral("location#") + entry.title;
        return historyDescription(description, entry.location) == identity;
    });
    Entry entry{title, detail, location};
    if (found != entries.end()) {
        entry = *found;
        if (!detail.isEmpty()) {
            entry.detail = detail;
            if (!entry.backupMetadata.isEmpty())
                entry.backupMetadata.insert(QStringLiteral("address"), detail);
        }
        entries.erase(found);
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    entry.markAccessed(now);
    entries.prepend(std::move(entry));
    sort(entries, now);
    if (entries.size() > historyLimit)
        entries.resize(historyLimit);
    return save(std::move(entries));
}

bool SearchHistory::recordNavigationLocation(const QString &title, const QString &description,
                                             const QPointF &location)
{
    const auto identity = historyDescription(description, location);
    auto entries = m_entries;
    const auto found = std::find_if(entries.begin(), entries.end(), [&](const Entry &entry) {
        const auto serialized = entry.backupMetadata.contains("pointDescription")
            ? entry.backupMetadata.value("pointDescription").toString()
            : QStringLiteral("location#") + entry.title;
        return historyDescription(serialized, entry.location) == identity;
    });
    Entry entry{title, {}, location};
    if (found != entries.end()) {
        entry = *found;
        entries.erase(found);
    }
    entry.backupMetadata.insert(QStringLiteral("pointDescription"), description);
    const auto now = QDateTime::currentMSecsSinceEpoch();
    entry.markAccessed(now);
    entries.prepend(std::move(entry));
    sort(entries, now);
    if (entries.size() > historyLimit)
        entries.resize(historyLimit);
    return save(std::move(entries));
}

bool SearchHistory::recordNavigationAddress(const QString &title, const QPointF &location)
{
    if (m_source != Source::Navigation || QThread::currentThread() != thread())
        return false;
    if (!m_enabled)
        return true;
    if (title.isEmpty() || !QGeoCoordinate(location.y(), location.x()).isValid())
        return false;
    return recordNavigationLocation(title, QStringLiteral("address#") + title, location);
}

bool SearchHistory::recordUnnamedNavigationLocation(const QPointF &location)
{
    if (m_source != Source::Navigation || QThread::currentThread() != thread())
        return false;
    if (!m_enabled)
        return true;
    if (!QGeoCoordinate(location.y(), location.x()).isValid())
        return false;
    const auto title = QStringLiteral("%1, %2").arg(location.y(), 0, 'f', 5).arg(location.x(), 0, 'f', 5);
    return recordNavigationLocation(title, QStringLiteral("location#"), location);
}

bool SearchHistory::recordPoi(const QString &title, const QString &detail, const QPointF &location,
                              const QVariantMap &metadata)
{
    if (QThread::currentThread() != thread())
        return false;
    if (!m_enabled)
        return true;
    if (title.isEmpty() || !QGeoCoordinate(location.y(), location.x()).isValid())
        return false;
    auto entries = m_entries;
    const auto serialized = QStringLiteral("poi#") + title;
    const auto identity = historyDescription(serialized, location);
    const auto found = std::find_if(entries.begin(), entries.end(), [&](const Entry &entry) {
        return historyDescription(entry.backupMetadata.value(QStringLiteral("pointDescription")).toString(),
                                  entry.location) == identity;
    });
    Entry entry{title, detail, location};
    if (found != entries.end()) {
        entry = *found;
        if (entry.location != location) {
            entry.detail.clear();
            entry.backupMetadata = {};
        }
        entries.erase(found);
    }
    entry.location = location;
    if (!detail.isEmpty())
        entry.detail = detail;
    entry.backupMetadata.insert(QStringLiteral("pointDescription"), serialized);
    entry.backupMetadata.insert(QStringLiteral("objectType"), QStringLiteral("POI"));
    entry.backupMetadata.insert(QStringLiteral("displayName"), title);
    if (!detail.isEmpty()) {
        entry.backupMetadata.insert(QStringLiteral("typeName"), detail);
        entry.backupMetadata.insert(QStringLiteral("address"), detail);
    }
    for (const auto &key : {QStringLiteral("poiCategoryKey"), QStringLiteral("poiSubtypeKey"),
                            QStringLiteral("alternateName"), QStringLiteral("openingHours")}) {
        const auto value = metadata.value(key).toString();
        if (!value.isEmpty())
            entry.backupMetadata.insert(key, value);
    }
    bool validRawId = false;
    const auto rawId = metadata.value(QStringLiteral("osmId")).toString().toLongLong(&validRawId);
    if (validRawId && rawId > 0)
        entry.backupMetadata.insert(QStringLiteral("osmId"), QJsonValue(rawId));
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    entry.markAccessed(now);
    entries.prepend(std::move(entry));
    sort(entries, now);
    if (entries.size() > historyLimit)
        entries.resize(historyLimit);
    return save(std::move(entries));
}

bool SearchHistory::accessEntry(const QString &token)
{
    if (QThread::currentThread() != thread() || token.isEmpty())
        return false;
    if (!m_enabled)
        return true;
    auto entries = m_entries;
    const auto found = std::find_if(entries.begin(), entries.end(), [&](const Entry &entry) {
        return entry.token == token;
    });
    if (found == entries.end())
        return false;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    found->markAccessed(now);
    sort(entries, now);
    return save(std::move(entries));
}

QVariantList SearchHistory::matching(const QString &query) const
{
    return matchingWithNavigation(query, nullptr);
}

QVariantList SearchHistory::combinedHistory(SearchHistory *navigation) const
{
    return filteredHistory(navigation, {});
}

QVariantList SearchHistory::filteredHistory(SearchHistory *navigation, const QString &query) const
{
    struct Row {
        const Entry *entry;
        int index;
        bool navigation;
    };
    QList<Row> rows;
    const QString needle = query.trimmed();
    const auto append = [&rows, &needle](const SearchHistory *source, bool isNavigation) {
        if (!source || !source->m_enabled)
            return;
        for (int i = 0; i < source->m_entries.size(); ++i) {
            const auto &entry = source->m_entries.at(i);
            const auto description = historyDescription(
                entry.backupMetadata.value(QStringLiteral("pointDescription")).toString(), entry.location);
            if (needle.isEmpty() || entry.title.contains(needle, Qt::CaseInsensitive)
                || entry.detail.contains(needle, Qt::CaseInsensitive)
                || entry.backupMetadata.value(QStringLiteral("typeName")).toString()
                       .contains(needle, Qt::CaseInsensitive)
                || entry.backupMetadata.value(QStringLiteral("alternateName")).toString()
                       .contains(needle, Qt::CaseInsensitive)
                || description.typeName.contains(needle, Qt::CaseInsensitive))
                rows.append({&entry, i, isNavigation});
        }
    };
    append(this, false);
    if (navigation && navigation != this && navigation->m_source == Source::Navigation)
        append(navigation, true);
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        return a.entry->lastAccessed > b.entry->lastAccessed;
    });
    QVariantList result;
    const QDate today = QDate::currentDate();
    for (const auto &row : std::as_const(rows)) {
        const auto &entry = *row.entry;
        const QDate date = QDateTime::fromMSecsSinceEpoch(entry.lastAccessed).date();
        const qint64 days = date.daysTo(today);
        QString month = QLocale().standaloneMonthName(date.month());
        if (!month.isEmpty())
            month[0] = month.at(0).toUpper();
        const QString section = days == 0 ? tr("Today")
            : days == 1 ? tr("Yesterday")
            : days >= 2 && days <= 7 ? tr("Last week")
            : month + u' ' + QString::number(date.year());
        result.append(QVariantMap{{QStringLiteral("placeTitle"), entry.title},
                                  {QStringLiteral("placeDetail"), entry.detail},
                                  {QStringLiteral("historyAlternateName"), entry.backupMetadata.value(QStringLiteral("alternateName")).toString()},
                                  {QStringLiteral("placeLocation"), entry.location},
                                  {QStringLiteral("canEnterAddress"), false},
                                  {QStringLiteral("historyRequiresSource"), requiresSource(entry.backupMetadata)},
                                  {QStringLiteral("historyTrackFile"), trackFile(entry.backupMetadata)},
                                  {QStringLiteral("historyPoiCategoryKey"), entry.backupMetadata.value(QStringLiteral("poiCategoryKey")).toString()},
                                  {QStringLiteral("historyPoiSubtypeKey"), entry.backupMetadata.value(QStringLiteral("poiSubtypeKey")).toString()},
                                  {QStringLiteral("historyPoiDetails"), historyPoiDetails(entry.backupMetadata)},
                                  {QStringLiteral("historyResolvedAddress"), resolvesAddress(entry.backupMetadata, entry.title, entry.location)},
                                  {QStringLiteral("historyPointType"), entry.backupMetadata.contains(QStringLiteral("pointDescription"))
                                        ? historyDescription(entry.backupMetadata.value(QStringLiteral("pointDescription")).toString(), entry.location).type
                                        : QStringLiteral("location")},
                                  {QStringLiteral("historyAddressName"), historyDescription(entry.backupMetadata.value(QStringLiteral("pointDescription")).toString(), entry.location).name},
                                  {QStringLiteral("historyNavigation"), row.navigation},
                                  {QStringLiteral("historyEntryToken"), entry.token},
                                  {QStringLiteral("historySection"), section},
                                  {QStringLiteral("historySourceRow"), row.index}});
    }
    return result;
}

QVariantList SearchHistory::historyByDistance(SearchHistory *navigation, const QString &query,
                                              const QGeoCoordinate &origin, Tracks *tracks) const
{
    auto rows = filteredHistory(navigation, query);
    // Source-backed entries such as GPX files and POI filters need their real
    // source resolved; their stored point is not necessarily a real location.
    const auto distance = [&origin, tracks](const QVariantMap &fields) {
        if (!origin.isValid())
            return std::numeric_limits<double>::infinity();
        const auto point = fields.value(QStringLiteral("placeLocation")).toPointF();
        QGeoCoordinate coordinate(point.y(), point.x());
        if (fields.value(QStringLiteral("historyRequiresSource")).toBool()) {
            const auto file = fields.value(QStringLiteral("historyTrackFile")).toString();
            coordinate = tracks && !file.isEmpty() ? tracks->historyStartForFile(file) : QGeoCoordinate();
        }
        if (!coordinate.isValid())
            return std::numeric_limits<double>::infinity();
        return origin.distanceTo(coordinate);
    };
    struct LocatedRow { double meters; QVariantMap fields; };
    QList<LocatedRow> located;
    located.reserve(rows.size());
    for (const auto &row : std::as_const(rows)) {
        auto fields = row.toMap();
        fields[QStringLiteral("historySection")] = QString();
        located.append({distance(fields), std::move(fields)});
    }
    std::stable_sort(located.begin(), located.end(), [](const LocatedRow &a, const LocatedRow &b) {
        return a.meters < b.meters;
    });
    rows.clear();
    for (auto &row : located)
        rows.append(std::move(row.fields));
    return rows;
}

QVariantList SearchHistory::matchingWithNavigation(const QString &query, SearchHistory *navigation,
                                                  bool showAllForShortQuery) const
{
    QVariantList matches;
    static const QRegularExpression separators(QStringLiteral("[\\s,]+"));
    const auto words = query.split(separators, Qt::SkipEmptyParts);
    if (words.isEmpty())
        return matches;
    // SearchHistoryAPI uses the first unknown word and honors completed words.
    const bool wordComplete = words.size() > 1 || query.back().isSpace() || query.back() == u',';
    const OsmAnd::CollatorStringMatcher matcher(words.first(), wordComplete
        ? OsmAnd::StringMatcherMode::CHECK_EQUALS_FROM_SPACE
        : OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
    struct Match { const Entry *entry; bool navigation; double score; };
    QList<Match> entries;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto collect = [&](const SearchHistory &source, bool isNavigation) {
        if (!source.m_enabled)
            return;
        for (const auto &entry : source.m_entries) {
            // Android also tries the name with ASCII hyphens removed.
            if ((showAllForShortQuery && query.size() <= 1) || matcher.matches(entry.title)
                || (entry.title.contains(u'-') && matcher.matches(QString(entry.title).remove(u'-'))))
                entries.append({&entry, isNavigation, entry.rank(now)});
        }
    };
    collect(*this, false);
    if (navigation && navigation != this && navigation->m_source == Source::Navigation)
        collect(*navigation, true);
    std::stable_sort(entries.begin(), entries.end(), [](const Match &a, const Match &b) {
        return a.score > b.score;
    });
    for (const auto &match : std::as_const(entries)) {
        const auto &entry = *match.entry;
        matches.append(QVariantMap{{QStringLiteral("title"), entry.title},
                                       {QStringLiteral("detail"), entry.detail},
                                       {QStringLiteral("location"), entry.location},
                                       {QStringLiteral("historyNavigation"), match.navigation},
                                       {QStringLiteral("historyEntryToken"), entry.token},
                                       {QStringLiteral("historyPoiDetails"), historyPoiDetails(entry.backupMetadata)},
                                       {QStringLiteral("historyResolvedAddress"), resolvesAddress(entry.backupMetadata, entry.title, entry.location)},
                                       {QStringLiteral("historyPointType"), entry.backupMetadata.contains(QStringLiteral("pointDescription"))
                                            ? historyDescription(entry.backupMetadata.value(QStringLiteral("pointDescription")).toString(), entry.location).type
                                            : QStringLiteral("location")},
                                       {QStringLiteral("historyAddressName"), historyDescription(entry.backupMetadata.value(QStringLiteral("pointDescription")).toString(), entry.location).name},
                                       {QStringLiteral("requiresSource"), requiresSource(entry.backupMetadata)},
                                       {QStringLiteral("trackFile"), trackFile(entry.backupMetadata)}});
    }
    return matches;
}

bool SearchHistory::remove(int row)
{
    if (QThread::currentThread() != thread())
        return false;
    if (row < 0 || row >= m_entries.size())
        return false;
    auto entries = m_entries;
    entries.removeAt(row);
    return save(std::move(entries));
}

bool SearchHistory::removeSelected(const QVariantList &rows)
{
    if (QThread::currentThread() != thread())
        return false;
    if (rows.isEmpty())
        return false;
    QList<int> indices;
    for (const auto &value : rows) {
        bool ok = false;
        const int row = value.toInt(&ok);
        if (!ok || row < 0 || row >= m_entries.size() || indices.contains(row))
            return false;
        indices.append(row);
    }
    std::sort(indices.begin(), indices.end(), std::greater<int>());
    auto entries = m_entries;
    for (int row : indices)
        entries.removeAt(row);
    return save(std::move(entries));
}

bool SearchHistory::removeSelectedTokens(const QVariantList &tokens)
{
    if (QThread::currentThread() != thread() || tokens.isEmpty())
        return false;
    QList<int> indices;
    for (const auto &value : tokens) {
        const auto token = value.toString();
        if (token.isEmpty())
            return false;
        const auto found = std::find_if(m_entries.cbegin(), m_entries.cend(), [&](const Entry &entry) {
            return entry.token == token;
        });
        if (found == m_entries.cend())
            return false;
        const int index = int(std::distance(m_entries.cbegin(), found));
        if (indices.contains(index))
            return false;
        indices.append(index);
    }
    std::sort(indices.begin(), indices.end(), std::greater<int>());
    auto entries = m_entries;
    for (int index : indices)
        entries.removeAt(index);
    return save(std::move(entries));
}

bool SearchHistory::clear()
{
    if (QThread::currentThread() != thread())
        return false;
    return !m_loadFailed && (m_entries.isEmpty() || save({}));
}

QJsonArray SearchHistory::backupEntries() const
{
    QJsonArray items;
    for (const auto &entry : m_entries) {
        QStringList values;
        for (const auto value : entry.frequency)
            values.append(QString::number(value, 'g', 17));
        auto item = entry.backupMetadata;
        item.insert("latitude", entry.location.y());
        item.insert("longitude", entry.location.x());
        if (!item.contains("pointDescription"))
            item.insert("pointDescription", QStringLiteral("location#") + entry.title);
        if (entry.backupMetadata.isEmpty()) {
            item.insert("displayName", entry.title);
            item.insert("address", entry.detail);
        }
        item.insert("lastAccessedTime", entry.lastAccessed);
        item.insert("source", m_source == Source::Search ? QStringLiteral("SEARCH") : QStringLiteral("NAVIGATION"));
        item.insert("intervals", QStringLiteral("5,60,1440,7200,14400,43200"));
        item.insert("intervalValues", values.join(u','));
        items.append(item);
    }
    return items;
}

bool SearchHistory::importBackup(const QJsonArray &items, bool validateOnly)
{
    QList<Entry> entries;
    if (!planBackup(items, entries))
        return false;
    return validateOnly || save(std::move(entries));
}

bool SearchHistory::planBackup(const QJsonArray &items, QList<Entry> &entries) const
{
    if (QThread::currentThread() != thread())
        return false;
    if (m_loadFailed || items.size() > historyLimit)
        return false;
    entries = m_entries;
    for (const auto &value : items) {
        if (!value.isObject())
            return false;
        const auto object = value.toObject();
        if (object.contains("source") && !object.value("source").isString())
            return false;
        const auto source = object.value("source").toString();
        if (!source.isEmpty()) {
            // Android defaults unrecognized source names to SEARCH.
            const bool navigation = source.compare(QLatin1String("NAVIGATION"), Qt::CaseInsensitive) == 0;
            if (navigation != (m_source == Source::Navigation))
                return false;
        }
        const auto description = object.value("pointDescription").toString();
        const QGeoCoordinate coordinate(object.value("latitude").toDouble(91), object.value("longitude").toDouble(181));
        const auto time = object.value("lastAccessedTime").toInteger();
        if (!coordinate.isValid() || time <= 0)
            return false;
        const QPointF location(coordinate.longitude(), coordinate.latitude());
        const auto incomingDescription = historyDescription(description, location);
        auto title = object.value("displayName").toString();
        if (title.isEmpty())
            title = incomingDescription.name;
        if (title.isEmpty() && description.contains(u'#')) {
            if (incomingDescription.type == u"location") {
                title = QStringLiteral("%1, %2").arg(coordinate.latitude(), 0, 'f', 5)
                                                .arg(coordinate.longitude(), 0, 'f', 5);
            } else {
                title = incomingDescription.typeName.trimmed();
            }
        }
        if (title.isEmpty())
            return false;
        Entry entry{title, object.value("address").toString(), location, time};
        entry.backupMetadata = object;
        const auto keys = object.value("intervals").toString().split(u',');
        const auto values = object.value("intervalValues").toString().split(u',');
        if (object.value("intervals").toString().isEmpty() || object.value("intervalValues").toString().isEmpty()) {
            entry.frequency.fill(1);
        } else {
            if (keys.size() != qsizetype(intervals.size()) || values.size() != keys.size())
                return false;
            for (size_t i = 0; i < intervals.size(); ++i) {
                bool okKey = false, okValue = false;
                const int key = keys.at(i).toInt(&okKey);
                const double amount = values.at(i).toDouble(&okValue);
                if (!okKey || key != intervals[i] || !okValue || !std::isfinite(amount) || amount < 0)
                    return false;
                entry.frequency[i] = amount;
            }
        }
        const auto found = std::find_if(entries.begin(), entries.end(), [&](const Entry &old) {
            const auto oldDescription = old.backupMetadata.contains("pointDescription")
                ? old.backupMetadata.value("pointDescription").toString()
                : QStringLiteral("location#") + old.title;
            return historyDescription(oldDescription, old.location) == incomingDescription;
        });
        if (found == entries.end())
            entries.append(entry);
        else if (found->lastAccessed < entry.lastAccessed)
            *found = entry;
    }
    sort(entries, QDateTime::currentMSecsSinceEpoch());
    if (entries.size() > historyLimit)
        entries.resize(historyLimit);
    return true;
}

QByteArray SearchHistory::serialize(const QList<Entry> &entries)
{
    QJsonArray array;
    for (const auto &entry : std::as_const(entries)) {
        QJsonArray frequency;
        for (double usage : entry.frequency)
            frequency.append(usage);
        array.append(QJsonObject{
            {QStringLiteral("title"), entry.title},
            {QStringLiteral("detail"), entry.detail},
            {QStringLiteral("latitude"), entry.location.y()},
            {QStringLiteral("longitude"), entry.location.x()},
            {QStringLiteral("lastAccessed"), entry.lastAccessed},
            {QStringLiteral("frequency"), frequency},
            {QStringLiteral("backupMetadata"), entry.backupMetadata}
        });
    }
    return QJsonDocument(array).toJson();
}

bool SearchHistory::save(QList<Entry> entries)
{
    if (m_loadFailed || m_saving)
        return false;
    QScopedValueRollback saving(m_saving, true);
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath()))
        return fail(tr("Could not create the search history directory."));

    QSaveFile file(m_path);
    const auto data = serialize(entries);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return fail(tr("Could not save search history: %1").arg(file.errorString()));

    const bool sizeChanged = m_entries.size() != entries.size();
    beginResetModel();
    m_entries = std::move(entries);
    endResetModel();
    if (sizeChanged)
        emit countChanged();
    if (!m_error.isEmpty()) {
        m_error.clear();
        emit errorChanged();
    }
    return true;
}

bool SearchHistory::fail(const QString &error)
{
    if (m_error != error) {
        m_error = error;
        emit errorChanged();
    }
    return false;
}
