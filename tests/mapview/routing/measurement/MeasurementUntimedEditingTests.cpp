#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "routing/measurement/MeasureRoute.h"

#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

using namespace MapViewTestSupport;

void MapViewTest::preservesMissingTimesWhenEditingMeasuredTrack()
{
    const QPointF start(24.159547, 56.92607);
    const QPointF finish(24.169659, 56.923128);
    const QList<QPointF> observed{start, {24.164, 56.925}, finish};
    OsmAnd::GpxDocument untimed;
    auto untimedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto untimedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const auto &coordinate : observed) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        untimedSegment->points.append(point);
    }
    untimedTrack->segments.append(untimedSegment);
    untimed.tracks.append(untimedTrack);
    // Editing a track without times must not invent timestamps in the GPX
    // written to disk, including for newly inserted points.
    MeasureRoute untimedEdited;
    QVERIFY(untimedEdited.load(untimed));
    QVERIFY(untimedEdited.movePoint(0, {observed.first().x() + 0.0001, observed.first().y()}));
    QVERIFY(untimedEdited.addAfter(0, {observed.first().x() + 0.0002, observed.first().y()}));
    QVERIFY(untimedEdited.undo());
    QVERIFY(untimedEdited.redo());
    const auto editedUntimedGpx = untimedEdited.toGpx();
    QVERIFY(editedUntimedGpx);
    QCOMPARE(editedUntimedGpx->tracks.first()->segments.first()->points.size(), observed.size() + 1);
    QTemporaryDir editedUntimedDirectory;
    QVERIFY(editedUntimedDirectory.isValid());
    const auto editedUntimedPath = editedUntimedDirectory.filePath(QStringLiteral("edited-untimed.gpx"));
    QVERIFY(editedUntimedGpx->saveTo(editedUntimedPath, QStringLiteral("OsmAndRouterV2")));
    QFile editedUntimedFile(editedUntimedPath);
    QVERIFY(editedUntimedFile.open(QIODevice::ReadOnly));
    QVERIFY(!editedUntimedFile.readAll().contains("<time>"));
    const auto editedUntimedReloaded = OsmAnd::GpxDocument::loadFrom(editedUntimedPath);
    QVERIFY(editedUntimedReloaded);
    const auto editedUntimedPoints = editedUntimedReloaded->tracks.first()->segments.first()->points;
    QCOMPARE(editedUntimedPoints.size(), observed.size() + 1);
    for (const auto &point : editedUntimedPoints)
        QVERIFY(!point->timestamp.isValid());
    for (const auto &point : untimedSegment->points)
        QVERIFY(!point->timestamp.isValid());
}

template<class Tap>
static void openMeasurementPanel(QQuickWindow *window, QObject *action, QPointingDevice *warningTouch, const Tap &tap)
{
    auto *menu = sceneItem(window->contentItem(), QStringLiteral("compactMapMenu"));
    QTRY_VERIFY(menu && menu->isVisible());
    QVERIFY(tap(warningTouch, menu));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QTRY_VERIFY(drawer->property("opened").toBool());
    const auto entry = [drawer, action] {
        return drawerActionItem(drawer->property("contentItem").value<QQuickItem *>(), action);
    };
    QTRY_VERIFY(entry());
    revealControl(entry());
    QTRY_VERIFY(entry() && QRect(QPoint(), window->size()).contains(sceneCenter(entry())));
    QVERIFY(tap(warningTouch, entry()));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(!drawer->property("visible").toBool());
    QTRY_VERIFY(window->property("measuring").toBool());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("measureRoutePanel"))
                && sceneItem(window->contentItem(), QStringLiteral("measureRoutePanel"))->isVisible());
}

static void verifyUntimedExport(MeasureRoute *measurement, const QVariantList &originalSegmentPaths,
                                const std::shared_ptr<OsmAnd::GpxDocument::Track> &untimedTrack,
                                const std::shared_ptr<OsmAnd::GpxDocument::TrkSegment> &untimedSegment)
{
    auto sourceProfile = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
    sourceProfile->name = QStringLiteral("profile");
    sourceProfile->value = QStringLiteral("source-profile");
    untimedSegment->points.first()->addExtension(sourceProfile);
    const auto plainGpx = measurement->toGpx();
    QVERIFY(plainGpx);
    QTemporaryDir plainDirectory;
    QVERIFY(plainDirectory.isValid());
    const auto plainPath = plainDirectory.filePath(QStringLiteral("plain-plain.gpx"));
    QVERIFY(plainGpx->saveTo(plainPath, QStringLiteral("OsmAndRouterV2")));
    QCOMPARE(untimedSegment->points.first()->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("source-profile"));
    const auto plainReloaded = OsmAnd::GpxDocument::loadFrom(plainPath);
    QVERIFY(plainReloaded);
    QCOMPARE(plainReloaded->tracks.first()->segments.size(), 2);
    MeasureRoute plainReopened;
    QVERIFY(plainReopened.load(*plainReloaded));
    QCOMPARE(plainReopened.paths(), originalSegmentPaths);
    const auto plainReexport = plainReopened.toGpx();
    QVERIFY(plainReexport);
    QCOMPARE(plainReexport->tracks.first()->segments.size(), 2);
    for (qsizetype s = 0; s < 2; ++s) {
        const auto original = untimedTrack->segments.at(s);
        const auto result = plainReexport->tracks.first()->segments.at(s);
        QCOMPARE(result->points.size(), original->points.size());
        for (qsizetype i = 0; i < original->points.size(); ++i) {
            QCOMPARE(result->points.at(i)->position.latitude, original->points.at(i)->position.latitude);
            QCOMPARE(result->points.at(i)->position.longitude, original->points.at(i)->position.longitude);
        }
    }
}

