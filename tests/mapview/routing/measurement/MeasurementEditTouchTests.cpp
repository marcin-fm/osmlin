#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "routing/measurement/MeasureRoute.h"

#include <QAccessible>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
void startMeasurement(QQmlApplicationEngine &engine, QQuickWindow *&window,
                      MapView *&map, MeasureRoute *&measurement)
{
    window = loadMainWindow(engine, {{"width", 390}, {"height", 720}});
    QVERIFY(window);
    map = window->findChild<MapView *>();
    measurement = window->findChild<MeasureRoute *>();
    QVERIFY(map && measurement);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *action = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
}

bool tapMeasurementControl(QQuickWindow *window, QPointingDevice *touch, const char *name)
{
    auto *control = sceneItem(window->contentItem(), QString::fromLatin1(name));
    return control && control->isEnabled() && CheckedTouch::tapControl(window, touch, control);
}
}

void MapViewTest::scrollsMeasurementOptionsInLandscape()
{
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;
    MeasureRoute *measurement = nullptr;
    startMeasurement(engine, window, map, measurement);
    if (QTest::currentTestFailed())
        return;
    window->resize(640, 360);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("measureRoutePanel"));
    QVERIFY(panel && panel->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto panelStart = panel->mapToScene({panel->width() * 0.35, panel->height() * 0.75}).toPoint();
    const auto beforePanelSwipe = map->center();
    QTest::touchEvent(window, touch).press(0, panelStart, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::touchEvent(window, touch).move(0, panelStart - QPoint(0, step * 15), window);
        QTest::qWait(20);
    }
    QTest::touchEvent(window, touch).release(0, panelStart - QPoint(0, 120), window);
    QTest::qWait(300);
    QCOMPARE(map->center(), beforePanelSwipe);
    for (int i = 0; i < 32; ++i)
        QVERIFY(measurement->append({24.159 + i * .001, 56.926}));
    measurement->setSelectedIndex(0);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto swipe = [window, touch](QPoint start, QPoint end) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
            QTest::qWait(20);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
    };
    QTRY_VERIFY(item("measurementEditPoints") && item("measurementEditPoints")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("measurementOptions"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *scroll = item("measurementOptionsScroll");
    QVERIFY(scroll);
    const auto center = map->center();
    const auto start = sceneCenter(scroll);
    for (int i = 0; i < 5; ++i)
        swipe(start + QPoint(0, 50), start - QPoint(0, 50));
    // Observe the same post-release window for delayed map motion before the negative assertion.
    QTest::qWait(300);
    QCOMPARE(map->center(), center);
    QVERIFY(dialog->property("opened").toBool());
    auto *clear = item("clearMeasurement");
    QVERIFY(clear);
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(clear))));
    for (int i = 0; i < 5; ++i)
        swipe(start - QPoint(0, 50), start + QPoint(0, 50));
    QTRY_VERIFY(item("measurementReorderPoints") && scroll->contains(
        scroll->mapFromScene(sceneCenter(item("measurementReorderPoints")))));
}

