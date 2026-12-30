#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Map/MapRendererTypes.h>
#include <OsmAndCore/Utilities.h>

#include "MapViewTest.h"
#include "MapChromeTest.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "map/coordinate-grid/CoordinateGrid.h"
#include "search/ProjectedCoordinates.h"
#include "settings/ApplicationProfiles.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"

#include <QLineF>
#include <QGuiApplication>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

void MapViewTest::scrollsCoordinateGridInLandscape()
{
    using namespace MapViewTestSupport;
    const QFont oldFont = QGuiApplication::font();
    QFont largeFont = oldFont;
    largeFont.setPointSizeF(oldFont.pointSizeF() * 1.5);
    QGuiApplication::setFont(largeFont);
    const auto restoreFont = qScopeGuard([&] { QGuiApplication::setFont(oldFont); });
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 640}, {QStringLiteral("height"), 360}});
    QVERIFY(window);
    window->resize(640, 360);
    QTRY_COMPARE(window->size(), QSize(640, 360));
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("coordinateGridDialog")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("coordinateGridDialog"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *scroll = sceneItem(window->contentItem(), QStringLiteral("coordinateGridScroll"));
    QVERIFY(scroll);
    auto *flick = sceneItem(window->contentItem(), QStringLiteral("coordinateGridFlick"));
    QVERIFY(flick);
    QTRY_VERIFY(flick->property("contentHeight").toReal() > flick->height());
    auto *touch = QTest::createTouchDevice();
    const QPoint start = flick->mapToScene(QPointF(flick->width() * 0.8, flick->height() * 0.8)).toPoint();
    const QPoint end = flick->mapToScene(QPointF(flick->width() * 0.8, flick->height() * 0.2)).toPoint();
    auto gesture = QTest::touchEvent(window, touch, false);
    gesture.press(0, start, window).commit();
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(20);
        gesture.move(0, start + (end - start) * step / 8, window).commit();
    }
    gesture.release(0, end, window).commit();
    QTRY_VERIFY(flick->property("contentY").toReal() > 0);
    QTRY_VERIFY(!flick->property("moving").toBool());
    auto *color = sceneItem(window->contentItem(), QStringLiteral("coordinateGridDayColor"));
    QVERIFY(color);
    QVERIFY(flick->contains(color->mapToItem(flick, color->boundingRect().center())));
    QVERIFY(CheckedTouch::tapControl(window, touch, sceneItem(window->contentItem(), QStringLiteral("applyCoordinateGrid"))));
    QTRY_VERIFY(!dialog->property("visible").toBool());
}

void MapViewTest::configuresCoordinateGridRendererState()
{
    MapViewPrivate::CoordinateGrid grid;
    const QColor color(80, 90, 100);
    const auto disabled = MapViewPrivate::configureGrid(grid, color);
    QVERIFY(!disabled.primaryGrid);
    QVERIFY(!disabled.secondaryGrid);

    grid.enabled = true;
    grid.format = QStringLiteral("builtin:utm");
    grid.minZoom = 0;
    grid.maxZoom = 1;
    const auto minimumConfiguration = MapViewPrivate::configureGrid(grid, color);
    const auto minimum = minimumConfiguration.gridParameters[1].minZoom;
    QVERIFY(minimum > grid.maxZoom);
    QCOMPARE(minimumConfiguration.primaryGrid, true);
    QCOMPARE(minimumConfiguration.secondaryGrid, true);
    QCOMPARE(minimumConfiguration.primaryMinZoomLevel, minimum);
    QCOMPARE(minimumConfiguration.secondaryMinZoomLevel, minimum);
    QCOMPARE(minimumConfiguration.primaryMaxZoomLevel, minimum);
    QCOMPARE(minimumConfiguration.secondaryMaxZoomLevel, minimum);
    QCOMPARE(minimumConfiguration.primaryColor, OsmAnd::FColorARGB(color.rgba()));
    QCOMPARE(minimumConfiguration.secondaryColor, OsmAnd::FColorARGB(color.rgba()));

    grid.minZoom = minimum + 2;
    grid.maxZoom = minimum + 5;
    const auto dayColor = QColor(110, 120, 130);
    const auto day = MapViewPrivate::configureGrid(grid, dayColor);
    QCOMPARE(day.primaryMinZoomLevel, minimum + 2);
    QCOMPARE(day.secondaryMinZoomLevel, minimum + 2);
    QCOMPARE(day.primaryMaxZoomLevel, minimum + 5);
    QCOMPARE(day.secondaryMaxZoomLevel, minimum + 5);
    QCOMPARE(day.primaryColor, OsmAnd::FColorARGB(dayColor.rgba()));
    QCOMPARE(day.secondaryColor, OsmAnd::FColorARGB(dayColor.rgba()));

    grid.format = QStringLiteral("epsg:0");
    const auto invalid = MapViewPrivate::configureGrid(grid, dayColor);
    QVERIFY(!invalid.primaryGrid);
    QVERIFY(!invalid.secondaryGrid);
}