void MapViewTest::routesUntimedMeasuredSegmentsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TEST"))
        window->showMaximized();
    auto *map = window->findChild<MapView *>();
    auto *measurement = window->findChild<MeasureRoute *>();
    QVERIFY(map && measurement);
    const QPointF start(24.159547, 56.92607);
    const QPointF finish(24.169659, 56.923128);
    const QList<QPointF> observed{start, {24.164, 56.925}, finish};
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, (start + finish) / 2, 15);
    QTRY_VERIFY(map->mapAvailable());
    auto *action = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(action);
    const auto tap = [window](QPointingDevice *touch, QQuickItem *target) {
        return target && target->isEnabled() && CheckedTouch::tapControl(window, touch, target);
    };
    auto *warningTouch = QTest::createTouchDevice();
    openMeasurementPanel(window, action, warningTouch, tap);
    if (QTest::currentTestFailed())
        return;
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("measurementRouting") && item("measurementRouting")->isVisible());
    const auto makeSegment = [](const QList<QPointF> &coordinates) {
        auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
        for (const auto &coordinate : coordinates) {
            auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            point->position = {coordinate.y(), coordinate.x()};
            segment->points.append(point);
        }
        return segment;
    };
    OsmAnd::GpxDocument untimed;
    auto untimedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto untimedSegment = makeSegment(observed);
    untimedTrack->segments.append(untimedSegment);
    untimed.tracks.append(untimedTrack);
    QVERIFY(measurement->load(untimed));
    measurement->setSelectedIndex(1);
    QVERIFY(measurement->pointRoutingRestricted());
    QVERIFY(!measurement->approximationWarningNeeded());
    const auto untimedPoints = measurement->points();
    for (const auto scope : {MeasureRoute::BeforePoint, MeasureRoute::AfterPoint,
                             MeasureRoute::IncomingLeg, MeasureRoute::OutgoingLeg})
        QVERIFY(!measurement->setRoutingProfile(QStringLiteral("car"), scope));
    QCOMPARE(measurement->points(), untimedPoints);

    QVERIFY(tap(warningTouch, item("measurementRouting")));
    auto *untimedRouting = window->findChild<QObject *>(QStringLiteral("measurementRoutingDialog"));
    QVERIFY(untimedRouting);
    QTRY_VERIFY(untimedRouting->property("opened").toBool());
    auto *untimedScope = item("measurementRouteScope");
    QTRY_VERIFY(untimedScope && untimedScope->isVisible());
    QCOMPARE(untimedScope->property("count").toInt(), 2);
    QVERIFY(tap(warningTouch, untimedScope));
    auto *scopePopup = untimedScope->property("popup").value<QObject *>();
    QVERIFY(scopePopup);
    QTRY_VERIFY(scopePopup->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-measurement-untimed-routing-scopes.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!scopePopup->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!untimedRouting->property("opened").toBool());
    QVERIFY(measurement->setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    QVERIFY(!measurement->pointRoutingRestricted());
    QVERIFY(measurement->undo());
    QVERIFY(measurement->pointRoutingRestricted());

    auto secondUntimedSegment = makeSegment(observed);
    untimedTrack->segments.append(secondUntimedSegment);
    QVERIFY(measurement->load(untimed));
    const auto originalSegmentPaths = measurement->paths();
    QCOMPARE(originalSegmentPaths.size(), 2);
    verifyUntimedExport(measurement, originalSegmentPaths, untimedTrack, untimedSegment);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(measurement->setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 30000);
    QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
    const auto routedSegmentPaths = measurement->paths();
    QCOMPARE(routedSegmentPaths.size(), 2);
    QVERIFY(routedSegmentPaths != originalSegmentPaths);
    QVERIFY(measurement->undo());
    QCOMPARE(measurement->paths(), originalSegmentPaths);
    QVERIFY(measurement->redo());
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 30000);
    QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
    QCOMPARE(measurement->paths(), routedSegmentPaths);

}