void MapViewTest::preventsMeasurementEditDialogMapDrag()
{
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;
    MeasureRoute *measurement = nullptr;
    startMeasurement(engine, window, map, measurement);
    if (QTest::currentTestFailed())
        return;
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("measureRoutePanel"));
    QVERIFY(panel && panel->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto panelStart = panel->mapToScene({panel->width() * 0.35, panel->height() * 0.75}).toPoint();
    const auto beforePanelSwipe = map->center();
    QTest::touchEvent(window, touch).press(0, panelStart, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::touchEvent(window, touch).move(0, panelStart - QPoint(0, step * 15), window);
        QTest::qWait(20);
    }
    QTest::touchEvent(window, touch).release(0, panelStart - QPoint(0, 120), window);
    QTest::qWait(300);
    QCOMPARE(map->center(), beforePanelSwipe);
    for (int i = 0; i < 32; ++i)
        QVERIFY(measurement->append({24.159 + i * .001, 56.926}));
    measurement->setSelectedIndex(0);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto swipe = [window, touch](QPoint start, QPoint end) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
            QTest::qWait(20);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
    };
    QTRY_VERIFY(item("measurementEditPoints") && item("measurementEditPoints")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("measurementOptions"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("measurementSegmentOptions") && item("measurementSegmentOptions")->isVisible());
    const auto center = map->center();
    const auto start = sceneCenter(item("measurementSegmentOptions"));
    swipe(start, start - QPoint(0, 100));
    // Observe the same post-release window for delayed map motion before the negative assertion.
    QTest::qWait(300);
    QCOMPARE(map->center(), center);
    QVERIFY(dialog->property("opened").toBool());
    QVERIFY(tapMeasurementControl(window, touch, "measurementReorderPoints"));
    auto *reorder = window->findChild<QObject *>(QStringLiteral("measurementReorderDialog"));
    auto *list = item("measurementReorderList");
    QVERIFY(reorder && list);
    QTRY_VERIFY(reorder->property("opened").toBool());
    QTRY_VERIFY(list->property("atYBeginning").toBool());
    auto *row = item("measurementReorderPoint-1");
    QVERIFY(row);
    QVERIFY(CheckedTouch::tapControl(window, touch, row));
    QTRY_COMPARE(measurement->selectedIndex(), 1);
    const auto listCenter = sceneCenter(list);
    const auto beforeScroll = list->property("contentY").toReal();
    const auto beforeMap = map->center();
    swipe(listCenter + QPoint(0, 100), listCenter - QPoint(0, 100));
    QTest::qWait(300);
    QCOMPARE(map->center(), beforeMap);
    QTRY_VERIFY(list->property("contentY").toReal() > beforeScroll);
    QVERIFY(reorder->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!reorder->property("visible").toBool());
    const auto prior = map->center();
    swipe(QPoint(180, 240), QPoint(300, 240));
    QTRY_VERIFY(map->center() != prior);
}

