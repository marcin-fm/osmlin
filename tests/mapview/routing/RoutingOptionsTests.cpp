#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "routing/native/NativeRouter.h"
#include "routing/native/NativeRouteData.h"
#include <QTranslator>
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"

#include <OsmAndCore/GpxDocument.h>

#include <QDir>
#include <QLocale>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

using namespace MapViewTestSupport;

namespace {
QQuickItem *positionRoutingOption(QQuickWindow *window, const RoutePlanner *planner, const QString &id)
{
    auto *page = sceneItem(window->contentItem(), QStringLiteral("routeOptionsPage"));
    auto *list = page ? page->property("flickable").value<QQuickItem *>() : nullptr;
    if (!list)
        return nullptr;
    const auto options = planner->routingOptions();
    const auto match = std::find_if(options.begin(), options.end(), [&id](const QVariant &option) {
        return option.toMap().value(QStringLiteral("id")).toString() == id;
    });
    if (match == options.end())
        return nullptr;
    const auto index = static_cast<int>(std::distance(options.begin(), match));
    if (!QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, 2)))
        return nullptr;
    return list;
}
}

template<typename Find>
static void selectNoTransfers(QQuickWindow *window, QPointingDevice *touch, const Find &item)
{
    QTRY_VERIFY(item("routingChoice-max_num_changes"));
    QQuickItem *combo = item("routingChoice-max_num_changes");
    QCOMPARE(combo->property("currentText").toString(), QStringLiteral("2"));
    auto *popup = combo->property("popup").value<QObject *>();
    QVERIFY(popup);
    QVERIFY(CheckedTouch::tapControl(window, touch, combo));
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    const auto first = [&] { return sceneItem(choices, QStringLiteral("routingChoiceValue-0.0")); };
    QTRY_VERIFY(first() && first()->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, first()));
}

static void checkReopenedNumericChoices(QSettings &settings, const QString &key)
{
    const auto selection = [](const RoutePlanner &routing, const QString &id) {
        for (const auto &entry : routing.routingOptions()) {
            const auto row = entry.toMap();
            if (row.value(QStringLiteral("id")) != id)
                continue;
            const auto choices = row.value(QStringLiteral("choices")).toList();
            const auto index = row.value(QStringLiteral("current")).toInt();
            return choices.value(index).toMap().value(QStringLiteral("id")).toString();
        }
        return QString();
    };
    RoutePlanner restored;
    restored.setSettings(settings);
    const auto transfers = QStringLiteral("max_num_changes");
    restored.setProfile(RouteProvider::transitProfile);
    QCOMPARE(selection(restored, transfers), QStringLiteral("0.0"));
    restored.setRoutingChoice(transfers, QStringLiteral("4.0"));
    QCOMPARE(selection(restored, transfers), QStringLiteral("0.0"));
    restored.setProfile(QStringLiteral("truck"));
    const auto axleLoad = QStringLiteral("maxaxleload");
    QCOMPARE(selection(restored, axleLoad), QStringLiteral("0.0"));
    QVERIFY(selection(restored, transfers).isEmpty());
    restored.setRoutingChoice(axleLoad, QStringLiteral("7.5"));
    QCOMPARE(selection(restored, axleLoad), QStringLiteral("7.5"));
    settings.setValue(key, QStringLiteral("invalid"));
    restored.setSettings(settings);
    restored.setProfile(RouteProvider::transitProfile);
    QCOMPARE(selection(restored, transfers), QStringLiteral("2.0"));
    restored.setRoutingChoice(transfers, QStringLiteral("2.0"));
    QVERIFY(!settings.contains(key));
}

void MapViewTest::editsNumericRoutingChoicesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(RouteProvider::transitProfile, true));
    profiles.setActive(RouteProvider::transitProfile);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, {24.16, 56.93}, 14);
    QTRY_VERIFY(map->mapAvailable());
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->setProfile(RouteProvider::transitProfile);
    planner->begin();

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("profilesAction")), "trigger"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("profileTransitRoutingOptions") && item("profileTransitRoutingOptions")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("profileTransitRoutingOptions")));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    selectNoTransfers(window, touch, item);
    if (QTest::currentTestFailed())
        return;
    const auto key = QStringLiteral("routing/numericChoices/public_transport/max_num_changes");
    QTRY_COMPARE(settings.value(key).toString(), QStringLiteral("0.0"));
    QTRY_VERIFY(item("routingChoice-max_num_changes"));
    QCOMPARE(item("routingChoice-max_num_changes")->property("currentText").toString(), QStringLiteral("0"));
    saveScreenshot(window, QStringLiteral("phone-transit-routing-options.png"));

    checkReopenedNumericChoices(settings, key);
}

