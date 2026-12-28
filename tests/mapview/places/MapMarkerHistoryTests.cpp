#include <OsmAndCore/QtExtensions.h>
#include "MapMarkerTest.h"
#include "WaypointGroupFixture.h"
#include "tracks/Tracks.h"
#include "places/Favorites.h"
#include "places/MapMarkers.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

using MapViewTestSupport::writeWaypointGroup;

void MapMarkerTest::favoriteHistoryCheckpoints()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("markers.json"));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    MapMarkers markers(path, &favorites);
    QVERIFY(favorites.add(QStringLiteral("Bridge"), QStringLiteral("Walks"), {24.15, 56.93}));
    QVERIFY(markers.setFavoriteGroupEnabled(QStringLiteral("Walks"), true));
    QStringList events;
    bool nestedResult = true;
    connect(&favorites, &Favorites::locationsChanged, &markers, [&] {
        events.append(QStringLiteral("favorite:%1:%2")
            .arg(favorites.markerPoints(QStringLiteral("Walks")).first().passed)
            .arg(markers.activeMarkers().size()));
        nestedResult = markers.moveActiveToHistory();
    });
    connect(&markers, &QAbstractItemModel::modelReset, &markers, [&] {
        events.append(QStringLiteral("reset:%1").arg(markers.activeMarkers().size()));
    });
    QVERIFY(markers.moveActiveToHistory());
    QVERIFY(!nestedResult);
    QCOMPARE(events, (QStringList{QStringLiteral("favorite:1:1"), QStringLiteral("reset:0")}));

    events.clear();
    bool obstructed = false;
    const auto connection = connect(&favorites, &Favorites::locationsChanged, &markers, [&] {
        if (!obstructed) {
            obstructed = true;
            QFile::remove(path);
            QDir().mkdir(path);
        }
    });
    QVERIFY(!markers.undoMoveToHistory());
    disconnect(connection);
    QCOMPARE(events, (QStringList{QStringLiteral("favorite:0:0"), QStringLiteral("favorite:1:0")}));
    QVERIFY(favorites.markerPoints(QStringLiteral("Walks")).first().passed);
    QVERIFY(!QFileInfo::exists(path + QStringLiteral(".history-journal")));
}

void MapMarkerTest::recoversFavoriteHistory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("markers.json"));
    const auto journalPath = path + QStringLiteral(".history-journal");
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(favorites.add(QStringLiteral("Bridge"), QStringLiteral("Walks"), {24.15, 56.93}));
    {
        MapMarkers markers(path, &favorites);
        QVERIFY(markers.setFavoriteGroupEnabled(QStringLiteral("Walks"), true));
    }
    const auto point = favorites.markerPoints(QStringLiteral("Walks")).first();
    const qint64 visited = 1700000000000;
    const QString transaction = QStringLiteral("favorite-recovery");
    const QJsonObject entry{{QStringLiteral("favorite"), true},
        {QStringLiteral("favoriteId"), point.id}, {QStringLiteral("group"), QStringLiteral("Walks")},
        {QStringLiteral("name"), point.name}, {QStringLiteral("longitude"), point.location.x()},
        {QStringLiteral("latitude"), point.location.y()}, {QStringLiteral("track"), QString()},
        {QStringLiteral("waypoint"), -1}, {QStringLiteral("before"), 0},
        {QStringLiteral("after"), visited}};
    const auto writeJournal = [&] {
        QFile journal(journalPath);
        if (!journal.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        const auto data = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
            {QStringLiteral("transaction"), transaction},
            {QStringLiteral("entries"), QJsonArray{entry}}}).toJson();
        return journal.write(data) == data.size();
    };
    QVERIFY(favorites.setMarkerVisitedAtById(point.id, visited));
    QVERIFY(writeJournal());
    {
        MapMarkers beforeCommit(path, &favorites);
        QVERIFY2(beforeCommit.error().isEmpty(), qPrintable(beforeCommit.error()));
    }
    QCOMPARE(favorites.markerPoints(QStringLiteral("Walks")).first().visitedAt, qint64(0));
    QFile store(path);
    QVERIFY(store.open(QIODevice::ReadOnly));
    auto root = QJsonDocument::fromJson(store.readAll()).object();
    store.close();
    root.insert(QStringLiteral("historyTransaction"), transaction);
    QVERIFY(store.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const auto data = QJsonDocument(root).toJson();
    QCOMPARE(store.write(data), data.size());
    store.close();
    QVERIFY(writeJournal());
    {
        MapMarkers afterCommit(path, &favorites);
        QVERIFY2(afterCommit.error().isEmpty(), qPrintable(afterCommit.error()));
    }
    QCOMPARE(favorites.markerPoints(QStringLiteral("Walks")).first().visitedAt, visited);
    QVERIFY(!QFileInfo::exists(journalPath));
    QVERIFY(favorites.setMarkerVisitedAtById(point.id, visited + 1000));
    QVERIFY(writeJournal());
    MapMarkers conflict(path, &favorites);
    QVERIFY(!conflict.error().isEmpty());
    QCOMPARE(favorites.markerPoints(QStringLiteral("Walks")).first().visitedAt, visited + 1000);
    QVERIFY(QFileInfo::exists(journalPath));
}

