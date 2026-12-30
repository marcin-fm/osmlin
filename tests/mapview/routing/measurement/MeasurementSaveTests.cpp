#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "routing/measurement/MeasureRoute.h"
#include "tracks/Tracks.h"

#include <OsmAndCore/GpxDocument.h>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLineF>
#include <QQmlApplicationEngine>
#include <QQmlExpression>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace MapViewTestSupport;

namespace {
struct MeasurementWindow
{
    explicit MeasurementWindow(const QString &path) : tracks(path) {}

    void open()
    {
        window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                         {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
        QVERIFY(window);
        map = window->findChild<MapView *>();
        measurement = window->findChild<MeasureRoute *>();
        QVERIFY(map && measurement);
        map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 17);
        QTRY_VERIFY(map->mapAvailable());
        action = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    }

    Tracks tracks;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;
    MeasureRoute *measurement = nullptr;
    QObject *action = nullptr;
};
}

// Sample only the line interiors, away from pins and the measurement panel.
static int countOrange(QQuickWindow *window, MapView *map, const QImage &frame, const QPointF &center)
{
    const auto scene = map->mapToScene(center);
    const qreal sx = qreal(frame.width()) / window->width();
    const qreal sy = qreal(frame.height()) / window->height();
    const QRect area(QPoint(qRound((scene.x() - 12) * sx), qRound((scene.y() - 12) * sy)),
                     QPoint(qRound((scene.x() + 12) * sx), qRound((scene.y() + 12) * sy)));
    int count = 0;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x) {
            if (!frame.valid(x, y))
                continue;
            const auto pixel = frame.pixel(x, y);
            if (qAbs(qRed(pixel) - 220) < 10 && qAbs(qGreen(pixel) - 101) < 10
                && qAbs(qBlue(pixel) - 50) < 10)
                ++count;
        }
    return count;
}

void MapViewTest::rendersMeasurementGeometryUpdates()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MeasurementWindow scene(directory.path());
    scene.open();
    if (QTest::currentTestFailed())
        return;
    auto *window = scene.window;
    auto *map = scene.map;
    auto *measurement = scene.measurement;
    QQuickItem *panel = nullptr;
    QTRY_VERIFY((panel = sceneItem(window->contentItem(), QStringLiteral("measureRoutePanel")))
                && panel->isVisible());
    auto *summary = sceneItem(panel, QStringLiteral("measurementDistance"));
    QVERIFY(summary && summary->isVisible());
    QTRY_COMPARE(summary->property("text").toString(), QStringLiteral("0 m · 0 points"));

    const QPointF oldMidpoint(190, 220);
    const QPointF newMidpoint(190, 280);
    const auto baseline = window->grabWindow();
    QVERIFY(!baseline.isNull());
    QVERIFY(countOrange(window, map, baseline, oldMidpoint) < 10);
    QVERIFY(countOrange(window, map, baseline, newMidpoint) < 10);

    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, map, touch](const QPointF &point) {
        const auto scene = map->mapToScene(point).toPoint();
        QTest::touchEvent(window, touch).press(0, scene, window);
        QTest::touchEvent(window, touch).release(0, scene, window);
    };
    tap({100, 220});
    QTRY_COMPARE(measurement->points().size(), 1);
    QTRY_COMPARE(summary->property("text").toString(), QStringLiteral("0 m · 1 point"));
    tap({280, 220});
    QTRY_COMPARE(measurement->points().size(), 2);
    QTRY_VERIFY(summary->property("text").toString().endsWith(QStringLiteral(" · 2 points")));
    QTRY_VERIFY_WITH_TIMEOUT(countOrange(window, map, window->grabWindow(), oldMidpoint) >= 10, 15000);

    // Move the existing endpoint through the real renderer's screen projection.
    measurement->setSelectedIndex(1);
    QVERIFY(panel->setProperty("inputMode", QStringLiteral("move")));
    QSignalSpy picked(map, &MapView::measurementPointPicked);
    map->pickMeasurementPoint({280, 340});
    QTRY_COMPARE(picked.size(), 1);
    const auto moved = picked.first().first().toPointF();
    QCOMPARE(measurement->points().size(), 2);
    QCOMPARE(measurement->points().at(1).toPointF(), moved);
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        const auto frame = window->grabWindow();
        return !frame.isNull() && countOrange(window, map, frame, oldMidpoint) < 10
            && countOrange(window, map, frame, newMidpoint) >= 10;
    })(), 15000);

    QVERIFY(measurement->clear());
    QCOMPARE(measurement->points().size(), 0);
    QTRY_COMPARE(summary->property("text").toString(), QStringLiteral("0 m · 0 points"));
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        const auto frame = window->grabWindow();
        return !frame.isNull() && countOrange(window, map, frame, oldMidpoint) < 10
            && countOrange(window, map, frame, newMidpoint) < 10;
    })(), 15000);
}