static void verifyTrackRejectsTransit(QSettings &settings, ApplicationProfiles &profiles)
{
    RoutePlanner trackPlanner;
    trackPlanner.setSettings(settings);
    trackPlanner.setApplicationProfiles(&profiles);
    trackPlanner.setSelectedApplicationProfile(QStringLiteral("public_transport"));
    // Use the actual transit router regardless of the application profile ID.
    trackPlanner.setProfile(RouteProvider::transitProfile);
    QCOMPARE(trackPlanner.profile(), RouteProvider::transitProfile);
    auto document = std::make_shared<OsmAnd::GpxDocument>();
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (double longitude : {0.0, 0.01}) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    QVERIFY(trackPlanner.followTrack({document}, {}));
    QCOMPARE(trackPlanner.profile(), QStringLiteral("pedestrian"));
    QCOMPARE(trackPlanner.selectedApplicationProfile(), QStringLiteral("pedestrian"));
    trackPlanner.setProfile(RouteProvider::transitProfile);
    QCOMPARE(trackPlanner.profile(), QStringLiteral("pedestrian"));
    QCOMPARE(trackPlanner.selectedApplicationProfile(), QStringLiteral("pedestrian"));
}

void MapViewTest::changesRoutingProfileWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(QStringLiteral("truck"), true));
    QVERIFY(profiles.setAvailable(QStringLiteral("motorcycle"), true));
    profiles.setActive(QStringLiteral("truck"));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *planner = map->routePlanner();
    QTRY_COMPARE(planner->profile(), QStringLiteral("truck"));
    const auto customCar = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Custom car"));
    QVERIFY(!customCar.isEmpty());
    const auto customCar2 = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Another car"));
    QVERIFY(!customCar2.isEmpty());
    QVERIFY(customCar != customCar2);
    planner->setSettings(settings);
    profiles.setActive(QStringLiteral("default"));
    planner->setSelectedApplicationProfile(customCar);
    QCOMPARE(planner->selectedApplicationProfile(), customCar);
    QCOMPARE(planner->profile(), QStringLiteral("car"));
    planner->setSelectedApplicationProfile(customCar2);
    QCOMPARE(planner->selectedApplicationProfile(), customCar2);
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    planner->setSelectedApplicationProfile(QStringLiteral("invalid-profile"));
    QCOMPARE(planner->selectedApplicationProfile(), customCar2);
    RoutePlanner restored;
    restored.setSettings(settings);
    restored.setApplicationProfiles(&profiles);
    QCOMPARE(restored.selectedApplicationProfile(), customCar2);
    QCOMPARE(restored.profile(), QStringLiteral("car"));
    restored.setProfile(QStringLiteral("truck"));
    QCOMPARE(restored.selectedApplicationProfile(), QStringLiteral("truck"));
    QCOMPARE(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString(), QStringLiteral("truck"));
    restored.setSelectedApplicationProfile(customCar2);
    restored.setProfile(QStringLiteral("car"));
    QCOMPARE(restored.selectedApplicationProfile(), customCar2);
    QSignalSpy selectionChanges(&restored, &RoutePlanner::selectedApplicationProfileChanged);
    QVERIFY(profiles.setAvailable(customCar, false));
    QCOMPARE(restored.selectedApplicationProfile(), customCar2);
    QCOMPARE(selectionChanges.size(), 0);
    QVERIFY(profiles.setAvailable(customCar, true));
    QCOMPARE(selectionChanges.size(), 0);
    profiles.setActive(QStringLiteral("truck"));
    QVERIFY(profiles.setAvailable(customCar2, false));
    QCOMPARE(restored.selectedApplicationProfile(), QStringLiteral("truck"));
    QCOMPARE(restored.profile(), QStringLiteral("truck"));
    QCOMPARE(selectionChanges.size(), 1);
    QCOMPARE(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString(), QStringLiteral("truck"));
    QVERIFY(profiles.setAvailable(customCar2, true));
    settings.remove(QStringLiteral("routing/selectedApplicationProfile"));
    RoutePlanner noSaved;
    noSaved.setSettings(settings);
    noSaved.setApplicationProfiles(&profiles);
    QCOMPARE(noSaved.selectedApplicationProfile(), QStringLiteral("truck"));
    profiles.setActive(QStringLiteral("default"));
    settings.remove(QStringLiteral("routing/selectedApplicationProfile"));
    RoutePlanner browseFallback;
    browseFallback.setSettings(settings);
    browseFallback.setApplicationProfiles(&profiles);
    QVERIFY(!browseFallback.selectedApplicationProfile().isEmpty());
    QCOMPARE(browseFallback.selectedApplicationProfile(),
             browseFallback.applicationRoutingProfiles().first().toMap().value(QStringLiteral("id")).toString());
    verifyTrackRejectsTransit(settings, profiles);
    if (QTest::currentTestFailed())
        return;
    profiles.setActive(QStringLiteral("truck"));
    auto routingRows = planner->applicationRoutingProfiles();
    const auto findRoute = [](const QVariantList &rows, const QString &id) {
        for (const auto &value : rows) {
            const auto row = value.toMap();
            if (row.value(QStringLiteral("id")).toString() == id)
                return row;
        }
        return QVariantMap{};
    };
    QCOMPARE(findRoute(routingRows, customCar).value(QStringLiteral("routingProfile")).toString(), QStringLiteral("car"));
    QCOMPARE(findRoute(routingRows, customCar2).value(QStringLiteral("routingProfile")).toString(), QStringLiteral("car"));
    QVERIFY(profiles.setAvailable(customCar, false));
    routingRows = planner->applicationRoutingProfiles();
    QVERIFY(findRoute(routingRows, customCar).isEmpty());
    QVERIFY(!findRoute(routingRows, customCar2).isEmpty());
    QVERIFY(findRoute(routingRows, QStringLiteral("default")).isEmpty());
    planner->begin();

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto touchAt = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    touchAt(sceneCenter(item("routeOptions")));
    continueToRouteOptions(window, touch);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("routeOptionsPage"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *optionsList = positionRoutingOption(window, planner, QStringLiteral("allow_private_for_truck"));
    QVERIFY(optionsList);
    QTRY_VERIFY(item("routingSwitch-allow_private_for_truck")
                && optionsList->contains(optionsList->mapFromScene(sceneCenter(item("routingSwitch-allow_private_for_truck")))));
    saveScreenshot(window, QStringLiteral("phone-truck-routing.png"));

    // Return to the map and switch to a different derived profile from the phone's selector.
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *back = window->findChild<QObject *>(QStringLiteral("closeRouteOptions"));
    QVERIFY(back);
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("routeProfile") && item("routeProfile")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    auto *selector = item("routeProfile");
    auto *popup = selector->property("popup").value<QObject *>();
    QVERIFY(popup);
    touchAt(sceneCenter(selector));
    QTRY_VERIFY(popup->property("visible").toBool());
    QVERIFY2(popup->property("width").toReal() >= 180,
             "Routing profile popup is too narrow for profile names");
    saveScreenshot(window, QStringLiteral("phone-route-profile-popup.png"));
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    auto *truckChoice = sceneItem(choices, QStringLiteral("routeProfile-truck"));
    QVERIFY(truckChoice);
    QVERIFY(truckChoice->property("highlighted").toBool());
    const auto motorcycle = [choices] {
        return sceneItem(choices, QStringLiteral("routeProfile-motorcycle"));
    };
    QTRY_VERIFY(motorcycle() && motorcycle()->isVisible());
    QVERIFY(!motorcycle()->property("highlighted").toBool());
    QVERIFY(!window->grabWindow().isNull());
    touchAt(sceneCenter(motorcycle()));
    QTRY_COMPARE(planner->profile(), QStringLiteral("motorcycle"));
    QVERIFY(planner->fastProfile());
    touchAt(sceneCenter(selector));
    QTRY_VERIFY(popup->property("visible").toBool());
    QTRY_VERIFY(motorcycle() && motorcycle()->property("highlighted").toBool());
    saveScreenshot(window, QStringLiteral("phone-route-profile-selected.png"));
}

