#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "map/MapView.h"
#include "mapview/TestSupport.h"
#include "routing/RouteGeometry.h"
#include "routing/measurement/MeasureRoute.h"
#include "routing/RouteProvider.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSemaphore>
#include <QtTest>
#include <atomic>
#include <memory>

void MapViewTest::invalidatesApproximationOnMapReplacement()
{
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QList<QPointF> points{{24.159547, 56.92607}, {24.164, 56.925}, {24.169659, 56.923128}};
    MapView first;
    MapView second;
    MeasureRoute route;
    route.setMapView(&first);
    route.setRoutingMaps({fixture});
    for (const auto &point : points)
        QVERIFY(route.append(point));
    const auto original = route.points();
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY_WITH_TIMEOUT(!route.approximating(), 30000);
    QVERIFY2(route.approximationPreview(), qPrintable(route.approximationError()));
    QSignalSpy changed(&route, &MeasureRoute::changed);
    route.setMapView(&second);
    QCOMPARE(changed.size(), 1);
    QVERIFY(!route.approximationPreview());
    QVERIFY(!route.applyApproximation());
    QCOMPARE(route.points(), original);

    route.setRoutingMaps({fixture});
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    // The watcher completion is delivered on the UI thread, so replacing the
    // owner before returning to the event loop deterministically precedes it.
    route.setMapView(&first);
    QVERIFY(route.approximating());
    QTRY_VERIFY_WITH_TIMEOUT(!route.approximating(), 30000);
    QVERIFY(!route.approximationPreview());
    QVERIFY(route.approximationError().isEmpty());
    QCOMPARE(route.points(), original);

    auto owner = std::make_unique<MapView>();
    route.setMapView(owner.get());
    route.setRoutingMaps({fixture});
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY_WITH_TIMEOUT(!route.approximating(), 30000);
    QVERIFY2(route.approximationPreview(), qPrintable(route.approximationError()));
    changed.clear();
    owner.reset();
    QCOMPARE(route.mapView(), nullptr);
    QCOMPARE(changed.size(), 1);
    QVERIFY(!route.approximationPreview());
    QVERIFY(!route.applyApproximation());
    QCOMPARE(route.points(), original);

    owner = std::make_unique<MapView>();
    route.setMapView(owner.get());
    route.setRoutingMaps({fixture});
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    owner.reset();
    QTRY_VERIFY_WITH_TIMEOUT(!route.approximating(), 30000);
    QVERIFY(!route.approximationPreview());
    QVERIFY(route.approximationError().isEmpty());
    QCOMPARE(route.points(), original);

    route.setMapView(&first);
    route.setRoutingMaps({fixture});
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY_WITH_TIMEOUT(!route.approximating(), 30000);
    QVERIFY2(route.approximationPreview(), qPrintable(route.approximationError()));
    QCOMPARE(route.points(), original);
}

void MapViewTest::discardsCancelledApproximation()
{
    for (const bool replaceOwner : {false, true}) {
        MapView first;
        MapView replacement;
        struct Control {
            QSemaphore started;
            QSemaphore release;
            std::atomic<int> calls{0};
            std::atomic<bool> observedCancellation{false};
        };
        auto control = std::make_shared<Control>();
        MeasureRoute route([control](const QList<QUrl> &, const QList<QPointF> &points,
                                     const QString &, double distance, const RouteProvider::Options &,
                                     const std::shared_ptr<RouteProvider::ApproximationProgress> &progress) {
            const int call = ++control->calls;
            if (call == 1) {
                control->started.release();
                control->release.acquire();
                control->observedCancellation.store(progress->cancelled.load());
            }
            RouteProvider::Route result;
            if (distance == 100)
                result.error = QStringLiteral("synthetic failure");
            else {
                result.points = points;
                result.geometry = std::make_shared<RouteProvider::RouteGeometry>();
            }
            return result;
        }, nullptr);
        const auto unblockOnFailure = qScopeGuard([control] { control->release.release(); });
        if (replaceOwner)
            route.setMapView(&first);
        QVERIFY(route.append(QPointF(24, 57)));
        QVERIFY(route.append(QPointF(24.01, 57.01)));
        const auto original = route.points();
        QVERIFY(route.previewApproximation(QStringLiteral("car"), 50));
        QTRY_VERIFY(control->started.available() > 0);
        QVERIFY(control->started.tryAcquire());
        if (replaceOwner)
            route.setMapView(&replacement);
        else
            route.cancelApproximation();
        QVERIFY(route.approximating());
        QVERIFY(!route.previewApproximation(QStringLiteral("car"), 75));
        control->release.release();
        QTRY_VERIFY(!route.approximating());
        QVERIFY(control->observedCancellation.load());
        QVERIFY(!route.approximationPreview());
        QVERIFY(route.approximationError().isEmpty());
        QCOMPARE(route.points(), original);
        QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
        QTRY_VERIFY(!route.approximating());
        QCOMPARE(route.approximationError(), QStringLiteral("synthetic failure"));
        QVERIFY(!route.approximationPreview());
        QCOMPARE(route.points(), original);
        QVERIFY(route.previewApproximation(QStringLiteral("car"), 75));
        QTRY_VERIFY(!route.approximating());
        QVERIFY(route.approximationError().isEmpty());
        QVERIFY(route.approximationPreview());
        QCOMPARE(control->calls.load(), 3);
        QCOMPARE(route.points(), original);
        const auto previewPaths = route.paths();
        QVERIFY(route.applyApproximation());
        QCOMPARE(route.paths(), previewPaths);
        QVERIFY(route.undo());
        QCOMPARE(route.points(), original);
        QVERIFY(route.redo());
        QCOMPARE(route.paths(), previewPaths);
    }
}

