#include <OsmAndCore/QtExtensions.h>
#include "MapMarkerTest.h"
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