void MapViewTest::appliesRoutingOptions_data()
{
    QTest::addColumn<QString>("mapName");
    QTest::addColumn<QPointF>("start");
    QTest::addColumn<QPointF>("end");
    QTest::addColumn<QString>("optionId");
    QTest::addColumn<QStringList>("included");
    QTest::addColumn<QStringList>("excluded");

    // OsmAnd's test_routing.json, cases 84 and 87.
    QTest::newRow("avoid toll roads") << QStringLiteral("Routing_test_84.obf")
        << QPointF(9.060545, 45.546784) << QPointF(9.072073, 45.524871) << QStringLiteral("avoid_toll")
        << QStringList{QStringLiteral("168717230"), QStringLiteral("168717229")}
        << QStringList{QStringLiteral("172431715"), QStringLiteral("422836062")};
    QTest::newRow("fuel-efficient way") << QStringLiteral("Routing_test_87_car_short_way_with_srtm.obf")
        << QPointF(6.328254, 45.628017) << QPointF(6.272303, 45.757845) << QStringLiteral("short_way")
        << QStringList{QStringLiteral("661016568")} << QStringList{QStringLiteral("180298830")};
}

static void compareBundles(const OsmAnd::GpxDocument::TrkSegment &a, const OsmAnd::GpxDocument::TrkSegment &b)
{
    for (qsizetype j = 0; j < a.points.size(); ++j) {
        const auto &x = a.points.at(j);
        const auto &y = b.points.at(j);
        QCOMPARE(x->position.latitude, y->position.latitude);
        QCOMPARE(x->position.longitude, y->position.longitude);
        QVERIFY(x->speed == y->speed || (qIsNaN(x->speed) && qIsNaN(y->speed)));
        QVERIFY(x->elevation == y->elevation || (qIsNaN(x->elevation) && qIsNaN(y->elevation)));
    }
    for (qsizetype j = 0; j < a.extensions.size(); ++j) {
        const auto &x = a.extensions.at(j);
        const auto &y = b.extensions.at(j);
        QCOMPARE(x->name, y->name);
        QCOMPARE(x->subextensions.size(), y->subextensions.size());
        for (qsizetype k = 0; k < x->subextensions.size(); ++k) {
            QCOMPARE(x->subextensions.at(k)->name, y->subextensions.at(k)->name);
            QCOMPARE(x->subextensions.at(k)->attributes, y->subextensions.at(k)->attributes);
        }
    }
    for (qsizetype j = 0; j < a.routeTypes.size(); ++j) {
        QCOMPARE(a.routeTypes.at(j)->tag, b.routeTypes.at(j)->tag);
        QCOMPARE(a.routeTypes.at(j)->value, b.routeTypes.at(j)->value);
    }
    for (qsizetype j = 0; j < a.routeSegments.size(); ++j) {
        const auto &x = a.routeSegments.at(j);
        const auto &y = b.routeSegments.at(j);
        QCOMPARE(x->id, y->id);
        QCOMPARE(x->length, y->length);
        QCOMPARE(x->startTrackPointIndex, y->startTrackPointIndex);
        QCOMPARE(x->segmentTime, y->segmentTime);
        QCOMPARE(x->speed, y->speed);
        QCOMPARE(x->turnType, y->turnType);
        QCOMPARE(x->skipTurn, y->skipTurn);
        QCOMPARE(x->turnLanes, y->turnLanes);
        QCOMPARE(x->turnAngle, y->turnAngle);
        QCOMPARE(x->types, y->types);
        QCOMPARE(x->pointTypes, y->pointTypes);
        QCOMPARE(x->names, y->names);
    }
}