void MapMarkerTest::blocksWritesWithMalformedHistoryJournal()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = QStringLiteral("Trip.gpx");
    writeWaypointGroup(directory.filePath(file));
    if (QTest::currentTestFailed())
        return;
    const auto bulkPath = directory.filePath(QStringLiteral("bulk-markers.json"));
    Tracks tracks(directory.path());
    {
        MapMarkers markers(bulkPath, nullptr, &tracks);
        QVERIFY(markers.setWaypointCategories(file, {QStringLiteral("Walks"), QString()}));
        QVERIFY(markers.add(QStringLiteral("Standalone"), {24.2, 56.9}));
        QVERIFY(markers.moveActiveToHistory());
    }
    const auto journalPath = bulkPath + QStringLiteral(".history-journal");
    QFile badJournal(journalPath);
    QVERIFY(badJournal.open(QIODevice::WriteOnly));
    QCOMPARE(badJournal.write("{broken"), qint64(7));
    badJournal.close();
    MapMarkers invalid(bulkPath, nullptr, &tracks);
    QVERIFY(!invalid.error().isEmpty());
    QVERIFY(!invalid.add(QStringLiteral("Blocked"), {24, 56}));
    QVERIFY(QFileInfo::exists(journalPath));
    QVERIFY(badJournal.remove());
}

static void checkInterruptedMarkerCommit(const QTemporaryDir &directory, const QString &file,
                                         const QString &bulkPath, qsizetype activeCount)
{
    // Simulate process interruption after a source write, both before and
    // after the marker store's atomic commit.
    {
        const auto transaction = QStringLiteral("interrupted-transaction");
        const qint64 visited = 1700000000000;
        Tracks tracks(directory.path());
        const auto point = tracks.waypoints(0).first();
        const auto secondPoint = tracks.waypoints(0).last();
        const QJsonObject entry{{QStringLiteral("favorite"), false},
            {QStringLiteral("favoriteId"), QString()}, {QStringLiteral("group"), QString()},
            {QStringLiteral("name"), point.name}, {QStringLiteral("longitude"), point.location.x()},
            {QStringLiteral("latitude"), point.location.y()}, {QStringLiteral("track"), file},
            {QStringLiteral("waypoint"), point.index}, {QStringLiteral("before"), 0},
            {QStringLiteral("after"), visited}};
        auto secondEntry = entry;
        secondEntry.insert(QStringLiteral("name"), secondPoint.name);
        secondEntry.insert(QStringLiteral("longitude"), secondPoint.location.x());
        secondEntry.insert(QStringLiteral("latitude"), secondPoint.location.y());
        secondEntry.insert(QStringLiteral("waypoint"), secondPoint.index);
        const auto journalPath = bulkPath + QStringLiteral(".history-journal");
        const auto writeJournal = [&] {
            QFile journal(journalPath);
            if (!journal.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            const auto data = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                {QStringLiteral("transaction"), transaction},
                {QStringLiteral("entries"), QJsonArray{entry, secondEntry}}}).toJson();
            return journal.write(data) == data.size();
        };
        QVERIFY(tracks.setWaypointVisitedAt(0, point.index, visited));
        QVERIFY(writeJournal());
        MapMarkers recovered(bulkPath, nullptr, &tracks);
        QVERIFY2(recovered.error().isEmpty(), qPrintable(recovered.error()));
        QVERIFY(!tracks.waypoints(0).first().passed);
        QVERIFY(!QFileInfo::exists(journalPath));
        QCOMPARE(recovered.activeMarkers().size(), activeCount);

        QFile store(bulkPath);
        QVERIFY(store.open(QIODevice::ReadOnly));
        auto root = QJsonDocument::fromJson(store.readAll()).object();
        store.close();
        root.insert(QStringLiteral("historyTransaction"), transaction);
        QVERIFY(store.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const auto data = QJsonDocument(root).toJson();
        QCOMPARE(store.write(data), data.size());
        store.close();
        QVERIFY(writeJournal());
        MapMarkers committed(bulkPath, nullptr, &tracks);
        QVERIFY2(committed.error().isEmpty(), qPrintable(committed.error()));
        QCOMPARE(tracks.waypoints(0).first().visitedAt, visited);
        QCOMPARE(tracks.waypoints(0).last().visitedAt, visited);
        QVERIFY(!QFileInfo::exists(journalPath));
        // A conflicting external edit must not be overwritten on recovery.
        QVERIFY(tracks.setWaypointVisitedAt(0, point.index, visited + 1000));
        QVERIFY(tracks.setWaypointVisitedAt(0, secondPoint.index, 0));
        QVERIFY(writeJournal());
        MapMarkers conflict(bulkPath, nullptr, &tracks);
        QVERIFY(!conflict.error().isEmpty());
        QVERIFY(QFileInfo::exists(journalPath));
        QCOMPARE(tracks.waypoints(0).first().visitedAt, visited + 1000);
        QCOMPARE(tracks.waypoints(0).last().visitedAt, qint64(0));
        QVERIFY(!conflict.add(QStringLiteral("Blocked"), {24, 56}));
        QVERIFY(tracks.setWaypointVisitedAt(0, point.index, visited));
        MapMarkers retry(bulkPath, nullptr, &tracks);
        QVERIFY2(retry.error().isEmpty(), qPrintable(retry.error()));
        QVERIFY(!QFileInfo::exists(journalPath));
        QCOMPARE(tracks.waypoints(0).last().visitedAt, visited);
    }
    {
        Tracks tracks(directory.path());
        QVERIFY(tracks.setWaypointVisitedAt(0, tracks.waypoints(0).first().index, 0));
        QVERIFY(tracks.setWaypointVisitedAt(0, tracks.waypoints(0).last().index, 0));
    }
}

