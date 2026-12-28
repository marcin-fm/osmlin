#include <OsmAndCore/QtExtensions.h>
#include "MapMarkerTest.h"
#include "places/Favorites.h"
#include "places/MapMarkers.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

void MapMarkerTest::replaysFavoriteGroupRenameAfterMarkerWriteFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto group = QStringLiteral("River walks");
    const auto newGroup = QStringLiteral("Walks");
    const auto first = QStringLiteral("Bridge");
    const auto second = QStringLiteral("Harbor");
    const QPointF bridge(24.15, 56.93);

    // The favorite GPX commits the explicit group rename even if the marker
    // file cannot be replaced. Reopening must replay it without mistaking a
    // last-point move for a rename.
    const auto recoveryDir = directory.filePath(QStringLiteral("rename-recovery"));
    QVERIFY(QDir().mkpath(recoveryDir));
    const auto renameRecoveryFavoritesPath = directory.filePath(QStringLiteral("rename-recovery.gpx"));
    const auto renameRecoveryMarkersPath = recoveryDir + QStringLiteral("/markers.json");
    QList<MapMarkers::Marker> recoveryBefore;
    {
        Favorites source(renameRecoveryFavoritesPath);
        MapMarkers linked(renameRecoveryMarkersPath, &source);
        QVERIFY(source.add(first, group, bridge));
        QVERIFY(linked.setFavoriteGroupEnabled(group, true));
        QVERIFY(linked.add(QStringLiteral("Top"), {24.2, 56.9}));
        recoveryBefore = linked.activeMarkers();
        QVERIFY(QDir().rename(recoveryDir, recoveryDir + QStringLiteral("-saved")));
        QFile obstruction(recoveryDir);
        QVERIFY(obstruction.open(QIODevice::WriteOnly));
        obstruction.close();
        QVERIFY(source.editGroup(group, newGroup, QStringLiteral("#e6a530"), true, false));
        QVERIFY(!linked.error().isEmpty());
        QCOMPARE(linked.favoriteGroups(), QStringList{newGroup});
        QVERIFY(QFile::remove(recoveryDir));
        QVERIFY(QDir().rename(recoveryDir + QStringLiteral("-saved"), recoveryDir));
    }
    {
        Favorites source(renameRecoveryFavoritesPath);
        MapMarkers linked(renameRecoveryMarkersPath, &source);
        QCOMPARE(linked.favoriteGroups(), QStringList{newGroup});
        QCOMPARE(linked.activeMarkers().size(), 2);
        QCOMPARE(linked.activeMarkers().at(1).id, recoveryBefore.at(1).id);
        QCOMPARE(linked.activeMarkers().at(1).color, recoveryBefore.at(1).color);
        QVERIFY(source.add(second, newGroup, {24.17, 56.94}));
    }
    {
        Favorites source(renameRecoveryFavoritesPath);
        MapMarkers linked(renameRecoveryMarkersPath, &source);
        QCOMPARE(linked.favoriteGroups(), QStringList{newGroup});
        QCOMPARE(linked.activeMarkers().size(), 3);
    }
}

void MapMarkerTest::keepsRecreatedGroupUnlinkedAfterMarkerWriteFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto group = QStringLiteral("River walks");
    const auto first = QStringLiteral("Bridge");
    const auto second = QStringLiteral("Harbor");
    const QPointF bridge(24.15, 56.93);

    // A group deletion must also survive a rejected marker write, even if a
    // group with the same name is recreated before reopening.
    const auto deleteDir = directory.filePath(QStringLiteral("delete-recovery"));
    QVERIFY(QDir().mkpath(deleteDir));
    const auto deleteFavoritesPath = directory.filePath(QStringLiteral("delete-recovery.gpx"));
    const auto deleteMarkersPath = deleteDir + QStringLiteral("/markers.json");
    {
        Favorites source(deleteFavoritesPath);
        MapMarkers linked(deleteMarkersPath, &source);
        QVERIFY(source.add(first, group, bridge));
        QVERIFY(linked.setFavoriteGroupEnabled(group, true));
        QVERIFY(QDir().rename(deleteDir, deleteDir + QStringLiteral("-saved")));
        QFile obstruction(deleteDir);
        QVERIFY(obstruction.open(QIODevice::WriteOnly));
        obstruction.close();
        QVERIFY(source.removeGroup(group));
        QVERIFY(!linked.error().isEmpty());
        QVERIFY(source.add(second, group, {24.17, 56.94}));
        QVERIFY(linked.favoriteGroups().isEmpty());
        QVERIFY(QFile::remove(deleteDir));
        QVERIFY(QDir().rename(deleteDir + QStringLiteral("-saved"), deleteDir));
    }
    {
        Favorites source(deleteFavoritesPath);
        MapMarkers linked(deleteMarkersPath, &source);
        QVERIFY(linked.favoriteGroups().isEmpty());
        QVERIFY(linked.activeMarkers().isEmpty());
        QVERIFY(linked.setFavoriteGroupEnabled(group, true));
        QCOMPARE(linked.activeMarkers().size(), 1);
    }
}