static void checkOfflineWorker(const QUrl &fixture, const QPointF &start, const QPointF &end,
                               RouteProvider::Options options, const RouteProvider::Route &expected,
                               const QList<QPointF> &stops = {})
{
    options.progress = std::make_shared<RouteProvider::ApproximationProgress>();
    const auto actual = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"), stops, options);
    QVERIFY2(actual.error.isEmpty(), qPrintable(actual.error));
    QCOMPARE(actual.points, expected.points);
    QCOMPARE(actual.duration, expected.duration);
    QCOMPARE(actual.distance, expected.distance);
    QCOMPARE(actual.edgeTimes, expected.edgeTimes);
    QCOMPARE(actual.trafficLights, expected.trafficLights);
    QCOMPARE(actual.alarms, expected.alarms);
    QCOMPARE(actual.stopIndices, expected.stopIndices);
    QCOMPARE(actual.roads.size(), expected.roads.size());
    for (qsizetype i = 0; i < actual.roads.size(); ++i) {
        const auto &x = actual.roads.at(i);
        const auto &y = expected.roads.at(i);
        QCOMPARE(x.road.id, y.road.id);
        QCOMPARE(x.road.name, y.road.name);
        QCOMPARE(x.road.location, y.road.location);
        QCOMPARE(x.first, y.first);
        QCOMPARE(x.last, y.last);
        QCOMPARE(x.maximumSpeed, y.maximumSpeed);
        QCOMPARE(x.ref, y.ref);
    }
    QCOMPARE(actual.steps.size(), expected.steps.size());
    for (qsizetype i = 0; i < actual.steps.size(); ++i) {
        const auto &x = actual.steps.at(i).lanes;
        const auto &y = expected.steps.at(i).lanes;
        QCOMPARE(x.size(), y.size());
        for (qsizetype j = 0; j < x.size(); ++j) {
            QCOMPARE(x.at(j).turns, y.at(j).turns);
            QCOMPARE(x.at(j).recommended, y.at(j).recommended);
        }
        QCOMPARE(actual.steps.at(i).turn, expected.steps.at(i).turn);
        QCOMPARE(actual.steps.at(i).instruction, expected.steps.at(i).instruction);
    }
    QVERIFY(actual.gpx);
    QCOMPARE(actual.gpx->points.size(), expected.gpx->points.size());
    for (qsizetype i = 0; i < actual.gpx->points.size(); ++i) {
        const auto &x = actual.gpx->points.at(i);
        const auto &y = expected.gpx->points.at(i);
        QCOMPARE(x->position.latitude, y->position.latitude);
        QCOMPARE(x->position.longitude, y->position.longitude);
        QCOMPARE(x->name, y->name);
        QCOMPARE(x->description, y->description);
    }
    QCOMPARE(actual.gpx->tracks.size(), 1);
    const auto &segments = actual.gpx->tracks.first()->segments;
    const auto &original = expected.gpx->tracks.first()->segments;
    QCOMPARE(segments.size(), original.size());
    for (qsizetype i = 0; i < segments.size(); ++i) {
        QCOMPARE(segments.at(i)->points.size(), original.at(i)->points.size());
        QCOMPARE(segments.at(i)->routeSegments.size(), original.at(i)->routeSegments.size());
        QCOMPARE(segments.at(i)->routeTypes.size(), original.at(i)->routeTypes.size());
        QCOMPARE(segments.at(i)->extensions.size(), original.at(i)->extensions.size());
        compareBundles(*segments.at(i), *original.at(i));
    }
}