void MapMarkerTest::recoversWaypointHistoryAcrossMarkerCommit()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = QStringLiteral("Trip.gpx");
    writeWaypointGroup(directory.filePath(file));
    if (QTest::currentTestFailed())
        return;
    // Bulk history and undo include multiple GPX points and standalone
    // markers, preserving the original active order across restart.
    const auto bulkPath = directory.filePath(QStringLiteral("bulk-markers.json"));
    QList<MapMarkers::Marker> bulkBefore;
    {
        Tracks tracks(directory.path());
        MapMarkers bulk(bulkPath, nullptr, &tracks);
        QVERIFY(bulk.setWaypointCategories(file, {QStringLiteral("Walks"), QString()}));
        QVERIFY(bulk.add(QStringLiteral("Standalone"), {24.2, 56.9}));
        bulkBefore = bulk.activeMarkers();
        QCOMPARE(bulkBefore.size(), 3);
        QVERIFY(bulk.moveActiveToHistory());
        QVERIFY(tracks.waypoints(0).first().passed);
        QVERIFY(tracks.waypoints(0).last().passed);
    }
    {
        Tracks tracks(directory.path());
        const auto first = tracks.waypoints(0).first();
        const auto second = tracks.waypoints(0).last();
        const auto entry = [&](const Tracks::Waypoint &point) {
            return QJsonObject{{QStringLiteral("favorite"), false},
                {QStringLiteral("favoriteId"), QString()}, {QStringLiteral("group"), QString()},
                {QStringLiteral("name"), point.name}, {QStringLiteral("longitude"), point.location.x()},
                {QStringLiteral("latitude"), point.location.y()}, {QStringLiteral("track"), file},
                {QStringLiteral("waypoint"), point.index}, {QStringLiteral("before"), point.visitedAt},
                {QStringLiteral("after"), 0}};
        };
        QVERIFY(tracks.setWaypointVisitedAt(0, first.index, 0));
        QFile journal(bulkPath + QStringLiteral(".history-journal"));
        QVERIFY(journal.open(QIODevice::WriteOnly));
        const auto data = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
            {QStringLiteral("transaction"), QStringLiteral("interrupted-undo")},
            {QStringLiteral("entries"), QJsonArray{entry(first), entry(second)}}}).toJson();
        QCOMPARE(journal.write(data), data.size());
        journal.close();
        MapMarkers bulk(bulkPath, nullptr, &tracks);
        QVERIFY2(bulk.error().isEmpty(), qPrintable(bulk.error()));
        QCOMPARE(tracks.waypoints(0).first().visitedAt, first.visitedAt);
        QVERIFY(!QFileInfo::exists(journal.fileName()));
        QVERIFY(bulk.canUndoMoveToHistory());
        QVERIFY(bulk.undoMoveToHistory());
        MapMarkers undoReopened(bulkPath, nullptr, &tracks);
        QVERIFY(!undoReopened.canUndoMoveToHistory());
        QCOMPARE(undoReopened.activeMarkers(), bulk.activeMarkers());
        const auto active = bulk.activeMarkers();
        QCOMPARE(active.size(), bulkBefore.size());
        for (qsizetype i = 0; i < active.size(); ++i) {
            auto expected = bulkBefore.at(i);
            if (!expected.trackFile.isEmpty()) {
                constexpr double gpxPrecision = 1e7;
                expected.location = {std::round(expected.location.x() * gpxPrecision) / gpxPrecision,
                                     std::round(expected.location.y() * gpxPrecision) / gpxPrecision};
            }
            QCOMPARE(active.at(i), expected);
        }
        QVERIFY(!tracks.waypoints(0).first().passed);
        QVERIFY(!tracks.waypoints(0).last().passed);
    }
    checkInterruptedMarkerCommit(directory, file, bulkPath, bulkBefore.size());
}