void MapViewTest::scrollsWhileReorderingMeasurementWithTouch()
{
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;
    MeasureRoute *measurement = nullptr;
    startMeasurement(engine, window, map, measurement);
    if (QTest::currentTestFailed())
        return;
    for (int i = 0; i < 32; ++i)
        QVERIFY(measurement->append({24.159 + i * .001, 56.926}));
    measurement->setSelectedIndex(0);
    const auto original = measurement->points();
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("measurementEditPoints") && item("measurementEditPoints")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
    QTRY_VERIFY(item("measurementReorderPoints") && item("measurementReorderPoints")->isVisible());
    QVERIFY(tapMeasurementControl(window, touch, "measurementReorderPoints"));
    QTRY_VERIFY(item("measurementReorderDrag") && item("measurementReorderDrag")->isVisible());
    auto *drag = item("measurementReorderDrag");
    auto *list = item("measurementReorderList");
    QVERIFY(list);
    QTRY_VERIFY(list->property("atYBeginning").toBool());
    QTRY_VERIFY(list->hasActiveFocus());
    auto *earlier = item("measurementReorderEarlier");
    auto *later = item("measurementReorderLater");
    QVERIFY(earlier && later);
    QVERIFY(!earlier->isEnabled() && later->isEnabled());
    const auto *earlierAccessible = QAccessible::queryAccessibleInterface(earlier);
    const auto *laterAccessible = QAccessible::queryAccessibleInterface(later);
    QVERIFY(earlierAccessible && laterAccessible);
    QCOMPARE(earlierAccessible->role(), QAccessible::Button);
    QCOMPARE(laterAccessible->role(), QAccessible::Button);
    QCOMPARE(earlierAccessible->text(QAccessible::Name), QStringLiteral("Move earlier"));
    QCOMPARE(laterAccessible->text(QAccessible::Name), QStringLiteral("Move later"));

    QTest::keyClick(window, Qt::Key_End);
    QTRY_COMPARE(measurement->selectedIndex(), original.size() - 1);
    QTRY_VERIFY(list->property("atYEnd").toBool());
    QVERIFY(earlier->isEnabled() && !later->isEnabled());
    QTest::keyClick(window, Qt::Key_Home);
    QTRY_COMPARE(measurement->selectedIndex(), 0);
    QTRY_VERIFY(list->property("atYBeginning").toBool());
    QTRY_VERIFY(item("measurementReorderPoint-1"));
    auto *rowAccessible = QAccessible::queryAccessibleInterface(item("measurementReorderPoint-1"));
    QVERIFY(rowAccessible && rowAccessible->actionInterface());
    QCOMPARE(rowAccessible->role(), QAccessible::ListItem);
    QVERIFY(!rowAccessible->state().selected);
    rowAccessible->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QTRY_COMPARE(measurement->selectedIndex(), 1);
    QTRY_VERIFY(item("measurementReorderPoint-1"));
    rowAccessible = QAccessible::queryAccessibleInterface(item("measurementReorderPoint-1"));
    QVERIFY(rowAccessible);
    QVERIFY(rowAccessible->state().selected);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_COMPARE(measurement->selectedIndex(), 0);

    for (int i = 0; i < 4 && !later->hasActiveFocus(); ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QTRY_VERIFY(later->hasActiveFocus());
    auto swapped = original;
    swapped.move(0, 1);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(measurement->points(), swapped);
    QTRY_COMPARE(measurement->selectedIndex(), 1);
    for (int i = 0; i < 4 && !earlier->hasActiveFocus(); ++i)
        QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
    QTRY_VERIFY(earlier->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(measurement->points(), original);
    QTRY_COMPARE(measurement->selectedIndex(), 0);
    QTRY_VERIFY(later->hasActiveFocus());

    const auto top = drag->mapToScene({drag->width() / 2, 8}).toPoint();
    const auto bottom = drag->mapToScene({drag->width() / 2, drag->height() - 8}).toPoint();
    saveScreenshot(window, QStringLiteral("phone-measurement-drag-top.png"));

    // A canceled drop must not leave the next press using the old outside position.
    const auto outside = drag->mapToScene({drag->width() - list->width() - 5, drag->height() / 2}).toPoint();
    QTest::touchEvent(window, touch).press(0, top, window);
    QTRY_COMPARE(drag->property("sourceIndex").toInt(), 0);
    QTest::touchEvent(window, touch).move(0, outside, window);
    QTest::touchEvent(window, touch).release(0, outside, window);
    QTRY_VERIFY(!drag->property("pressed").toBool());
    QTRY_COMPARE(drag->property("sourceIndex").toInt(), -1);
    QCOMPARE(measurement->points(), original);

    // Accessible actions remain usable after an outside-list cancellation.
    list->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(measurement->selectedIndex(), 1);
    QVERIFY(QMetaObject::invokeMethod(earlier, "click"));
    auto afterCancel = original;
    afterCancel.move(1, 0);
    QTRY_COMPARE(measurement->points(), afterCancel);
    QVERIFY(QMetaObject::invokeMethod(later, "click"));
    QTRY_COMPARE(measurement->points(), original);

    QTest::touchEvent(window, touch).press(0, top, window);
    QTRY_COMPARE(drag->property("sourceIndex").toInt(), 0);
    QTest::touchEvent(window, touch).move(0, bottom, window);
    QTRY_VERIFY_WITH_TIMEOUT(list->property("atYEnd").toBool(), 15000);
    QCOMPARE(measurement->points(), original);
    saveScreenshot(window, QStringLiteral("phone-measurement-drag-bottom.png"));
    QTest::touchEvent(window, touch).release(0, bottom, window);
    auto reordered = original;
    reordered.move(0, reordered.size() - 1);
    QTRY_COMPARE(measurement->points(), reordered);

    // The drop stays visible after the points snapshot is replaced.
    QTRY_VERIFY(list->property("atYEnd").toBool());
    QTest::touchEvent(window, touch).press(0, bottom, window);
    QTest::touchEvent(window, touch).move(0, top, window);
    QTRY_VERIFY_WITH_TIMEOUT(list->property("atYBeginning").toBool(), 15000);
    QCOMPARE(measurement->points(), reordered);
    QTest::touchEvent(window, touch).release(0, top, window);
    QTRY_COMPARE(measurement->points(), original);

    QVERIFY(tapMeasurementControl(window, touch, "measurementCloseReorder"));
    QTRY_VERIFY(!drag->isVisible());
    QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
    QTRY_COMPARE(measurement->points(), reordered);
    // Android records a reorder only when the drop position differs. A
    // same-row drop after undo must leave the redo command available.
    QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
    QTRY_VERIFY(item("measurementReorderPoints") && item("measurementReorderPoints")->isVisible());
    QVERIFY(tapMeasurementControl(window, touch, "measurementReorderPoints"));
    QTRY_VERIFY(drag->isVisible());
    QSignalSpy released(drag, SIGNAL(released(QQuickMouseEvent*)));
    QSignalSpy canceled(drag, SIGNAL(canceled()));
    QVERIFY(released.isValid() && canceled.isValid());
    // The release handler resets dropIndex. Sample the live release event
    // with the same hit test rather than relying on the press-time index.
    auto observeRelease = engine.evaluate(QStringLiteral(R"JS(
        (function(area) {
            const result = { destination: -1 };
            function observe(mouse) {
                result.destination = area.indexAtPointer(mouse.x, mouse.y);
                area.released.disconnect(observe);
            }
            area.released.connect(observe);
            return result;
        })
    )JS"));
    auto release = observeRelease.call({engine.newQObject(drag)});
    QVERIFY2(release.isObject() && !release.isError(), qPrintable(release.toString()));
    // Stay outside the auto-scroll zones while the pointer is down.
    const auto sameRow = drag->mapToScene({drag->width() / 2, drag->height() / 2}).toPoint();
    QTest::touchEvent(window, touch).press(0, sameRow, window);
    QTRY_VERIFY(drag->property("sourceIndex").toInt() >= 0);
    const int pressedRow = drag->property("sourceIndex").toInt();
    QTest::touchEvent(window, touch).release(0, sameRow, window);
    QTRY_COMPARE(released.size(), 1);
    QCOMPARE(canceled.size(), 0);
    QVERIFY(release.property("destination").isNumber());
    QCOMPARE(release.property("destination").toInt(), pressedRow);
    QTRY_COMPARE(drag->property("sourceIndex").toInt(), -1);
    QCOMPARE(measurement->points(), reordered);
    QVERIFY(tapMeasurementControl(window, touch, "measurementCloseReorder"));
    QTRY_VERIFY(!drag->isVisible());
    QVERIFY(tapMeasurementControl(window, touch, "redoMeasureRoute"));
    QTRY_COMPARE(measurement->points(), original);
}

namespace {
template<typename Item>
void verifyGapRoutingScopes(QQuickWindow *window, QPointingDevice *touch, MeasureRoute *measurement,
                            QObject *routingDialog, const Item &item)
{
    const auto checkScope = [&](int selected, bool incoming, const QString &side,
                                const QString &leg, const QString &screenshot) {
        measurement->setSelectedIndex(selected);
        QCOMPARE(measurement->selectedIndex(), selected);
        QCOMPARE(measurement->hasLegAt(selected, true), incoming);
        QCOMPARE(measurement->hasLegAt(selected, false), !incoming);
        QVERIFY(tapMeasurementControl(window, touch, "measurementRouting"));
        QTRY_VERIFY(routingDialog->property("opened").toBool());
        QTRY_VERIFY(item("measurementRouteScope") && item("measurementRouteScope")->isVisible());
        auto *scope = item("measurementRouteScope");
        QTRY_COMPARE(scope->property("count").toInt(), 4);
        QVERIFY(scope->setProperty("currentIndex", 2));
        QCOMPARE(scope->property("currentText").toString(), side);
        QVERIFY(scope->setProperty("currentIndex", 3));
        QCOMPARE(scope->property("currentText").toString(), leg);
        saveScreenshot(window, screenshot);
        if (QTest::currentTestFailed())
            return;
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!routingDialog->property("visible").toBool());
    };
    checkScope(2, true, QStringLiteral("Before selected point"), QStringLiteral("Previous leg only"),
               QStringLiteral("phone-measurement-scope-before-gap.png"));
    if (QTest::currentTestFailed())
        return;
    checkScope(3, false, QStringLiteral("After selected point"), QStringLiteral("Next leg only"),
               QStringLiteral("phone-measurement-scope-after-gap.png"));
    if (QTest::currentTestFailed())
        return;
}

template<typename Item>
void verifyPointInsertionHistory(QQuickWindow *window, QPointingDevice *touch, MapView *map,
                                 MeasureRoute *measurement, QObject *options, const Item &item)
{
    QSignalSpy picked(map, &MapView::measurementPointPicked);
    const auto pickPoint = [window, touch, map](const QPointF &point) {
        const auto position = map->mapToScene(point).toPoint();
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto expected = measurement->points();
    for (const QByteArray mode : {QByteArray("before"), QByteArray("after")}) {
        const auto previous = expected;
        const bool before = mode == "before";
        const int first = before ? 2 : 3;
        const QPointF firstTap(100, before ? 210 : 295);
        const QPointF secondTap(250, before ? 230 : 320);
        measurement->setSelectedIndex(2);
        QVERIFY(layersReady(window));
        // Undo changes the panel's Flow layout. Render the restored controls
        // before taking their coordinates for the next real touch.
        QVERIFY(!window->grabWindow().isNull());
        QSignalSpy optionsClicked(item("measurementEditPoints"), SIGNAL(clicked()));
        QVERIFY(optionsClicked.isValid());
        QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
        QTRY_COMPARE(optionsClicked.size(), 1);
        const auto controlName = QByteArray("measurementInput-") + mode;
        QTRY_VERIFY(item(controlName.constData()) && item(controlName.constData())->isVisible());
        QVERIFY(tapMeasurementControl(window, touch, controlName.constData()));
        QTRY_VERIFY(!options->property("visible").toBool());
        QTRY_VERIFY(item("finishMeasurementInsertion") && item("finishMeasurementInsertion")->isVisible());
        QVERIFY(!item("undoMeasureRoute") || !item("undoMeasureRoute")->isVisible());
        QVERIFY(layersReady(window));

        const auto pickCount = picked.size();
        pickPoint(firstTap);
        QTRY_COMPARE(picked.size(), pickCount + 1);
        expected.insert(first, picked.last().first());
        QTRY_COMPARE(measurement->points(), expected);
        QCOMPARE(measurement->selectedIndex(), first);
        pickPoint(firstTap);
        QTRY_COMPARE(picked.size(), pickCount + 2);
        QCOMPARE(measurement->points(), expected);
        QCOMPARE(measurement->selectedIndex(), first);
        pickPoint(secondTap);
        QTRY_COMPARE(picked.size(), pickCount + 3);
        expected.insert(first + 1, picked.last().first());
        QTRY_COMPARE(measurement->points(), expected);
        QCOMPARE(measurement->selectedIndex(), first + 1);
        saveScreenshot(window, QStringLiteral("phone-measurement-insert-%1.png")
                                   .arg(QString::fromLatin1(mode.constData())));

        QVERIFY(tapMeasurementControl(
            window, touch, before ? "cancelMeasurementInput" : "finishMeasurementInsertion"));
        QTRY_VERIFY(!item("finishMeasurementInsertion")->isVisible());
        QCOMPARE(measurement->points(), expected);
        const auto completedInsertion = expected;
        QTRY_VERIFY(item("undoMeasureRoute")->isVisible());
        QVERIFY(layersReady(window));
        QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
        expected.removeAt(first + 1);
        QTRY_COMPARE(measurement->points(), expected);
        const auto firstInsertion = expected;
        QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
        expected = previous;
        QTRY_COMPARE(measurement->points(), expected);
        QVERIFY(tapMeasurementControl(window, touch, "redoMeasureRoute"));
        QTRY_COMPARE(measurement->points(), firstInsertion);
        QVERIFY(tapMeasurementControl(window, touch, "redoMeasureRoute"));
        QTRY_COMPARE(measurement->points(), completedInsertion);
        QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
        QTRY_COMPARE(measurement->points(), firstInsertion);
        QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
        QTRY_COMPARE(measurement->points(), previous);
        // The overlay can still be settling after the second undo; wait for
        // the options button's new rendered position before the next tap.
        QVERIFY(!window->grabWindow().isNull());
    }
}
}

void MapViewTest::splitsMeasurementWithTouch()
{
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;
    MeasureRoute *measurement = nullptr;
    startMeasurement(engine, window, map, measurement);
    if (QTest::currentTestFailed())
        return;
    for (int i = 0; i < 6; ++i)
        QVERIFY(measurement->append({24.159 + i * .001, 56.926}));
    measurement->setSelectedIndex(2);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    QTRY_VERIFY(item("measurementEditPoints") && item("measurementEditPoints")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
    QTRY_VERIFY(item("measurementSegmentOptions") && item("measurementSegmentOptions")->isVisible());
    auto *options = window->findChild<QObject *>(QStringLiteral("measurementOptions"));
    QVERIFY(options);
    const auto original = measurement->points();
    QVERIFY(tapMeasurementControl(window, touch, "measurementMovePointUp"));
    QTRY_COMPARE(measurement->points().at(1), original.at(2));
    QCOMPARE(measurement->selectedIndex(), 1);
    QVERIFY(tapMeasurementControl(window, touch, "measurementMovePointDown"));
    QTRY_COMPARE(measurement->points(), original);
    for (const auto *mode : {"move", "before", "after"}) {
        const auto controlName = QByteArray("measurementInput-") + mode;
        QTRY_VERIFY(item(controlName.constData()) && item(controlName.constData())->isVisible());
        QVERIFY(tapMeasurementControl(window, touch, controlName.constData()));
        QTRY_VERIFY(!options->property("visible").toBool());
        QTRY_VERIFY(item("cancelMeasurementInput") && item("cancelMeasurementInput")->isVisible());
        QCOMPARE(measurement->points(), original);
        QVERIFY(tapMeasurementControl(window, touch, "cancelMeasurementInput"));
        QTRY_VERIFY(!item("cancelMeasurementInput")->isVisible());
        QCOMPARE(measurement->points(), original);
        QTRY_VERIFY(item("measurementEditPoints")->isVisible());
        QVERIFY(layersReady(window));
        // Leaving insertion mode changes the Flow layout. Render it before
        // locating Options and verify that the touch activates that button.
        QVERIFY(!window->grabWindow().isNull());
        QSignalSpy optionsClicked(item("measurementEditPoints"), SIGNAL(clicked()));
        QVERIFY(optionsClicked.isValid());
        QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
        QTRY_COMPARE(optionsClicked.size(), 1);
        QTRY_VERIFY(item("measurementSegmentOptions") && item("measurementSegmentOptions")->isVisible());
    }
    QVERIFY(tapMeasurementControl(window, touch, "measurementInput-move"));
    QTRY_VERIFY(!options->property("visible").toBool());
    QTRY_VERIFY(item("cancelMeasurementInput") && item("cancelMeasurementInput")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-measurement-input-cancel.png"));
    QVERIFY(tapMeasurementControl(window, touch, "cancelMeasurementInput"));
    QVERIFY(layersReady(window));
    QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
    QTRY_COMPARE(measurement->points().at(1), original.at(2));
    QVERIFY(tapMeasurementControl(window, touch, "redoMeasureRoute"));
    QTRY_COMPARE(measurement->points(), original);
    QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
    QTRY_VERIFY(item("measurementSegmentOptions") && item("measurementSegmentOptions")->isVisible());
    QVERIFY(tapMeasurementControl(window, touch, "measurementSegmentOptions"));
    QTRY_VERIFY(item("measurementSplitAfter") && item("measurementSplitAfter")->isVisible());
    const auto visible = [&item](const char *name) {
        const auto *control = item(name);
        return control && control->isVisible();
    };
    QVERIFY(visible("measurementSplitBefore"));
    QVERIFY(!visible("measurementJoinSegments"));
    QVERIFY(!visible("measurementNewSegment"));
    saveScreenshot(window, QStringLiteral("phone-measurement-segment-options.png"));
    QVERIFY(tapMeasurementControl(window, touch, "measurementSplitAfter"));
    QTRY_COMPARE(measurement->paths().size(), 2);
    auto *routingDialog = window->findChild<QObject *>(QStringLiteral("measurementRoutingDialog"));
    QVERIFY(routingDialog);
    verifyGapRoutingScopes(window, touch, measurement, routingDialog, item);
    if (QTest::currentTestFailed())
        return;
    measurement->setSelectedIndex(2);
    QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
    QTRY_VERIFY(visible("measurementSegmentOptions"));
    QVERIFY(tapMeasurementControl(window, touch, "measurementSegmentOptions"));
    QTRY_VERIFY(visible("measurementJoinSegments"));
    QVERIFY(!visible("measurementSplitAfter"));
    QVERIFY(!visible("measurementNewSegment"));
    QVERIFY(!item("measurementTrimAfter")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-measurement-join-options.png"));
    QVERIFY(tapMeasurementControl(window, touch, "measurementJoinSegments"));
    QTRY_COMPARE(measurement->paths().size(), 1);

    QVERIFY(measurement->setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    measurement->setSelectedIndex(original.size() - 1);
    QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
    QTRY_VERIFY(visible("measurementSegmentOptions"));
    QVERIFY(tapMeasurementControl(window, touch, "measurementSegmentOptions"));
    QTRY_VERIFY(visible("measurementNewSegment"));
    QVERIFY(!visible("measurementJoinSegments"));
    QVERIFY(!visible("measurementSplitBefore"));
    QVERIFY(!item("measurementTrimAfter")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-measurement-new-segment-options.png"));
    QVERIFY(tapMeasurementControl(window, touch, "measurementNewSegment"));
    QTRY_VERIFY(measurement->startingSegment());
    measurement->setSelectedIndex(1);
    QVERIFY(tapMeasurementControl(window, touch, "measurementRouting"));
    QTRY_VERIFY(routingDialog->property("opened").toBool());
    window->resize(580, 258);
    QTRY_COMPARE(window->height(), 258);
    QPointF firstCancelCenter;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(item("cancelMeasurementRouting"), firstCancelCenter)
                && window->contentItem()->contains(firstCancelCenter));
    QVERIFY(tapMeasurementControl(window, touch, "cancelMeasurementRouting"));
    QTRY_VERIFY(!routingDialog->property("visible").toBool());
    QCOMPARE(measurement->routingProfile(), QStringLiteral("car"));
    QVERIFY(tapMeasurementControl(window, touch, "measurementRouting"));
    QTRY_VERIFY(routingDialog->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!routingDialog->property("visible").toBool());
    QCOMPARE(measurement->routingProfile(), QStringLiteral("car"));
    QVERIFY(tapMeasurementControl(window, touch, "measurementRouting"));
    QTRY_VERIFY(routingDialog->property("opened").toBool());
    auto *modeProfile = item("measurementRouteProfile");
    auto *modeScope = item("measurementRouteScope");
    QVERIFY(modeProfile && modeScope);
    QVERIFY(modeProfile->setProperty("currentIndex", 0));
    QVERIFY(modeScope->setProperty("currentIndex", 2));
    QCOMPARE(modeScope->property("currentText").toString(), QStringLiteral("Before selected point"));
    auto *applyRouting = item("applyMeasurementRouting");
    auto *cancelRouting = item("cancelMeasurementRouting");
    QVERIFY(applyRouting && cancelRouting);
    QPointF applyCenter, cancelCenter;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(applyRouting, applyCenter));
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(cancelRouting, cancelCenter));
    QVERIFY(!applyRouting->mapRectToScene(applyRouting->boundingRect()).intersects(
        cancelRouting->mapRectToScene(cancelRouting->boundingRect())));
    QVERIFY(layersReady(window));
    QVERIFY(tapMeasurementControl(window, touch, "applyMeasurementRouting"));
    QTRY_VERIFY(!routingDialog->property("visible").toBool());
    QVERIFY(measurement->routingProfile().isEmpty());
    QVERIFY(measurement->startingSegment());
    window->resize(390, 720);
    QTRY_COMPARE(window->height(), 720);
    saveScreenshot(window, QStringLiteral("phone-measurement-pending-segment-mode.png"));
    QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
    QTRY_COMPARE(measurement->routingProfile(), QStringLiteral("car"));
    QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
    QTRY_VERIFY(!measurement->startingSegment());
    QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
    QTRY_VERIFY(measurement->routingProfile().isEmpty());

    measurement->setSelectedIndex(0);
    QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
    QTRY_VERIFY(visible("measurementSegmentOptions"));
    QVERIFY(tapMeasurementControl(window, touch, "measurementSegmentOptions"));
    QTRY_VERIFY(visible("measurementTrimBefore"));
    QVERIFY(!item("measurementTrimBefore")->isEnabled());
    QVERIFY(visible("measurementTrimAfter"));
    QVERIFY(!visible("measurementSplitBefore"));
    QVERIFY(!visible("measurementSplitAfter"));
    QVERIFY(!visible("measurementJoinSegments"));
    QVERIFY(!visible("measurementNewSegment"));
    saveScreenshot(window, QStringLiteral("phone-measurement-first-point-options.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!visible("measurementSegmentDialog"));
    QVERIFY(measurement->setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    QVERIFY(tapMeasurementControl(window, touch, "measurementEditPoints"));
    QTRY_VERIFY(item("reverseMeasurementPoints") && item("reverseMeasurementPoints")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-measurement-reverse-options.png"));
    QVERIFY(tapMeasurementControl(window, touch, "reverseMeasurementPoints"));
    QTRY_COMPARE(measurement->points().first(), original.last());
    QCOMPARE(measurement->routingProfile(), QString());
    QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
    QTRY_COMPARE(measurement->points(), original);
    QCOMPARE(measurement->routingProfile(), QStringLiteral("car"));
    QVERIFY(tapMeasurementControl(window, touch, "redoMeasureRoute"));
    QTRY_COMPARE(measurement->points().first(), original.last());
    QCOMPARE(measurement->routingProfile(), QString());
    QVERIFY(tapMeasurementControl(window, touch, "undoMeasureRoute"));
    QTRY_COMPARE(measurement->points(), original);
    // Cancelled input must not consume the next map touch as a point edit.
    const auto position = map->mapToScene({135, 250}).toPoint();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_COMPARE(measurement->points().size(), original.size() + 1);
    for (int i = 0; i < original.size(); ++i)
        QCOMPARE(measurement->points().at(i), original.at(i));

    verifyPointInsertionHistory(window, touch, map, measurement, options, item);
}