template<typename Find, typename Tap>
static void drawExitDraft(QQuickWindow *window, MapView *map, MeasureRoute *measurement,
                          const Find &item, const Tap &tap)
{
    QTRY_VERIFY(item("measureRoutePanel") && item("measureRoutePanel")->isVisible());
    window->grabWindow();
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(measurement->points().size(), 1);
    tap(map->mapToScene({240, 295}).toPoint());
    QTRY_COMPARE(measurement->points().size(), 2);
}

void MapViewTest::exitsMeasuredRouteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MeasurementWindow scene(directory.path());
    scene.open();
    if (QTest::currentTestFailed())
        return;
    auto *window = scene.window;
    auto *map = scene.map;
    auto *measurement = scene.measurement;
    auto &tracks = scene.tracks;
    auto *action = scene.action;
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    drawExitDraft(window, map, measurement, item, tap);
    if (QTest::currentTestFailed())
        return;
    const auto draft = measurement->points();
    const auto closeDraft = [&] {
        tap(sceneCenter(item("closeMeasureRoute")));
    };
    closeDraft();
    auto *discard = window->findChild<QObject *>(QStringLiteral("discardMeasurementDialog"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("saveMeasurementDialog"));
    QVERIFY(discard && dialog);
    QTRY_VERIFY(discard->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-exit-draft-dark-sheet.png"));
    QVERIFY(item("cancelExitMeasurement"));
    tap(sceneCenter(item("cancelExitMeasurement")));
    QTRY_VERIFY(!discard->property("opened").toBool());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QCOMPARE(measurement->points(), draft);
    QVERIFY(measurement->modified() && item("measureRoutePanel")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-exit-draft-dark-cancel.png"));
    closeDraft();
    QTRY_VERIFY(discard->property("opened").toBool());
    QVERIFY(item("saveBeforeExitingMeasurement") && item("saveBeforeExitingMeasurement")->isEnabled());
    tap(sceneCenter(item("saveBeforeExitingMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-exit-draft-dark-save.png"));
    auto *name = item("measurementTrackName");
    QVERIFY(name);
    QVERIFY(CheckedTouch::tapControl(window, touch, name));
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_Slash);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(item("measurementSaveError")->isVisible());
    window->showNormal();
    window->resize(580, 258);
    QTRY_COMPARE(window->size(), QSize(580, 258));
    name->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_X);
    QTRY_COMPARE(name->property("text").toString(), QStringLiteral("x"));
    QTRY_VERIFY(!item("measurementSaveError")->isVisible());
    QQmlExpression expression(QQmlEngine::contextForObject(dialog), dialog,
                              QStringLiteral("standardButton(QQC.Dialog.Cancel)"));
    auto *cancel = expression.evaluate().value<QQuickItem *>();
    QVERIFY2(cancel, qPrintable(expression.error().toString()));
    QPointF cancelPoint;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(cancel, cancelPoint));
    tap(cancelPoint.toPoint());
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(measurement->points(), draft);
    QVERIFY(measurement->modified() && item("measureRoutePanel")->isVisible());
    QCOMPARE(tracks.rowCount(), 0);
    window->resize(390, 720);
    QTRY_COMPARE(window->size(), QSize(390, 720));
    QRectF lastBounds;
    int stableSamples = 0;
    QVERIFY(QTest::qWaitFor([&] {
        auto *control = item("closeMeasureRoute");
        if (!control || !control->isVisible() || !control->isEnabled()
            || !window->contentItem()->contains(sceneCenter(control))) {
            stableSamples = 0;
            return false;
        }
        const QRectF bounds(control->mapToScene(QPointF()), QSizeF(control->width(), control->height()));
        stableSamples = bounds == lastBounds ? stableSamples + 1 : 0;
        lastBounds = bounds;
        return stableSamples >= 4;
    }));
    closeDraft();
    QTRY_VERIFY(discard->property("opened").toBool());
    tap(sceneCenter(item("saveBeforeExitingMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(item("measurementTrackName")->setProperty("text", QStringLiteral("x")));
    window->resize(580, 258);
    QTRY_COMPARE(window->size(), QSize(580, 258));
    auto *scroll = item("measurementSaveScroll");
    QVERIFY(scroll);
    QTest::qWait(500);
    const QPoint start = scroll->mapToScene(QPointF(scroll->width() / 2, scroll->height() - 8)).toPoint();
    const QPoint end = scroll->mapToScene(QPointF(scroll->width() / 2, 8)).toPoint();
    QTest::touchEvent(window, touch).press(0, start, window);
    for (int step = 1; step <= 10; ++step) {
        QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 10, window);
        QTest::qWait(20);
    }
    QTest::touchEvent(window, touch).release(0, end, window);
    QPointF savePoint;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(item("confirmSaveMeasurement"), savePoint));
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(cancel, cancelPoint));
    const auto *saveButton = item("confirmSaveMeasurement");
    const QRectF saveRect(saveButton->mapToScene(QPointF()), QSizeF(saveButton->width(), saveButton->height()));
    const QRectF cancelRect(cancel->mapToScene(QPointF()), QSizeF(cancel->width(), cancel->height()));
    QVERIFY(!saveRect.intersects(cancelRect));
    QTest::qWait(500);
    tap(savePoint.toPoint());
    QTRY_COMPARE(tracks.rowCount(), 1);
    QTRY_VERIFY(!item("measureRoutePanel")->isVisible());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(tracks.name(0), QStringLiteral("x"));
    const auto savedDocument = OsmAnd::GpxDocument::loadFrom(
        QDir(directory.path()).filePath(QStringLiteral("x.gpx")));
    QVERIFY(savedDocument && savedDocument->tracks.size() == 1);
    QCOMPARE(savedDocument->tracks.first()->segments.size(), 1);
    QCOMPARE(savedDocument->tracks.first()->segments.first()->points.size(), draft.size());
    const auto savedPoints = savedDocument->tracks.first()->segments.first()->points;
    for (qsizetype i = 0; i < savedPoints.size(); ++i) {
        const auto position = savedPoints.at(i)->position;
        QVERIFY(QLineF(QPointF(position.longitude, position.latitude), draft.at(i).toPointF()).length() < 1e-7);
    }
    window->resize(390, 720);
    QTRY_COMPARE(window->size(), QSize(390, 720));
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-exit-draft-dark-saved.png"));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("measureRoutePanel")->isVisible());
    QVERIFY(measurement->append({24.1, 56.9}));
    closeDraft();
    QTRY_VERIFY(discard->property("opened").toBool());
    QVERIFY(!measurement->points().isEmpty() && measurement->modified());
    tap(sceneCenter(item("exitMeasurement")));
    QTRY_VERIFY(!item("measureRoutePanel")->isVisible());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(measurement->points().isEmpty() && !measurement->modified());
    saveScreenshot(window, QStringLiteral("phone-exit-draft-dark-discard.png"));
}