void MapViewTest::projectedGridSearchRefillsExcludedResults()
{
    for (const auto &query : {QStringLiteral("326"), QStringLiteral("WGS 84 / UTM zone")}) {
        const auto initial = ProjectedCoordinates::search(query, {}, true);
        QCOMPARE(initial.size(), 50);
        const auto excluded = initial.first().toMap().value(QStringLiteral("id")).toString();
        QVERIFY(!excluded.isEmpty());
        const auto filtered = ProjectedCoordinates::search(query, {excluded}, true);
        QCOMPARE(filtered.size(), 50);
        QCOMPARE(filtered.mid(0, 49), initial.mid(1));
        QVERIFY(!initial.contains(filtered.last()));
    }
}

void MapViewTest::invalidProfileGridClearsPreviousSelection_data()
{
    QTest::addColumn<QString>("format");
    QTest::addColumn<QColor>("day");
    QTest::addColumn<QColor>("night");

    QTest::newRow("invalid-format") << QStringLiteral("epsg:0") << QColor(Qt::red) << QColor(Qt::green);
    QTest::newRow("invalid-day-color") << QStringLiteral("builtin:ddd") << QColor{} << QColor(Qt::green);
    QTest::newRow("invalid-night-color") << QStringLiteral("builtin:ddd") << QColor(Qt::red) << QColor{};
}