void MapViewTest::coalescesApproximationDialogRequests()
{
    QSemaphore started;
    QSemaphore release;
    std::atomic<int> calls{0};
    std::atomic<int> firstDistance{-1};
    std::atomic<int> secondDistance{-1};
    MeasureRoute route([&](const QList<QUrl> &, const QList<QPointF> &points, const QString &,
                           double distance, const RouteProvider::Options &,
                           const std::shared_ptr<RouteProvider::ApproximationProgress> &) {
        const int call = ++calls;
        if (call == 1 || call == 4) {
            if (call == 1)
                firstDistance.store(int(distance));
            started.release();
            release.acquire();
        } else if (call == 2) {
            secondDistance.store(int(distance));
        }
        RouteProvider::Route result;
        if (distance == 65)
            result.error = QStringLiteral("synthetic failure");
        else {
            result.points = points;
            if (distance == 60)
                result.points.insert(1, {24.005, 57.005});
            result.geometry = std::make_shared<RouteProvider::RouteGeometry>();
        }
        return result;
    }, nullptr);
    const auto releaseWorker = qScopeGuard([&] { release.release(); });
    QVERIFY(route.append({24, 57}));
    QVERIFY(route.append({24.01, 57.01}));
    const auto original = route.points();
    const auto originalPaths = route.paths();

    QQmlEngine engine;
    QQmlEngine::setObjectOwnership(&route, QQmlEngine::CppOwnership);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls as Controls
        import Osmlin
        Controls.ApplicationWindow {
            width: 390; height: 720; visible: true
            required property MeasureRoute testEditor
            MeasureRoutePanel {
                anchors.fill: parent
                editor: testEditor
                canSave: false
                canNavigate: false
                suggestedName: ""
            }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> root(component.createWithInitialProperties(
        {{QStringLiteral("testEditor"), QVariant::fromValue(&route)}}));
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(root.get());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *panel = window->findChild<QObject *>(QStringLiteral("measureRoutePanel"));
    QVERIFY(panel && QMetaObject::invokeMethod(panel, "openApproximation"));
    QTRY_COMPARE(started.available(), 1);
    started.acquire();
    QCOMPARE(firstDistance.load(), 50);
    const auto item = [window](const char *name) {
        return MapViewTestSupport::sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("approximationDistance") && item("approximationDistance")->isVisible());
    auto *slider = item("approximationDistance");
    auto *apply = item("applyApproximation");
    QVERIFY(apply && !apply->isEnabled());
    slider->forceActiveFocus();
    QTRY_VERIFY(slider->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Plus);
    QTRY_COMPARE(slider->property("value").toInt(), 55);
    QTest::keyClick(window, Qt::Key_Plus);
    QTRY_COMPARE(slider->property("value").toInt(), 60);
    QVERIFY(!apply->isEnabled());
    release.release();
    QTRY_VERIFY(!route.approximating() && route.approximationPreview());
    QCOMPARE(calls.load(), 2);
    QCOMPARE(secondDistance.load(), 60);
    QVERIFY(apply->isEnabled());
    QCOMPARE(route.points(), original);
    QCOMPARE(route.paths(), (QVariantList{
        QVariant::fromValue(QVariantList{
            QPointF(24, 57), QPointF(24.005, 57.005), QPointF(24.01, 57.01)
        })
    }));

    QTest::keyClick(window, Qt::Key_Plus);
    QTRY_COMPARE(slider->property("value").toInt(), 65);
    QTRY_COMPARE(route.approximationError(), QStringLiteral("synthetic failure"));
    QVERIFY(!apply->isEnabled());
    QVERIFY(!route.approximationPreview());
    QCOMPARE(route.points(), original);
    QCOMPARE(route.paths(), originalPaths);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("approximationDistance") || !item("approximationDistance")->isVisible());

    QVERIFY(QMetaObject::invokeMethod(panel, "openApproximation"));
    QTRY_COMPARE(started.available(), 1);
    QCOMPARE(calls.load(), 4);
    QTRY_VERIFY(item("approximationDistance") && item("approximationDistance")->isVisible());
    QVERIFY(item("applyApproximation") && !item("applyApproximation")->isEnabled());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("approximationDistance") || !item("approximationDistance")->isVisible());
    release.release();
    QTRY_VERIFY(!route.approximating());
    QCOMPARE(calls.load(), 4);
    QVERIFY(!route.approximationPreview());
    QCOMPARE(route.points(), original);
}