namespace {
using Gpx = OsmAnd::GpxDocument;
using SurveyPoints = decltype(Gpx::TrkSegment::points);

void checkMeasuredPoints(const SurveyPoints &saved, const QVariantList &points)
{
    QCOMPARE(saved.size(), points.size());
    for (qsizetype i = 0; i < saved.size(); ++i) {
        const auto position = saved.at(i)->position;
        const QPointF point(position.longitude, position.latitude);
        QVERIFY(QLineF(point, points.at(i).toPointF()).length() < 1e-7);
    }
}

void populateSurvey(Gpx &twoSegments, const SurveyPoints &saved)
{
    twoSegments.metadata = std::make_shared<Gpx::Metadata>();
    twoSegments.metadata->name = QStringLiteral("Survey name");
    twoSegments.metadata->description = QStringLiteral("Imported survey");
    const auto rootExtension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
    rootExtension->name = QStringLiteral("survey_source");
    rootExtension->value = QStringLiteral("field");
    twoSegments.addExtension(rootExtension);
    const auto landmark = std::make_shared<Gpx::WptPt>();
    landmark->position = {59.43, 24.74};
    landmark->name = QStringLiteral("Bench");
    landmark->type = QStringLiteral("Rest stops");
    twoSegments.points.append(landmark);
    const auto twoSegmentTrack = std::make_shared<Gpx::Track>();
    const auto first = std::make_shared<Gpx::TrkSegment>();
    first->points = saved;
    twoSegmentTrack->segments.append(first);
    const auto second = std::make_shared<Gpx::TrkSegment>();
    auto waypoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    waypoint->position = {59.43, 24.74};
    waypoint->timestamp = QDateTime::fromString(QStringLiteral("2026-03-04T10:11:12Z"), Qt::ISODate);
    waypoint->elevation = 88.4;
    const auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
    extension->name = QStringLiteral("colour_note");
    extension->value = QStringLiteral("Blue");
    waypoint->addExtension(extension);
    second->points.append(waypoint);
    twoSegmentTrack->segments.append(second);
    twoSegments.tracks.append(twoSegmentTrack);
}

void checkEditedSurvey(Tracks &tracks, const Gpx &source)
{
    const auto waypoint = source.tracks.first()->segments.last()->points.first();
    int splitRow = -1;
    for (int i = 0; i < tracks.rowCount(); ++i)
        if (tracks.name(i) == QStringLiteral("Two segments"))
            splitRow = i;
    QVERIFY(splitRow >= 0);
    const auto split = tracks.document(splitRow);
    QVERIFY(split);
    QCOMPARE(split->tracks.size(), 1);
    QCOMPARE(split->tracks.first()->segments.size(), 2);
    QCOMPARE(split->tracks.first()->segments.last()->points.size(), 1);
    const auto moved = split->tracks.first()->segments.last()->points.first();
    QCOMPARE(moved->position.longitude, 24.75);
    QCOMPARE(moved->position.latitude, 59.44);
    QCOMPARE(moved->timestamp, waypoint->timestamp);
    QCOMPARE(moved->elevation, 88.4);
    QCOMPARE(moved->getValues().value(QStringLiteral("colour_note")).toString(), QStringLiteral("Blue"));
    QCOMPARE(waypoint->position.longitude, 24.74);
    QVERIFY(split->metadata);
    QCOMPARE(split->metadata->name, QStringLiteral("Survey name"));
    QCOMPARE(split->metadata->description, QStringLiteral("Imported survey"));
    QCOMPARE(split->getValues().value(QStringLiteral("survey_source")).toString(), QStringLiteral("field"));
    QCOMPARE(split->points.size(), 1);
    QCOMPARE(split->points.first()->name, QStringLiteral("Bench"));
    QCOMPARE(split->points.first()->type, QStringLiteral("Rest stops"));
}
}

