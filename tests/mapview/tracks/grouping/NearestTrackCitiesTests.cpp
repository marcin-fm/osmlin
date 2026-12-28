#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/tracks/library/TrackLibraryChangeTest.h"
#include "tracks/TrackList.h"
#include "tracks/grouping/NearestTrackCities.h"
#include "fixtures/MapDownloadFixtures.h"

#include <OsmAndCore/ObfsCollection.h>
#include <QAbstractItemModelTester>
#include <QPointer>
#include <QTemporaryDir>
#include <QtTest>

void TrackLibraryChangeTest::destroysNearestCityOwnerDuringNotification()
{
    const QGeoCoordinate coordinate(43.738, 7.419);
    for (const bool onCompletion : {true, false}) {
        auto context = std::make_unique<QObject>();
        auto collection = std::make_shared<OsmAnd::ObfsCollection>();
        std::unique_ptr<NearestTrackCities> owner;
        bool destroyOnChange = onCompletion;
        bool destroyed = false;
        bool completionReturned = false;
        owner = std::make_unique<NearestTrackCities>(
            context.get(), [coordinate] { return QSet<QGeoCoordinate>{coordinate}; }, [&] {
                if (destroyOnChange) {
                    owner.reset();
                    context.reset();
                    destroyed = true;
                } else {
                    // This callback does not pump events. The queued marker
                    // runs only after the watcher finished handler returns.
                    QMetaObject::invokeMethod(context.get(), [&] {
                        completionReturned = true;
                    }, Qt::QueuedConnection);
                }
            });
        owner->setMapCollection(collection);
        owner->request();
        if (!onCompletion) {
            QTRY_VERIFY(owner->contains(coordinate));
            QTRY_VERIFY(completionReturned);
            destroyOnChange = true;
            owner->setMapCollection({});
        }
        QTRY_VERIFY(destroyed);
    }
}

void TrackLibraryChangeTest::replacesNearestCityCollectionDuringClear()
{
    const QGeoCoordinate coordinate(43.738, 7.419);
    QObject context;
    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    auto replacement = std::make_shared<OsmAnd::ObfsCollection>();
    std::unique_ptr<NearestTrackCities> owner;
    bool reentered = false;
    bool replaceOnChange = false;
    owner = std::make_unique<NearestTrackCities>(
        &context, [coordinate] { return QSet<QGeoCoordinate>{coordinate}; }, [&] {
            if (replaceOnChange && !reentered) {
                reentered = true;
                owner->setMapCollection(replacement);
            }
        });
    owner->setMapCollection(collection);
    owner->request();
    QTRY_VERIFY(owner->contains(coordinate));
    replaceOnChange = true;
    owner->setMapCollection({});
    QVERIFY(reentered);
    QTRY_VERIFY(owner->contains(coordinate));
}

void MapViewTest::groupsTracksByNearestCity()
{
    // Outside the finished handler, destruction must not depend on deferred events.
    {
        QObject context;
        auto owner = std::make_unique<NearestTrackCities>(
            &context, [] { return QSet<QGeoCoordinate>{}; }, [] {});
        QPointer<QObject> watcher = owner->m_worker;
        owner.reset();
        QVERIFY(watcher.isNull());
    }
    const auto path = qEnvironmentVariable("OSMLIN_TEST_MONACO");
    if (path.isEmpty())
        QSKIP("Set OSMLIN_TEST_MONACO to a standard Monaco OBF.");
    using MapDownloadFixtures::writeFile;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    const auto nearby = directory.filePath("Near.gpx");
    const auto remote = directory.filePath("Far.gpx");
    const auto marker = directory.filePath("Marker.gpx");
    QVERIFY(writeFile(nearby, R"(<gpx><trk><trkseg><trkpt lat="43.738" lon="7.419"/>
        <trkpt lat="43.739" lon="7.420"/></trkseg></trk></gpx>)"));
    QVERIFY(writeFile(remote, R"(<gpx><trk><trkseg><trkpt lat="43.738" lon="5.419"/>
        <trkpt lat="43.739" lon="5.420"/></trkseg></trk></gpx>)"));
    QVERIFY(writeFile(marker, R"(<gpx><wpt lat="43.738" lon="7.419"><name>Marker</name></wpt></gpx>)"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(nearby)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(remote)));

    TrackList list;
    list.setTracks(&tracks);
    list.setSearching(true);
    list.setOrganization({{"type", "NEAREST_CITY"}});
    QAbstractItemModelTester tester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QCOMPARE(list.groups().size(), 1);
    QCOMPARE(list.groups().constFirst().toMap().value("key").toString(), QStringLiteral("-"));

    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(path);
    tracks.setMapCollection(collection);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(marker)));
    QTRY_COMPARE(list.groups().size(), 2);
    list.setGroup(QStringLiteral("Monaco"));
    QCOMPARE(list.fileNames(), QStringList{"Near.gpx"});
    list.setGroup(QStringLiteral("-"));
    auto unknown = list.fileNames();
    unknown.sort();
    QCOMPARE(unknown, (QStringList{"Far.gpx", "Marker.gpx"}));

    tracks.setMapCollection({});
    list.setGroup(QStringLiteral("Monaco"));
    QVERIFY(list.fileNames().isEmpty());
    list.setGroup({});
    QCOMPARE(list.groups().size(), 1);
    QCOMPARE(list.groups().constFirst().toMap().value("count").toInt(), 3);

    // Replacing an index while a query is in flight must not publish the old city.
    tracks.setMapCollection(collection);
    tracks.setMapCollection(std::make_shared<OsmAnd::ObfsCollection>());
    list.setGroup(QStringLiteral("Monaco"));
    QTest::qWait(100);
    QVERIFY(list.fileNames().isEmpty());
    tracks.setMapCollection(collection);
    QTRY_COMPARE(list.fileNames(), QStringList{"Near.gpx"});

    // Clearing the cache notifies synchronously. An observer can replace the
    // collection again before the outer setMapCollection returns.
    bool reentered = false;
    const auto connection = connect(&list, &TrackList::statisticsChanged, &list, [&] {
        if (!reentered) {
            reentered = true;
            tracks.setMapCollection(collection);
        }
    });
    tracks.setMapCollection({});
    QVERIFY(reentered);
    disconnect(connection);
    QTRY_COMPARE(list.fileNames(), QStringList{"Near.gpx"});

    // Destruction while a request is in flight must cancel and join it.
    {
        Tracks transient(directory.filePath("tracks"));
        TrackList transientList;
        transientList.setTracks(&transient);
        transientList.setOrganization({{"type", "NEAREST_CITY"}});
        transient.setMapCollection(collection);
    }

    // Both result publication and cache clearing synchronously notify views.
    // Destroy the library from each notification, including the watcher slot.
    for (const bool onCompletion : {true, false}) {
        QPointer<Tracks> library = new Tracks(directory.filePath("tracks"));
        TrackList view;
        view.setTracks(library);
        view.setSearching(true);
        view.setOrganization({{"type", "NEAREST_CITY"}});
        if (!onCompletion) {
            library->setMapCollection(collection);
            QTRY_COMPARE(view.groups().size(), 2);
        }
        bool destroyed = false;
        connect(&view, &TrackList::statisticsChanged, &view, [&] {
            if (library) {
                delete library.data();
                destroyed = true;
            }
        });
        if (onCompletion)
            library->setMapCollection(collection);
        else
            library->setMapCollection({});
        QTRY_VERIFY(destroyed);
        QVERIFY(library.isNull());
    }
}
