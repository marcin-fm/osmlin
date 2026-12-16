#include "MapMarkerTest.h"

#include "places/MapMarkers.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapMarkerTest::sortsActiveMapMarkers()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("markers.json"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray json = R"([
        {"name":"Zulu","longitude":24,"latitude":56,"color":0,"createdAt":1500},
        {"name":"alpha","longitude":26,"latitude":56,"color":1,"createdAt":2500},
        {"name":"Legacy","longitude":25,"latitude":56,"color":2},
        {"name":"Old visit","longitude":25,"latitude":56,"color":3,"passed":true,"visitedAt":4000},
        {"name":"Recent visit","longitude":25,"latitude":56,"color":4,"passed":true,"visitedAt":5000}
    ])";
    QCOMPARE(file.write(json), json.size());
    file.close();

    MapMarkers markers(path);
    QAbstractItemModelTester tester(&markers, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const auto names = [&] {
        QStringList result;
        const auto role = markers.roleNames().key("markerName");
        for (int i = 0; i < markers.rowCount(); ++i)
            result.append(markers.data(markers.index(i), role).toString());
        return result;
    };
    const QStringList history{QStringLiteral("Recent visit"), QStringLiteral("Old visit")};
    const QPointF origin(24, 56);
    QVERIFY(markers.sortActive(MapMarkers::ByName, origin));
    QCOMPARE(names(), (QStringList{"alpha", "Legacy", "Zulu"} + history));
    QVERIFY(markers.sortActive(MapMarkers::NearestFirst, origin));
    QCOMPARE(names(), (QStringList{"Zulu", "Legacy", "alpha"} + history));
    QVERIFY(markers.sortActive(MapMarkers::FarthestFirst, origin));
    QCOMPARE(names(), (QStringList{"alpha", "Legacy", "Zulu"} + history));
    QVERIFY(markers.sortActive(MapMarkers::NewestFirst, origin));
    QCOMPARE(names(), (QStringList{"alpha", "Zulu", "Legacy"} + history));
    QVERIFY(markers.sortActive(MapMarkers::OldestFirst, origin));
    QCOMPARE(names(), (QStringList{"Legacy", "Zulu", "alpha"} + history));

    MapMarkers restored(path);
    QCOMPARE(restored.activeMarkers(), markers.activeMarkers());
    QVERIFY(file.remove());
    QVERIFY(QDir().mkdir(path));
    QVERIFY(!markers.sortActive(MapMarkers::ByName, origin));
    QVERIFY(!markers.error().isEmpty());
    QCOMPARE(names(), (QStringList{"Legacy", "Zulu", "alpha"} + history));
}

void MapMarkerTest::sortsMapMarkersWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    QVERIFY(markers.add(QStringLiteral("alpha"), {25, 57}));
    QVERIFY(markers.add(QStringLiteral("Zulu"), {24, 56}));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("markers"), QVariant::fromValue(&markers)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *openMarkers = window->findChild<QObject *>(QStringLiteral("markersAction"));
    QVERIFY(openMarkers && QMetaObject::invokeMethod(openMarkers, "trigger"));
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *action = window->findChild<QObject *>(QStringLiteral("sortMarkersAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto option = [&] {
        return sceneItem(window->contentItem(), QStringLiteral("markerSortOption0"));
    };
    QTRY_VERIFY(option() && option()->isVisible());
    const auto dialog = window->findChild<QObject *>(QStringLiteral("sortMarkersDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-map-marker-sort.png"));
    auto *touch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, touch, option()));
    QTRY_COMPARE(markers.activeMarkers().value(0).name, QStringLiteral("alpha"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
}