void MapViewTest::savesMeasuredRouteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MeasurementWindow scene(directory.path());
    scene.open();
    if (QTest::currentTestFailed())
        return;
    auto *window = scene.window;
    auto *map = scene.map;
    auto *measurement = scene.measurement;
    auto &tracks = scene.tracks;
    auto *action = scene.action;
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("measureRoutePanel") && item("measureRoutePanel")->isVisible());
    window->grabWindow();
    QSignalSpy picked(map, &MapView::measurementPointPicked);
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(measurement->points().size(), 1);
    QTRY_COMPARE(picked.size(), 1);
    const auto pickedLocation = picked.first().first().toPointF();
    QCOMPARE(measurement->points().first().toPointF(), pickedLocation);
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(picked.size(), 2);
    QCOMPARE(picked.last().first().toPointF(), pickedLocation);
    QCOMPARE(measurement->points().size(), 1);

    // Imported metadata participates in Android waypoint equality. A named
    // point at the same coordinate is not equal to a fresh map point.
    OsmAnd::GpxDocument imported;
    auto importedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto importedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    auto importedPoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    importedPoint->position = {pickedLocation.y(), pickedLocation.x()};
    importedPoint->name = QStringLiteral("Named");
    importedSegment->points.append(importedPoint);
    importedTrack->segments.append(importedSegment);
    imported.tracks.append(importedTrack);
    importedPoint->name = QString();
    QVERIFY(measurement->load(imported));
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(picked.size(), 3);
    QCOMPARE(picked.last().first().toPointF(), pickedLocation);
    QCOMPARE(measurement->points().size(), 1);
    importedPoint->name = QStringLiteral("Named");
    QVERIFY(measurement->load(imported));
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(picked.size(), 4);
    QCOMPARE(picked.last().first().toPointF(), pickedLocation);
    QTRY_COMPARE(measurement->points().size(), 2);
    auto *panel = item("measureRoutePanel");
    QVERIFY(panel);
    measurement->setSelectedIndex(1);
    QVERIFY(panel->setProperty("inputMode", QStringLiteral("after")));
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(picked.size(), 5);
    QCOMPARE(picked.last().first().toPointF(), pickedLocation);
    QCOMPARE(measurement->points().size(), 2);
    // Before the first point, Android's before-list is empty, so an
    // identical map point is allowed even though the next point is named.
    measurement->setSelectedIndex(0);
    QVERIFY(panel->setProperty("inputMode", QStringLiteral("before")));
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(picked.size(), 6);
    QCOMPARE(picked.last().first().toPointF(), pickedLocation);
    QTRY_COMPARE(measurement->points().size(), 3);
    saveScreenshot(window, QStringLiteral("phone-measure-map-duplicate.png"));
    QTRY_VERIFY(item("finishMeasurementInsertion") && item("finishMeasurementInsertion")->isVisible());
    tap(sceneCenter(item("finishMeasurementInsertion")));
    QTRY_VERIFY(!item("finishMeasurementInsertion")->isVisible());
    QVERIFY(measurement->clear());
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(measurement->points().size(), 1);
    tap(map->mapToScene({240, 295}).toPoint());
    QTRY_COMPARE(measurement->points().size(), 2);
    QVERIFY(measurement->distanceMeters() > 0);
    QVERIFY(item("undoMeasureRoute") && item("redoMeasureRoute"));
    tap(sceneCenter(item("undoMeasureRoute")));
    QTRY_COMPARE(measurement->points().size(), 1);
    tap(sceneCenter(item("redoMeasureRoute")));
    QTRY_COMPARE(measurement->points().size(), 2);
    QVERIFY(measurement->clear());
    QVERIFY(measurement->modified());
    tap(sceneCenter(item("closeMeasureRoute")));
    auto *discard = window->findChild<QObject *>(QStringLiteral("discardMeasurementDialog"));
    QVERIFY(discard);
    QTRY_VERIFY(discard->property("opened").toBool());
    QVERIFY(item("saveBeforeExitingMeasurement") && !item("saveBeforeExitingMeasurement")->isEnabled());
    QVERIFY(item("cancelExitMeasurement"));
    tap(sceneCenter(item("cancelExitMeasurement")));
    QTRY_VERIFY(!discard->property("opened").toBool());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QVERIFY(measurement->undo());
    QCOMPARE(measurement->points().size(), 2);
    QTRY_VERIFY(showsTrack(window->grabWindow(), qRgb(220, 101, 50)));
    saveScreenshot(window, QStringLiteral("phone-measure-route.png"));
    QVERIFY(item("saveMeasurement"));
    QVERIFY(item("approximateMeasurement"));
    tap(sceneCenter(item("approximateMeasurement")));
    const auto originalDraft = measurement->paths();
    auto *approximationDialog = window->findChild<QObject *>(QStringLiteral("measurementApproximationDialog"));
    QVERIFY(approximationDialog);
    QTRY_VERIFY(approximationDialog->property("opened").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 8000);
    QVERIFY(!measurement->approximationError().isEmpty());
    QVERIFY(!measurement->approximationPreview());
    QCOMPARE(measurement->paths(), originalDraft);
    tap(sceneCenter(item("cancelApproximation")));
    QTRY_VERIFY(!approximationDialog->property("opened").toBool());
    QTRY_VERIFY(!approximationDialog->property("visible").toBool());
    QCOMPARE(measurement->points().size(), 2);
    const auto baseSuggestion = tracks.suggestedRouteName();
    QVERIFY(!baseSuggestion.isEmpty());
    QFile nameCollision(QDir(directory.path()).filePath(baseSuggestion + QStringLiteral(".gpx")));
    QVERIFY(nameCollision.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    nameCollision.close();
    const auto uniqueSuggestion = tracks.suggestedRouteName();
    QVERIFY(uniqueSuggestion != baseSuggestion);
    tap(sceneCenter(item("saveMeasurement")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("saveMeasurementDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->grabWindow();
    QVERIFY(item("measurementTrackName") && item("confirmSaveMeasurement"));
    QCOMPARE(item("measurementTrackName")->property("text").toString(), uniqueSuggestion);
    saveScreenshot(window, QStringLiteral("phone-measure-new-save-name.png"));
    QVERIFY(nameCollision.remove());
    QVERIFY(item("measurementTrackName")->setProperty("text", QStringLiteral("Measured walk")));
    const auto points = measurement->points();
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_COMPARE(tracks.rowCount(), 1);
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(item("measureRoutePanel")->isVisible());
    QVERIFY(!measurement->modified());
    QCOMPARE(tracks.name(0), QStringLiteral("Measured walk"));
    QFile originalFile(QDir(directory.path()).filePath(QStringLiteral("Measured walk.gpx")));
    QVERIFY(originalFile.open(QIODevice::ReadOnly));
    const auto originalBytes = originalFile.readAll();
    QVERIFY(!originalBytes.isEmpty());
    originalFile.close();
    const auto document = tracks.document(0);
    QVERIFY(document && document->tracks.size() == 1);
    const auto track = document->tracks.first();
    QCOMPARE(track->segments.size(), 1);
    const auto saved = track->segments.first()->points;
    checkMeasuredPoints(saved, points);
    if (QTest::currentTestFailed())
        return;

    // Saving a copy keeps the editor open; a collision preserves the draft.
    QVERIFY(measurement->movePoint(0, {24.16, 56.93}));
    QVERIFY(measurement->modified());
    QVERIFY(measurement->undo());
    QVERIFY(!measurement->modified());
    QVERIFY(measurement->redo());
    QVERIFY(measurement->modified());
    tap(sceneCenter(item("saveMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(item("measurementTrackName")->setProperty("text", QStringLiteral("Measured walk")));
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_VERIFY(item("measurementSaveError") && item("measurementSaveError")->isVisible());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(measurement->modified());
    QVERIFY(originalFile.open(QIODevice::ReadOnly));
    QCOMPARE(originalFile.readAll(), originalBytes);
    originalFile.close();
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-exit-measurement.png"));
    QVERIFY(item("saveBeforeExitingMeasurement") && item("saveBeforeExitingMeasurement")->isEnabled());
    tap(sceneCenter(item("saveBeforeExitingMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QVERIFY(measurement->modified() && panel->isVisible());
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    tap(sceneCenter(item("saveBeforeExitingMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(item("measurementTrackName")->setProperty("text", QStringLiteral("Measured walk")));
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_VERIFY(item("measurementSaveError") && item("measurementSaveError")->isVisible());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(measurement->modified() && panel->isVisible());
    QVERIFY(item("measurementTrackName")->setProperty("text", QStringLiteral("Measured retry")));
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_COMPARE(tracks.rowCount(), 2);
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(!measurement->modified());
    QTRY_VERIFY(!panel->isVisible());
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(panel->isVisible());
    QVERIFY(measurement->append({24.1, 56.9}));
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    tap(sceneCenter(item("exitMeasurement")));
    QTRY_VERIFY(!panel->isVisible());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QCOMPARE(tracks.rowCount(), 2);

    auto *tracksAction = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    const auto openTrackEntry = [&] {
        if (!tracksAction || !QMetaObject::invokeMethod(tracksAction, "trigger"))
            return false;
        if (!QTest::qWaitFor([&] {
                const auto *page = item("tracksPage");
                return page && page->isVisible();
            }) || !layersReady(window))
            return false;
        QQuickItem *entry = nullptr;
        if (!QTest::qWaitFor([&] {
                auto *page = item("tracksPage");
                entry = page && page->isVisible() ? sceneItem(page, QStringLiteral("trackEntry")) : nullptr;
                return entry && entry->isVisible() && entry->isEnabled() && entry->height() > 0 && entry->width() > 40;
            }))
            return false;
        tap(entry->mapToScene({40, entry->height() / 2}).toPoint());
        return QTest::qWaitFor([&] {
            const auto *overview = item("trackOverviewPage");
            return overview && overview->isVisible();
        });
    };
    QVERIFY(openTrackEntry());
    const int importedRow = item("trackOverviewPage")->property("trackRow").toInt();
    const auto importedFileName = tracks.fileName(importedRow);
    QVERIFY(!importedFileName.isEmpty());
    const auto importedName = QFileInfo(importedFileName).completeBaseName();
    QFile importedFile(QDir(directory.path()).filePath(importedFileName));
    QVERIFY(importedFile.open(QIODevice::ReadOnly));
    const auto importedBytes = importedFile.readAll();
    QVERIFY(!importedBytes.isEmpty());
    importedFile.close();
    auto *edit = window->findChild<QObject *>(QStringLiteral("editTrackGeometryAction"));
    QVERIFY(edit && edit->property("enabled").toBool() && QMetaObject::invokeMethod(edit, "trigger"));
    QTRY_VERIFY(item("measureRoutePanel")->isVisible());
    QCOMPARE(measurement->points().size(), 2);
    QCOMPARE(measurement->paths().size(), 1);
    QVERIFY(!measurement->canUndo());
    QCOMPARE(measurement->sourceName(), importedName);
    QVERIFY(!measurement->modified());
    QVERIFY(layersReady(window));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("closeMeasureRoute")));
    QTRY_VERIFY(!item("measureRoutePanel")->isVisible());
    QVERIFY(!discard->property("opened").toBool());

    // Reopen the loaded track, edit it and undo back to the loaded state.
    QVERIFY(openTrackEntry());
    edit = window->findChild<QObject *>(QStringLiteral("editTrackGeometryAction"));
    QVERIFY(edit && edit->property("enabled").toBool() && QMetaObject::invokeMethod(edit, "trigger"));
    QTRY_VERIFY(item("measureRoutePanel")->isVisible());
    QCOMPARE(measurement->sourceName(), importedName);
    QVERIFY(!measurement->modified());
    QVERIFY(measurement->movePoint(0, {24.15, 56.96}));
    QVERIFY(measurement->modified());
    QVERIFY(layersReady(window));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(discard, "reject"));
    QTRY_VERIFY(!discard->property("opened").toBool());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QVERIFY(measurement->undo());
    QVERIFY(!measurement->modified());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("closeMeasureRoute")));
    QTRY_VERIFY(!item("measureRoutePanel")->isVisible());
    QVERIFY(!discard->property("opened").toBool());

    // Reopen for the remaining save and source-document checks.
    QVERIFY(openTrackEntry());
    edit = window->findChild<QObject *>(QStringLiteral("editTrackGeometryAction"));
    QVERIFY(edit && edit->property("enabled").toBool() && QMetaObject::invokeMethod(edit, "trigger"));
    QTRY_VERIFY(item("measureRoutePanel")->isVisible());
    QVERIFY(!map->loadMeasurement(importedRow, 3, -1, measurement));
    QCOMPARE(measurement->sourceName(), importedName);
    QTRY_VERIFY(!item("trackOverviewPage") || !item("trackOverviewPage")->isVisible());
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("saveMeasurement") && item("saveMeasurement")->isVisible()
                && item("saveMeasurement")->isEnabled());
    tap(sceneCenter(item("saveMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(item("measurementTrackName")->property("text").toString(), importedName);
    saveScreenshot(window, QStringLiteral("phone-measure-imported-save-name.png"));
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_VERIFY(item("measurementSaveError") && item("measurementSaveError")->isVisible());
    QCOMPARE(measurement->sourceName(), importedName);
    QVERIFY(importedFile.open(QIODevice::ReadOnly));
    QCOMPARE(importedFile.readAll(), importedBytes);
    importedFile.close();
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    measurement->reset();
    QVERIFY(measurement->sourceName().isEmpty());
    QVERIFY(map->loadMeasurement(importedRow, -1, -1, measurement));
    QCOMPARE(measurement->sourceName(), importedName);
    Gpx twoSegments;
    populateSurvey(twoSegments, saved);
    QVERIFY(measurement->load(twoSegments));
    const auto paths = measurement->paths();
    QCOMPARE(paths.size(), 2);
    QVERIFY(measurement->distanceMeters() < 2000);
    QVERIFY(measurement->reverse());
    QCOMPARE(measurement->paths().first().toList(), paths.last().toList());
    QVERIFY(measurement->undo());
    QCOMPARE(measurement->paths(), paths);
    QVERIFY(measurement->movePoint(2, {24.75, 59.44}));
    QVERIFY(!map->saveMeasurement(measurement, QStringLiteral("Measured walk")).isEmpty());
    QCOMPARE(tracks.rowCount(), 2);
    QVERIFY(map->saveMeasurement(measurement, QStringLiteral("Two segments")).isEmpty());
    checkEditedSurvey(tracks, twoSegments);
    if (QTest::currentTestFailed())
        return;
    measurement->reset();
    QVERIFY(measurement->append({24.1, 56.9}));
    QVERIFY(measurement->toGpx()->points.isEmpty());
}