static void checkWorkerErrors()
{
    const auto failure = QObject::tr("Route calculation failed.");
    QCOMPARE(NativeRouter::calculationReply({}, false).error, failure);
    QCOMPARE(NativeRouter::calculationReply(QByteArray(2, 0), false).error, failure);
    QCOMPARE(NativeRouter::calculationReply({}, true).error,
             QCoreApplication::translate("RouteProvider", "Route calculation cancelled."));
    class Translation final : public QTranslator {
    public:
        bool isEmpty() const override { return false; }
        QString translate(const char *context, const char *text, const char *, int) const override
        {
            return qstrcmp(context, "RouteProvider") == 0 ? QStringLiteral("translated:") + QString::fromUtf8(text)
                                                         : QString();
        }
    } translation;
    QVERIFY(QCoreApplication::installTranslator(&translation));
    const auto local = RouteProvider::calculate({}, {}, {1, 1}, QStringLiteral("car"));
    RouteProvider::Options options;
    options.progress = std::make_shared<RouteProvider::ApproximationProgress>();
    const auto remote = RouteProvider::calculate({}, {}, {1, 1}, QStringLiteral("car"), {}, options);
    QCoreApplication::removeTranslator(&translation);
    QVERIFY(local.error.startsWith(QStringLiteral("translated:")));
    QCOMPARE(remote.error, local.error);
}

template<typename Track>
static void appendRoadIds(QStringList &roads, const Track &track)
{
    for (const auto &segment : track->segments)
        for (const auto &extension : segment->extensions)
            if (extension->name == QLatin1String("route"))
                for (const auto &entry : extension->subextensions)
                    roads.append(entry->attributes.value(QStringLiteral("id")));
}

static void checkOptionRoute(const QUrl &fixture, const QPointF &start, const QPointF &end,
                             const QString &optionId, const RouteProvider::Options &options,
                             const RouteProvider::Route &route, const QStringList &included,
                             const QStringList &excluded)
{
    checkOfflineWorker(fixture, start, end, options, route);
    if (optionId == QLatin1String("short_way")) {
        checkWorkerErrors();
        QVERIFY(route.points.size() > 2);
        const QList<QPointF> stops{route.points.at(route.points.size() / 2)};
        const auto stopped = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"), stops, options);
        QVERIFY2(stopped.error.isEmpty(), qPrintable(stopped.error));
        QVERIFY(!stopped.stopIndices.isEmpty());
        QVERIFY(stopped.gpx && stopped.gpx->points.size() == 2);
        checkOfflineWorker(fixture, start, end, options, stopped, stops);
    }
    if (QTest::currentTestFailed())
        return;
    QStringList roads;
    for (const auto &track : route.gpx->tracks)
        appendRoadIds(roads, track);
    for (const auto &road : included)
        QVERIFY2(roads.contains(road), qPrintable(road));
    for (const auto &road : excluded)
        QVERIFY2(!roads.contains(road), qPrintable(road));
}