void MapViewTest::invalidProfileGridClearsPreviousSelection()
{
    QFETCH(QString, format);
    QFETCH(QColor, day);
    QFETCH(QColor, night);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("grid.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MapView map;
    MapSession session(map, settings, &profiles);
    QVERIFY(map.setCoordinateGrid(true, QStringLiteral("builtin:dms"), 5, 15, true, Qt::red, Qt::green));
    QVERIFY(map.coordinateGridEnabled());

    settings.setValue(QStringLiteral("map/coordinateGrid/bicycle/enabled"), true);
    settings.setValue(QStringLiteral("map/coordinateGrid/bicycle/format"), format);
    settings.setValue(QStringLiteral("map/coordinateGrid/bicycle/minZoom"), 5);
    settings.setValue(QStringLiteral("map/coordinateGrid/bicycle/maxZoom"), 15);
    settings.setValue(QStringLiteral("map/coordinateGrid/bicycle/centered"), true);
    settings.setValue(QStringLiteral("map/coordinateGrid/bicycle/dayColor"), day);
    settings.setValue(QStringLiteral("map/coordinateGrid/bicycle/nightColor"), night);
    profiles.setActive(QStringLiteral("bicycle"));
    QVERIFY(!map.coordinateGridEnabled());
    QCOMPARE(map.coordinateGridFormat(), QStringLiteral("builtin:ddd"));
    QCOMPARE(map.coordinateGridMinimum(), 0);
    QCOMPARE(map.coordinateGridMaximum(), 22);
    QVERIFY(!map.coordinateGridCentered());
    QCOMPARE(map.coordinateGridDayColor(), QColor(26, 0, 204));
    QCOMPARE(map.coordinateGridNightColor(), QColor(26, 0, 204));

    profiles.setActive(QStringLiteral("default"));
    QVERIFY(map.coordinateGridEnabled());
    QCOMPARE(map.coordinateGridFormat(), QStringLiteral("builtin:dms"));
}

void MapViewTest::coordinateGridChangesOnlyOnAcceptedMutation()
{
    MapView map;
    const QColor initialDay(26, 0, 204);
    const QColor initialNight(12, 34, 56);
    QVERIFY(map.setCoordinateGrid(true, QStringLiteral("builtin:dms"), 5, 15, true,
                                  initialDay, initialNight));
    QSignalSpy changed(&map, &MapView::coordinateGridChanged);
    QVERIFY(changed.isValid());

    const auto formats = map.coordinateGridFormats();
    QVERIFY(!map.setCoordinateGrid(false, QStringLiteral("epsg:0"), 2, 18, false,
                                   Qt::red, Qt::green));
    QCOMPARE(changed.count(), 0);
    QCOMPARE(map.coordinateGridFormats(), formats);
    QVERIFY(map.coordinateGridEnabled());
    QCOMPARE(map.coordinateGridFormat(), QStringLiteral("builtin:dms"));
    QCOMPARE(map.coordinateGridMinimum(), 5);
    QCOMPARE(map.coordinateGridMaximum(), 15);
    QVERIFY(map.coordinateGridCentered());
    QCOMPARE(map.coordinateGridDayColor(), initialDay);
    QCOMPARE(map.coordinateGridNightColor(), initialNight);

    const QColor updatedDay(80, 90, 100);
    const QColor updatedNight(110, 120, 130);
    QVERIFY(map.setCoordinateGrid(false, QStringLiteral("builtin:ddd"), 2, 18, false,
                                  updatedDay, updatedNight));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(map.coordinateGridFormats(), formats);
    QVERIFY(!map.coordinateGridEnabled());
    QCOMPARE(map.coordinateGridFormat(), QStringLiteral("builtin:ddd"));
    QCOMPARE(map.coordinateGridMinimum(), 2);
    QCOMPARE(map.coordinateGridMaximum(), 18);
    QVERIFY(!map.coordinateGridCentered());
    QCOMPARE(map.coordinateGridDayColor(), updatedDay);
    QCOMPARE(map.coordinateGridNightColor(), updatedNight);

    QVERIFY(map.setCoordinateGrid(false, QStringLiteral("builtin:ddd"), 2, 18, false,
                                  updatedDay, updatedNight));
    QCOMPARE(changed.count(), 1);
}

void MapViewTest::projectsNativeCoordinateGrids()
{
    struct Control {
        int code;
        QPointF location;
        double toleranceMeters;
    };
    const Control controls[] = {
        {21781, {7.438632, 46.951082}, 2},
        {2056, {7.438632, 46.951082}, 2},
        {32635, {24.159547, 56.92607}, 1},
        {2193, {174.7762, -41.2866}, 3},
        {28992, {4.8952, 52.3702}, 3}
    };
    for (const auto &control : controls) {
        OsmAnd::GridConfiguration grid;
        QVERIFY2(ProjectedCoordinates::configureGrid(control.code, grid), qPrintable(QString::number(control.code)));
        const auto location31 = OsmAnd::Utilities::convertLatLonTo31({control.location.y(), control.location.x()});
        const auto projected = grid.getSecondaryGridLocation(location31);
        const QString expected = ProjectedCoordinates::format(control.code, control.location);
        const auto components = QString(expected).remove(u' ').split(u',');
        QCOMPARE(components.size(), 2);
        const auto expectedMetres = QPointF(components[0].toDouble(), components[1].toDouble());
        const QPointF metres(projected.x * 100000, projected.y * 100000);
        // Bern's old observatory is the Swiss grid origin in both systems.
        if (control.code == 21781)
            QVERIFY(QLineF(metres, QPointF(600000, 200000)).length() < control.toleranceMeters);
        if (control.code == 2056)
            QVERIFY(QLineF(metres, QPointF(2600000, 1200000)).length() < control.toleranceMeters);
        const auto delta = QLineF(expectedMetres, metres).length();
        QVERIFY2(delta < control.toleranceMeters,
                 qPrintable(QStringLiteral("EPSG:%1 differs from PROJ by %2 m").arg(control.code).arg(delta)));
        const QString coordinate = QStringLiteral("epsg:%1 %2, %3").arg(control.code)
            .arg(projected.x * 100000, 0, 'f', 2).arg(projected.y * 100000, 0, 'f', 2);
        const auto reconstructed = ProjectedCoordinates::parse(coordinate);
        QVERIFY(reconstructed);
        const auto reconstructed31 = OsmAnd::Utilities::convertLatLonTo31({reconstructed->y(), reconstructed->x()});
        QVERIFY2(OsmAnd::Utilities::distance31(location31, reconstructed31) < control.toleranceMeters,
                 qPrintable(coordinate));
    }

    OsmAnd::GridConfiguration grid;
    QVERIFY(!ProjectedCoordinates::configureGrid(3857, grid));
    QVERIFY(!ProjectedCoordinates::configureGrid(2263, grid)); // US survey feet
    QVERIFY(!ProjectedCoordinates::configureGrid(4326, grid));
    QVERIFY(!ProjectedCoordinates::configureGrid(999999, grid));
    QVERIFY(ProjectedCoordinates::search(QStringLiteral("3857"), {}, true).isEmpty());
}

void MapChromeTest::selectsUniqueProjectedGridFormats()
{
    const auto countId = [](const QVariantList &choices, const QString &id) {
        return std::count_if(choices.cbegin(), choices.cend(), [&id](const QVariant &choice) {
            return choice.toMap().value(QStringLiteral("id")).toString() == id;
        });
    };
    const auto bern = OsmAnd::Utilities::convertLatLonTo31({46.951082, 7.438632});
    MapView map;
    const QColor color(26, 0, 204);
    for (const auto &[alias, code] : {qMakePair(QStringLiteral("builtin:swiss_grid"), 21781),
                                      qMakePair(QStringLiteral("builtin:swiss_grid_plus"), 2056)}) {
        OsmAnd::GridConfiguration aliasGrid, nativeGrid;
        QVERIFY(MapViewPrivate::CoordinateGridFormats::configure(alias, aliasGrid));
        QVERIFY(ProjectedCoordinates::configureGrid(code, nativeGrid));
        const auto aliasPoint = aliasGrid.getSecondaryGridLocation(bern);
        const auto nativePoint = nativeGrid.getSecondaryGridLocation(bern);
        QCOMPARE(aliasPoint.x, nativePoint.x);
        QCOMPARE(aliasPoint.y, nativePoint.y);
        const auto id = QStringLiteral("epsg:%1").arg(code);
        QVERIFY(map.setCoordinateGrid(true, alias, 0, 22, false, color, color));
        QCOMPARE(map.coordinateGridFormat(), alias);
        QCOMPARE(countId(map.coordinateGridFormats(), id), 0);
        QVERIFY(map.setCoordinateGrid(true, QStringLiteral("EPSG:0%1").arg(code), 0, 22, false, color, color));
        QCOMPARE(map.coordinateGridFormat(), id);
        const auto choices = map.coordinateGridFormats();
        QCOMPARE(countId(choices, alias), 1);
        QCOMPARE(countId(choices, id), 1);
        QCOMPARE(countId(map.searchProjectedGridFormats(QString::number(code)), id), 0);
    }

    const auto choices = map.searchProjectedGridFormats(QStringLiteral("32635"));
    QCOMPARE(choices.size(), 1);
    QCOMPARE(choices.first().toMap().value(QStringLiteral("code")).toInt(), 32635);
}
