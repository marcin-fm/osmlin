#include <OsmAndCore/QtExtensions.h>

#include "mapview/routing/TrackTargetTest.h"
#include "mapview/search/SearchTestSupport.h"
#include "places/Favorites.h"
#include "routing/places/RoutePlaces.h"
#include "routing/RoutePlanner.h"
#include "search/MapSearch.h"
#include "settings/ApplicationProfiles.h"

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/ObfsCollection.h>
#include <QFileInfo>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

namespace {
struct PoiRouteFixture {
    explicit PoiRouteFixture(QTemporaryDir &directory)
        : settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat),
          favorites(directory.filePath(QStringLiteral("favorites.gpx"))),
          profiles(settings), places(settings, profiles, favorites)
    {
        planner->setSettings(settings);
        places.setPlanner(planner.get());
    }

    bool prepare(QTemporaryDir &directory)
    {
        QPointF location;
        return findPoi(directory, location) && followTrackPast(location);
    }

    bool findPoi(QTemporaryDir &directory, QPointF &location)
    {
        const auto file = searchMap(QStringLiteral("poi_biergarten"), directory);
        if (!file.isLocalFile())
            return false;
        auto collection = std::make_shared<OsmAnd::ObfsCollection>();
        collection->addFile(QFileInfo(file.toLocalFile()));
        search.setCenter({13.73815, 51.04933});
        search.setCollection(collection);
        search.setQuery(QStringLiteral("Biergarten"));
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&search, &MapSearch::busyChanged, &loop, [&] {
            if (!search.busy())
                loop.quit();
        });
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        if (search.busy()) {
            timer.start(15000);
            loop.exec();
        }
        if (search.busy())
            return false;
        const auto locationRole = search.roleNames().key("placeLocation");
        const auto suggestionRole = search.roleNames().key("categorySuggestion");
        for (int row = 0; row < search.rowCount(); ++row) {
            const auto index = search.index(row);
            if (!search.data(index, suggestionRole).toBool()
                && !search.data(index, locationRole).toPointF().isNull()) {
                location = search.data(index, locationRole).toPointF();
                break;
            }
        }
        return !location.isNull();
    }

    bool followTrackPast(const QPointF &location)
    {
        auto document = std::make_shared<OsmAnd::GpxDocument>();
        auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
        auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
        for (const auto point : {location - QPointF(0.001, 0), location + QPointF(0.001, 0)}) {
            auto waypoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            waypoint->position = {point.y(), point.x()};
            segment->points.append(waypoint);
        }
        track->segments.append(segment);
        document->tracks.append(track);
        if (!planner->followTrack({document}, {}))
            return false;
        QEventLoop routeLoop;
        QTimer routeTimer;
        routeTimer.setSingleShot(true);
        QObject::connect(planner.get(), &RoutePlanner::routeChanged, &routeLoop, [&] {
            if (planner->state() == RoutePlanner::Ready)
                routeLoop.quit();
        });
        QObject::connect(&routeTimer, &QTimer::timeout, &routeLoop, &QEventLoop::quit);
        if (planner->state() != RoutePlanner::Ready) {
            routeTimer.start(15000);
            routeLoop.exec();
        }
        if (planner->state() != RoutePlanner::Ready)
            return false;
        places.setSearch(&search);
        return true;
    }

    QSettings settings;
    Favorites favorites;
    ApplicationProfiles profiles;
    RoutePlaces places;
    std::unique_ptr<RoutePlanner> planner = std::make_unique<RoutePlanner>();
    MapSearch search;
};
}

void TrackTargetTest::dismissesPublishedRoutePoiSynchronously()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PoiRouteFixture fixture(directory);
    QVERIFY(fixture.prepare(directory));
    int dismissed = 0;
    qlonglong dismissedIndex = -1;
    connect(&fixture.places, &RoutePlaces::placesChanged, &fixture.places, [&] {
        if (!fixture.places.places().isEmpty() && !dismissed) {
            ++dismissed;
            dismissedIndex = fixture.places.places().first().toMap().value(QStringLiteral("poiIndex")).toLongLong();
            fixture.places.dismiss(0);
        }
    });
    fixture.places.setPoiFilter(QStringLiteral("sustenance"));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.places.poiBusy(), 15000);
    QCOMPARE(dismissed, 1);
    for (const auto &row : fixture.places.places())
        QVERIFY(row.toMap().value(QStringLiteral("poiIndex")).toLongLong() != dismissedIndex);
}

void TrackTargetTest::replacesRouteSearchDuringBusyNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PoiRouteFixture fixture(directory);
    QVERIFY(fixture.prepare(directory));
    int replacements = 0;
    connect(&fixture.places, &RoutePlaces::poiBusyChanged, &fixture.places, [&] {
        if (fixture.places.poiBusy() && !replacements) {
            ++replacements;
            fixture.places.setSearch(nullptr);
        }
    });
    fixture.places.setPoiFilter(QStringLiteral("sustenance"));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.places.poiBusy(), 15000);
    QCOMPARE(replacements, 1);
    QVERIFY(fixture.places.poiFilter().isEmpty());
    QVERIFY(fixture.places.places().isEmpty());
}

void TrackTargetTest::destroysRoutePlannerDuringBusyNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PoiRouteFixture fixture(directory);
    QVERIFY(fixture.prepare(directory));
    int destructions = 0;
    connect(&fixture.places, &RoutePlaces::poiBusyChanged, &fixture.places, [&] {
        if (fixture.places.poiBusy() && !destructions) {
            ++destructions;
            fixture.planner.reset();
        }
    });
    fixture.places.setPoiFilter(QStringLiteral("sustenance"));
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.places.poiBusy(), 15000);
    QCOMPARE(destructions, 1);
    QVERIFY(fixture.places.places().isEmpty());
}

void TrackTargetTest::requeriesRoutePoiDuringPublication()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PoiRouteFixture fixture(directory);
    QVERIFY(fixture.prepare(directory));
    int generations = 0;
    bool busyAfterReplacement = false;
    bool prematureIdle = false;
    connect(&fixture.places, &RoutePlaces::poiBusyChanged, &fixture.places, [&] {
        if (!fixture.places.poiBusy() && generations == 1)
            prematureIdle = true;
    });
    connect(&fixture.places, &RoutePlaces::placesChanged, &fixture.places, [&] {
        if (!fixture.places.places().isEmpty() && ++generations == 1) {
            fixture.places.setPoiRadius(200);
            busyAfterReplacement = fixture.places.poiBusy();
        }
    });
    fixture.places.setPoiFilter(QStringLiteral("sustenance"));
    QTRY_VERIFY_WITH_TIMEOUT(generations >= 2, 15000);
    QVERIFY(busyAfterReplacement);
    QVERIFY(!prematureIdle);
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.places.poiBusy(), 15000);
    QVERIFY(!fixture.places.places().isEmpty());
}