void MapViewTest::appliesRoutingOptions()
{
    QFETCH(QString, mapName);
    QFETCH(QPointF, start);
    QFETCH(QPointF, end);
    QFETCH(QString, optionId);
    QFETCH(QStringList, included);
    QFETCH(QStringList, excluded);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    const auto fixture = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES)).filePath(mapName));
    RouteProvider::Options options;
    options.switches.insert(optionId, true);
    const auto route = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"), {}, options);
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QVERIFY(route.gpx);
    checkOptionRoute(fixture, start, end, optionId, options, route, included, excluded);
    if (QTest::currentTestFailed())
        return;
    // Case 84 checks correctness with avoidance enabled; this extract already avoids those roads by default.
    if (optionId != QLatin1String("short_way"))
        return;

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({fixture}, start, 14);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    const auto original = planner->points();

    auto *touch = QTest::createTouchDevice();
    auto *optionsButton = sceneItem(window->contentItem(), QStringLiteral("routeOptions"));
    QVERIFY(optionsButton);
    QVERIFY(CheckedTouch::tapControl(window, touch, optionsButton));
    continueToRouteOptions(window, touch);
    if (QTest::currentTestFailed())
        return;
    const auto item = [window, optionId] {
        return sceneItem(window->contentItem(), QStringLiteral("routingSwitch-") + optionId);
    };
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeOptionsPage")));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *optionsList = positionRoutingOption(window, planner, optionId);
    QVERIFY(optionsList);
    QTRY_VERIFY(item() && optionsList->contains(optionsList->mapFromScene(sceneCenter(item()))));
    QVERIFY(!item()->property("checked").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, item()));
    QCOMPARE(planner->state(), RoutePlanner::Calculating);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), route.points);
    QTRY_VERIFY(item() && item()->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-route-options.png"));

    RoutePlanner restored;
    restored.setSettings(settings);
    const auto option = [&restored](const QString &id) {
        for (const auto &entry : restored.routingOptions()) {
            const auto data = entry.toMap();
            if (data.value(QStringLiteral("id")) == id)
                return data.value(QStringLiteral("enabled"));
        }
        return QVariant();
    };
    QCOMPARE(option(optionId), QVariant(true));
    restored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(option(optionId), QVariant(false));
    const auto toll = QStringLiteral("avoid_toll");
    QVERIFY(!option(toll).isValid());
    restored.setRoutingSwitch(toll, false);
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/bicycle/avoid_toll")));
    restored.setProfile(QStringLiteral("pedestrian"));
    const auto elevation = QStringLiteral("height_obstacles");
    QCOMPARE(option(elevation), QVariant(true));
    restored.setRoutingSwitch(elevation, false);
    QCOMPARE(option(elevation), QVariant(false));
    QCOMPARE(settings.value(QStringLiteral("routing/switches/pedestrian/height_obstacles")), QVariant(false));
    restored.setRoutingSwitch(elevation, true);
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/pedestrian/height_obstacles")));
    restored.setProfile(QStringLiteral("car"));
    QCOMPARE(option(optionId), QVariant(true));

    optionsList = positionRoutingOption(window, planner, optionId);
    QVERIFY(optionsList);
    QTRY_VERIFY(item() && optionsList->contains(optionsList->mapFromScene(sceneCenter(item()))));
    QVERIFY(item()->property("checked").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, item()));
    QCOMPARE(planner->state(), RoutePlanner::Calculating);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), original);
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/car/short_way")));
    planner->startGuidance();
    planner->pauseGuidance();
    QVERIFY(planner->guidancePaused());
    const auto saved = settings.value(QStringLiteral("navigation/activeRoute"));
    QCOMPARE(planner->routingProvider(), QStringLiteral("offline"));
    planner->setRoutingProvider(QStringLiteral("osrm"));
    const auto originalMethod = planner->calculationMethod();
    const auto originalLimitations = planner->considerTemporaryLimitations();
    planner->setCalculationMethod(originalMethod == RoutePlanner::StandardOnly
                                  ? RoutePlanner::Automatic : RoutePlanner::StandardOnly);
    planner->setConsiderTemporaryLimitations(!originalLimitations);
    planner->setRoutingSwitch(optionId, true);
    planner->setRoutingChoice(QStringLiteral("driving_style"), QStringLiteral("driving_style_balance"));
    planner->setRoutingDimension(QStringLiteral("width"), 2.5);
    QVERIFY(planner->guidancePaused());
    QCOMPARE(planner->routingProvider(), QStringLiteral("offline"));
    QCOMPARE(planner->calculationMethod(), originalMethod);
    QCOMPARE(planner->considerTemporaryLimitations(), originalLimitations);
    QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), saved);
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/car/short_way")));
    QVERIFY(!item()->isEnabled());
    auto *providerControl = sceneItem(window->contentItem(), QStringLiteral("routingProvider"));
    QVERIFY(providerControl);
    QVERIFY(!providerControl->isEnabled());
    planner->stopGuidance();
    QTRY_VERIFY(item()->isEnabled());
    QTRY_VERIFY(providerControl->isEnabled());
}

void MapViewTest::appliesVehicleWidth_data()
{
    QTest::addColumn<double>("width");
    QTest::addColumn<QString>("included");
    QTest::addColumn<QString>("excluded");

    // OsmAnd's test_routing.json, cases 85 and 86.
    QTest::newRow("1.4 metres") << 1.4 << QStringLiteral("603901209") << QStringLiteral("1414134253");
    QTest::newRow("1.5 metres") << 1.5 << QStringLiteral("1414134253") << QStringLiteral("603901209");
}

void MapViewTest::appliesVehicleWidth()
{
    QFETCH(double, width);
    QFETCH(QString, included);
    QFETCH(QString, excluded);
    const auto map = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
        .filePath(QStringLiteral("Routing_test_85_86_bike_width.obf")));
    RouteProvider::Options options;
    options.dimensions.insert(QStringLiteral("width"), width);
    const auto route = RouteProvider::calculate({map}, {13.351945, 52.514825}, {13.354453, 52.516738},
                                                 QStringLiteral("bicycle"), {}, options);
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QVERIFY(route.gpx && !route.gpx->tracks.isEmpty());
    QStringList roads;
    appendRoadIds(roads, route.gpx->tracks.constFirst());
    QVERIFY2(roads.contains(included), qPrintable(roads.join(QLatin1Char(' '))));
    QVERIFY(!roads.contains(excluded));
}

static void verifyDefaultBicycleStyle(RoutePlanner *planner)
{
    const auto bicycleParameters = RouteProvider::availableParameters(QStringLiteral("bicycle"));
    const auto firstEnabledStyle = std::find_if(bicycleParameters.cbegin(), bicycleParameters.cend(),
        [](const RouteProvider::Parameter &parameter) {
            return parameter.group == QLatin1String("driving_style") && parameter.enabledByDefault;
        });
    QVERIFY(firstEnabledStyle != bicycleParameters.cend());
    const auto options = planner->routingOptions();
    const auto currentStyle = std::find_if(options.cbegin(), options.cend(), [](const QVariant &option) {
        return option.toMap().value(QStringLiteral("id")) == QLatin1String("driving_style");
    });
    QVERIFY(currentStyle != options.cend());
    const auto styleChoices = currentStyle->toMap().value(QStringLiteral("choices")).toList();
    bool hasIndex = false;
    const int currentIndex = currentStyle->toMap().value(QStringLiteral("current")).toInt(&hasIndex);
    QVERIFY(hasIndex);
    QVERIFY(currentIndex >= 0 && currentIndex < styleChoices.size());
    QCOMPARE(styleChoices.at(currentIndex).toMap().value(QStringLiteral("id")).toString(), firstEnabledStyle->id);
}

static void enterBicycleWidth(QQuickWindow *window, QPointingDevice *touch, RoutePlanner *planner)
{
    const auto dimension = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("routingDimension-width"));
    };
    auto *optionsList = positionRoutingOption(window, planner, QStringLiteral("width"));
    QVERIFY(optionsList);
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(dimension() && dimension()->isVisible() && optionsList->contains(
        dimension()->mapToItem(optionsList, dimension()->boundingRect().center())));
    QVERIFY(CheckedTouch::tapControl(window, touch, dimension()));
    const auto input = [window] { return sceneItem(window->contentItem(), QStringLiteral("routingDimensionInput")); };
    QTRY_VERIFY(input() && input()->hasActiveFocus());
    const QString value = QLocale().toString(1.5, 'f', 1);
    for (const auto digit : value)
        QTest::keyClick(window, digit.toLatin1());
    saveScreenshot(window, QStringLiteral("phone-bicycle-width.png"));
    QTest::keyClick(window, Qt::Key_Return);
}

void MapViewTest::editsBicycleRoutingPreferencesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    const auto fixture = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
        .filePath(QStringLiteral("Routing_test_85_86_bike_width.obf")));
    const QPointF start(13.351945, 52.514825);
    const QPointF end(13.354453, 52.516738);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({fixture}, start, 14);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->setProfile(QStringLiteral("bicycle"));
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    const auto original = planner->points();
    auto *touch = QTest::createTouchDevice();
    auto *optionsButton = sceneItem(window->contentItem(), QStringLiteral("routeOptions"));
    QVERIFY(optionsButton);
    QVERIFY(CheckedTouch::tapControl(window, touch, optionsButton));
    continueToRouteOptions(window, touch);
    if (QTest::currentTestFailed())
        return;
    const auto choice = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("routingChoice-driving_style"));
    };
    QTRY_VERIFY(choice() && choice()->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    verifyDefaultBicycleStyle(planner);
    if (QTest::currentTestFailed())
        return;
    const QString ridingStyle = QStringLiteral("routing/groups/bicycle/driving_style");
    QVERIFY(!settings.contains(ridingStyle));
    planner->setRoutingChoice(QStringLiteral("driving_style"), QStringLiteral("relief_smoothness_factor_hills"));
    QVERIFY(!settings.contains(ridingStyle));
    auto *currentChoice = choice();
    QVERIFY(currentChoice && currentChoice->isVisible());
    revealControl(currentChoice);
    QVERIFY(CheckedTouch::tapControl(window, touch, choice()));
    const auto popupVisible = [&choice] {
        auto *control = choice();
        auto *popup = control ? control->property("popup").value<QObject *>() : nullptr;
        return popup && popup->property("visible").toBool();
    };
    QTRY_VERIFY(popupVisible());
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(settings.value(ridingStyle).toString(), QStringLiteral("driving_style_speed"));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    planner->setRoutingChoice(QStringLiteral("driving_style"), QStringLiteral("driving_style_balance"));
    QVERIFY(!settings.contains(ridingStyle));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), original);

    enterBicycleWidth(window, touch, planner);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QVERIFY(planner->points() != original);
    const auto width = QStringLiteral("routing/dimensions/bicycle/width");
    QCOMPARE(settings.value(width).toDouble(), 1.5);
    planner->setRoutingDimension(QStringLiteral("width"), -1);
    QCOMPARE(settings.value(width).toDouble(), 1.5);

    RoutePlanner restored;
    restored.setSettings(settings);
    restored.setProfile(QStringLiteral("car"));
    restored.setRoutingDimension(QStringLiteral("width"), 2.5);
    QCOMPARE(settings.value(QStringLiteral("routing/dimensions/car/width")).toDouble(), 2.5);
    restored.setProfile(QStringLiteral("bicycle"));
    restored.setRoutingDimension(QStringLiteral("width"), 0);
    QVERIFY(!settings.contains(width));
}

namespace {
// The fixture's OSM way 43992440 retains its low bits in the routing index.
constexpr qint64 avoidedWayId = 2815516217;

bool matchesAvoidedWay(const RouteProvider::Route::RoadSpan &span)
{
    return span.road.id == avoidedWayId;
}

void identifyAvoidedWay(const RouteProvider::Route &baseline, QPointF &middle,
                        std::optional<RouteProvider::Road> &picked)
{
    const auto span = std::find_if(baseline.roads.cbegin(), baseline.roads.cend(), matchesAvoidedWay);
    QVERIFY(span != baseline.roads.cend());
    middle = (baseline.points.at(span->first) + baseline.points.at(span->first + 1)) / 2;
    picked = RouteProvider::roadOnRoute(baseline, middle, 5);
    QVERIFY(picked);
    QCOMPARE(picked->id, avoidedWayId);
    QVERIFY(!RouteProvider::roadOnRoute(baseline, QPointF(), 100));
}
}

void MapViewTest::managesAvoidedRoadWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath(QStringLiteral("routing.ini"));
    QSettings settings(settingsPath, QSettings::IniFormat);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    const auto car = QStringLiteral("car");
    const auto baseline = RouteProvider::calculate({fixture}, start, end, car);
    QVERIFY2(baseline.error.isEmpty(), qPrintable(baseline.error));
    QPointF middle;
    std::optional<RouteProvider::Road> picked;
    identifyAvoidedWay(baseline, middle, picked);
    if (QTest::currentTestFailed())
        return;

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({fixture}, middle, 18);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(QLineF(map->center(), middle).length() < 0.00001);
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), baseline.points);

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto point = sceneCenter(map);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTest::touchEvent(window, touch).release(0, point, window);
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(item("avoidRoadAtPlace") && item("avoidRoadAtPlace")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("avoidRoadAtPlace")));
    QTRY_COMPARE(planner->avoidedRoads().size(), 1);
    settings.sync();
    const auto stored = settings.value(QStringLiteral("routing/avoidedRoads/car")).toList();
    QCOMPARE(stored.size(), 1);
    QCOMPARE(stored.first().toMap().value(QStringLiteral("id")).toLongLong(), avoidedWayId);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    RouteProvider::Options options;
    options.avoidedRoads.append(*picked);
    const auto detour = RouteProvider::calculate({fixture}, start, end, car, {}, options);
    QVERIFY2(detour.error.isEmpty(), qPrintable(detour.error));
    QVERIFY(std::none_of(detour.roads.cbegin(), detour.roads.cend(), matchesAvoidedWay));
    QVERIFY(detour.points != baseline.points);
    QCOMPARE(planner->points(), detour.points);

    QSettings reopened(settingsPath, QSettings::IniFormat);
    RoutePlanner restored;
    restored.setSettings(reopened);
    QCOMPARE(restored.avoidedRoads(), planner->avoidedRoads());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.avoidedRoads().isEmpty());
    restored.setProfile(car);
    QCOMPARE(restored.avoidedRoads().size(), 1);

    QVERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("routeOptions")));
    continueToRouteOptions(window, touch);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("avoidedRoadsOption") && item("avoidedRoadsOption")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(CheckedTouch::tapControl(window, touch, item("avoidedRoadsOption")));
    QTRY_VERIFY(item("removeAvoidedRoad0") && item("removeAvoidedRoad0")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-avoided-roads.png"));
    planner->startGuidance();
    QVERIFY(planner->guiding());
    planner->pauseGuidance();
    QVERIFY(planner->guidancePaused());
    const auto savedRoute = settings.value(QStringLiteral("navigation/activeRoute"));
    const auto savedRoads = planner->avoidedRoads();
    QVERIFY(!planner->canAvoidRoad());
    QVERIFY(!item("removeAvoidedRoad0")->isEnabled());
    planner->avoidRoad(middle, 5);
    planner->removeAvoidedRoad(0);
    QCOMPARE(planner->avoidedRoads(), savedRoads);
    QCOMPARE(settings.value(QStringLiteral("routing/avoidedRoads/car")).toList(), stored);
    QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), savedRoute);
    QCOMPARE(planner->points(), detour.points);
    QVERIFY(planner->guidancePaused());
    planner->stopGuidance();
    QTRY_VERIFY(item("removeAvoidedRoad0")->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("removeAvoidedRoad0")));
    QTRY_VERIFY(planner->avoidedRoads().isEmpty());
    QCOMPARE(settings.value(QStringLiteral("routing/avoidedRoads/car")).toList(), QVariantList{});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), baseline.points);
}

void MapViewTest::findsNearbyRoadAndRejectsUncoveredPoint()
{
    RoutePlanner planner;
    planner.setMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
    QSignalSpy failure(&planner, &RoutePlanner::roadAvoidanceFailed);
    planner.avoidRoad(QPointF(), 32);
    QTRY_COMPARE(failure.size(), 1);
    QVERIFY(planner.avoidedRoads().isEmpty());
    planner.avoidRoad({24.159547, 56.92607}, 32);
    QTRY_COMPARE(planner.avoidedRoads().size(), 1);
    planner.avoidRoad({24.159547, 56.92607}, 32);
    QTRY_COMPARE(failure.size(), 2);
    QCOMPARE(planner.avoidedRoads().size(), 1);
}
