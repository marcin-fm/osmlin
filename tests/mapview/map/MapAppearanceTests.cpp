#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "search/ProjectedCoordinates.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapSession.h"
#include "settings/UnitFormatter.h"
#include "offline-maps/MapDownloads.h"
#include "plugins/BundledPlugins.h"
#include "desktop/PhonePalette.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QStandardPaths>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/Map/MapRendererTypes.h>
#include <OsmAndCore/GeoTiffCollection.h>
#include <OsmAndCore/Map/SqliteHeightmapTileProvider.h>
#include <OsmAndCore/Utilities.h>
#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void MapViewTest::previewAppTheme()
{
    const auto preview = qgetenv("OSMLIN_BREEZE_PREVIEW");
    if (preview.isEmpty())
        QSKIP("Requires a Breeze preview");
    QVERIFY(preview == "dark" || preview == "light");
    const auto scheme = preview == "dark" ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light;
    qInfo() << "preview" << preview << "hint" << QGuiApplication::styleHints()->colorScheme()
            << "owned" << EffectiveColorScheme::owned();
    QCOMPARE(EffectiveColorScheme::owned(), scheme);
    const auto path = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
        preview == "dark" ? QStringLiteral("color-schemes/BreezeDark.colors")
                          : QStringLiteral("color-schemes/BreezeLight.colors"));
    QVERIFY(!path.isEmpty());
    QCOMPARE(QGuiApplication::palette(), KColorScheme::createApplicationPalette(KSharedConfig::openConfig(path)));
    MapView map;
    map.setPalette(MapView::AppTheme);
    QCOMPARE(map.nightColors(), preview == "dark");
    map.setPalette(MapView::Day);
    QVERIFY(!map.nightColors());
    map.setPalette(MapView::Night);
    QVERIFY(map.nightColors());
}

void MapViewTest::effectiveAppTheme()
{
    if (!qgetenv("OSMLIN_BREEZE_PREVIEW").isEmpty())
        QSKIP("Requires an unmanaged initial palette");
    const auto lightPath = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
        QStringLiteral("color-schemes/BreezeLight.colors"));
    const auto darkPath = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
        QStringLiteral("color-schemes/BreezeDark.colors"));
    QVERIFY(!lightPath.isEmpty());
    QVERIFY(!darkPath.isEmpty());
    const auto palette = QGuiApplication::palette();
    const auto schemePath = qApp->property("KDE_COLOR_SCHEME_PATH");
    auto restore = qScopeGuard([&] {
        qApp->setProperty("KDE_COLOR_SCHEME_PATH", schemePath);
        QGuiApplication::setPalette(palette);
    });
    QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Unknown);
    const bool platformNight = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    MapView map;
    map.setPalette(MapView::AppTheme);
    QCOMPARE(map.nightColors(), platformNight);
    QSignalSpy changes(&map, &MapView::nightColorsChanged);
    {
        PhonePalette controller(nullptr, {}, true);
        controller.updatePortal(QVariant::fromValue(uint(1)));
        QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Dark);
        QCOMPARE(QGuiApplication::palette(), KColorScheme::createApplicationPalette(KSharedConfig::openConfig(darkPath)));
        QVERIFY(map.nightColors());
        QCOMPARE(changes.size(), 1);
        controller.updatePortal(QVariant::fromValue(uint(1)));
        QCOMPARE(changes.size(), 1);
        map.setPalette(MapView::Day);
        QVERIFY(!map.nightColors());
        controller.updatePortal(QVariant::fromValue(uint(2)));
        QCOMPARE(QGuiApplication::palette(), KColorScheme::createApplicationPalette(KSharedConfig::openConfig(lightPath)));
        QVERIFY(!map.nightColors());
        map.setPalette(MapView::Night);
        QVERIFY(map.nightColors());
        controller.updatePortal(QVariant::fromValue(uint(1)));
        QVERIFY(map.nightColors());
        map.setPalette(MapView::AppTheme);
        QVERIFY(map.nightColors());
        controller.updatePortal(QVariant::fromValue(uint(2)));
        QVERIFY(!map.nightColors());
        controller.updatePortal(QVariant::fromValue(uint(1)));
        QVERIFY(map.nightColors());
    }
    QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Unknown);
    QCOMPARE(map.nightColors(), platformNight);
}

void MapViewTest::portalAppTheme()
{
    if (!qEnvironmentVariableIsSet("OSMLIN_TEST_MOCK_SCHEME_PORTAL"))
        QSKIP("Requires a private session bus");
    const auto palette = QGuiApplication::palette();
    const auto schemePath = qApp->property("KDE_COLOR_SCHEME_PATH");
    auto restore = qScopeGuard([&] {
        qApp->setProperty("KDE_COLOR_SCHEME_PATH", schemePath);
        QGuiApplication::setPalette(palette);
    });
    auto bus = QDBusConnection::sessionBus();
    QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.portal.Desktop")));
    MockAppearancePortal portal;
    QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), &portal,
                               QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    auto cleanup = qScopeGuard([&] {
        bus.unregisterObject(QStringLiteral("/org/freedesktop/portal/desktop"));
        bus.unregisterService(QStringLiteral("org.freedesktop.portal.Desktop"));
    });
    const bool platformNight = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    MapView map;
    map.setPalette(MapView::AppTheme);
    {
        PhonePalette controller(nullptr, {}, true);
        QTRY_COMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Dark);
        QVERIFY(map.nightColors());
        emit portal.SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                                   QStringLiteral("color-scheme"), QDBusVariant(uint(2)));
        QTRY_COMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Light);
        QVERIFY(!map.nightColors());
        emit portal.SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                                   QStringLiteral("color-scheme"), QDBusVariant(uint(0)));
        if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Unknown)
            QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Light);
    }
    QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Unknown);
    QCOMPARE(map.nightColors(), platformNight);
}

void MapViewTest::missingBreezeScheme()
{
    if (!qgetenv("OSMLIN_BREEZE_PREVIEW").isEmpty())
        QSKIP("Requires an unmanaged initial palette");
    const auto oldDirs = qgetenv("XDG_DATA_DIRS");
    const auto oldHome = qgetenv("XDG_DATA_HOME");
    QTemporaryDir empty;
    QVERIFY(empty.isValid());
    qputenv("XDG_DATA_DIRS", empty.path().toUtf8());
    qputenv("XDG_DATA_HOME", empty.path().toUtf8());
    auto restore = qScopeGuard([&] {
        if (oldDirs.isNull()) qunsetenv("XDG_DATA_DIRS"); else qputenv("XDG_DATA_DIRS", oldDirs);
        if (oldHome.isNull()) qunsetenv("XDG_DATA_HOME"); else qputenv("XDG_DATA_HOME", oldHome);
    });
    QVERIFY(QStandardPaths::locate(QStandardPaths::GenericDataLocation,
        QStringLiteral("color-schemes/BreezeDark.colors")).isEmpty());
    MapView map;
    map.setPalette(MapView::AppTheme);
    const auto before = map.nightColors();
    QSignalSpy changes(&map, &MapView::nightColorsChanged);
    PhonePalette controller(nullptr, {}, true);
    controller.updatePortal(QVariant::fromValue(uint(1)));
    QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Unknown);
    QCOMPARE(map.nightColors(), before);
    QCOMPARE(changes.size(), 0);
}

void MapViewTest::nativePaletteFallback()
{
    if (!qgetenv("OSMLIN_BREEZE_PREVIEW").isEmpty())
        QSKIP("Requires an unmanaged initial palette");
    const auto original = QGuiApplication::palette();
    auto restore = qScopeGuard([&] { QGuiApplication::setPalette(original); });
    QPalette platform = original;
    platform.setColor(QPalette::Window, QColor("#fafafa"));
    QGuiApplication::setPalette(platform);
    const bool platformNight = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    MapView map;
    map.setPalette(MapView::AppTheme);
    PhonePalette controller(nullptr, [&platform] { QGuiApplication::setPalette(platform); });
    controller.updatePortal(QVariant::fromValue(uint(1)));
    QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Dark);
    QVERIFY(map.nightColors());
    controller.updatePortal(QVariant::fromValue(uint(0)));
    QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Unknown);
    QCOMPARE(map.nightColors(), platformNight);
}

namespace {
bool hasNightMapColors(const QImage &image)
{
    if (image.isNull())
        return false;
    int dark = 0;
    for (int y = 0; y < image.height(); y += 3)
        for (int x = 0; x < image.width(); x += 3) {
            const auto pixel = image.pixel(x, y);
            if (qGray(pixel) < 120)
                ++dark;
        }
    return dark > ((image.height() + 2) / 3) * ((image.width() + 2) / 3) / 2;
}
}

void MapViewTest::describesDesktopMapModesWithTouch()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 1000}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setPalette(MapView::Day);
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);

    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const QString &name) {
        QQuickItem *control = nullptr;
        QTRY_VERIFY((control = sceneItem(window->contentItem(), name)) && control->isVisible());
        const QPoint point = sceneCenter(control);
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(QStringLiteral("openMapMode"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("mapModeDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *description = sceneItem(window->contentItem(), QStringLiteral("desktopMapModeDescription"));
    QVERIFY(description && description->isVisible());
    QCOMPARE(description->property("text").toString(),
             QStringLiteral("Always displays the map in a light theme, ideal for daytime visibility."));
    saveScreenshot(window, QStringLiteral("desktop-map-mode-day-description.png"));
    tap(QStringLiteral("mapMode4"));
    QCOMPARE(description->property("text").toString(),
             QStringLiteral("Uses the device's light sensor to toggle between light and dark themes according to ambient light levels."));
    saveScreenshot(window, QStringLiteral("desktop-map-mode-sensor-description.png"));
    QCOMPARE(map->palette(), MapView::Day);
    tap(QStringLiteral("cancelMapMode"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(map->palette(), MapView::Day);
}

void MapViewTest::switchesMapModeWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                     {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window);
        if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
            window->showMaximized();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        QSignalSpy nightChanges(map, &MapView::nightColorsChanged);
        MapSession session(*map, settings, &profiles);
        const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
        const QPointF location(24.159547, 56.92607);
        map->restoreMaps({fixture}, location, 16);
        QTRY_COMPARE(map->zoom(), 16);
        QTRY_VERIFY(hasMapDetail(mapImage(window)));
        QVERIFY(!hasNightMapColors(mapImage(window)));

        auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(action);
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
        auto *touch = QTest::createTouchDevice();
        const auto tapModeControl = [&](const QString &name) {
            QQuickItem *item = nullptr;
            QTRY_VERIFY((item = sceneItem(window->contentItem(), name)) && item->isVisible());
            const auto point = sceneCenter(item);
            QTest::touchEvent(window, touch).press(0, point, window);
            QTest::touchEvent(window, touch).release(0, point, window);
        };
        auto *modeDialog = window->findChild<QObject *>(QStringLiteral("mapModeDialog"));
        QVERIFY(modeDialog);
        for (int attempt = 0; attempt < 3; ++attempt) {
            tapModeControl(QStringLiteral("openMapMode"));
            QTRY_VERIFY(modeDialog->property("opened").toBool());
            tapModeControl(QStringLiteral("cancelMapMode"));
            QTRY_VERIFY(!modeDialog->property("visible").toBool());
            QCOMPARE(map->palette(), MapView::Day);
        }
        tapModeControl(QStringLiteral("openMapMode"));
        QTRY_VERIFY(modeDialog->property("opened").toBool());
        auto *applyMode = sceneItem(window->contentItem(), QStringLiteral("applyMapMode"));
        QVERIFY(applyMode && !applyMode->isEnabled());
        auto *preview = sceneItem(window->contentItem(), QStringLiteral("mapModePreview"));
        QVERIFY(preview && preview->isVisible() && preview->width() > 0 && preview->height() > 0);
        auto *description = sceneItem(window->contentItem(), QStringLiteral("compactMapModeDescription"));
        QVERIFY(description && description->isVisible());
        QCOMPARE(description->property("text").toString(),
                 QStringLiteral("Always displays the map in a light theme, ideal for daytime visibility."));
        const auto previewImage = [&] {
            const auto frame = window->grabWindow();
            const auto topLeft = preview->mapToScene({0, 0});
            const auto bottomRight = preview->mapToScene({preview->width(), preview->height()});
            const auto ratio = frame.devicePixelRatio();
            return frame.copy(QRectF(topLeft * ratio, bottomRight * ratio).toAlignedRect());
        };
        QTRY_VERIFY(hasMapDetail(previewImage()));
        const auto dayPreview = previewImage();
        nightChanges.clear();
        tapModeControl(QStringLiteral("mapMode1"));
        QCOMPARE(description->property("text").toString(),
                 QStringLiteral("Always displays the map in a dark theme, suited for nighttime or low-light conditions."));
        QCOMPARE(map->palette(), MapView::Day);
        QVERIFY(map->nightColors());
        QCOMPARE(map->property("nightColors").toBool(), true);
        QCOMPARE(nightChanges.size(), 1);
        QTRY_VERIFY(hasNightMapColors(previewImage()));
        QTRY_VERIFY(previewImage() != dayPreview);
        QVERIFY(applyMode->isEnabled());
        saveScreenshot(window, QStringLiteral("phone-map-mode-preview-night.png"));
        tapModeControl(QStringLiteral("mapMode2"));
        QCOMPARE(map->palette(), MapView::Day);
        tapModeControl(QStringLiteral("mapMode3"));
        QCOMPARE(description->property("text").toString(),
                 QStringLiteral("Automatically switches between day and night themes based on local sunrise and sunset times."));
        QCOMPARE(map->palette(), MapView::Day);
        tapModeControl(QStringLiteral("mapMode4"));
        QCOMPARE(map->palette(), MapView::Day);
        tapModeControl(QStringLiteral("cancelMapMode"));
        QCOMPARE(map->palette(), MapView::Day);
        QVERIFY(!map->nightColors());
        QCOMPARE(map->property("nightColors").toBool(), false);
        tapModeControl(QStringLiteral("openMapMode"));
        tapModeControl(QStringLiteral("mapMode1"));
        profiles.setActive(QStringLiteral("bicycle"));
        QTRY_VERIFY(!window->findChild<QObject *>(QStringLiteral("mapModeDialog"))->property("visible").toBool());
        QCOMPARE(map->palette(), MapView::Automatic);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map->palette(), MapView::Day);
        tapModeControl(QStringLiteral("openMapMode"));
        tapModeControl(QStringLiteral("mapMode1"));
        tapModeControl(QStringLiteral("applyMapMode"));
        QTRY_COMPARE(map->palette(), MapView::Night);
        auto *contours = sceneItem(window->contentItem(), QStringLiteral("contourZoom"));
        QVERIFY(contours && contours->isVisible());
        const auto contourPoint = sceneCenter(contours);
        QTest::touchEvent(window, touch).press(0, contourPoint, window);
        QTest::touchEvent(window, touch).release(0, contourPoint, window);
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("contourZoom13")));
        const auto contourZoomPoint = sceneCenter(sceneItem(window->contentItem(), QStringLiteral("contourZoom13")));
        QTest::touchEvent(window, touch).press(0, contourZoomPoint, window);
        QTest::touchEvent(window, touch).release(0, contourZoomPoint, window);
        QTRY_COMPARE(map->contourZoom(), 13);
        map->setContourZoom(17);
        QCOMPARE(map->contourZoom(), 13);
        auto *list = sceneItem(window->contentItem(), QStringLiteral("mapConfigurationList"));
        QVERIFY(list);
        const QPoint scrollStart = list->mapToScene({list->width() * 0.6, list->height() - 70}).toPoint();
        const QPoint scrollEnd = scrollStart - QPoint(0, 360);
        QTest::touchEvent(window, touch).press(0, scrollStart, window);
        QTest::touchEvent(window, touch).move(0, scrollStart - QPoint(0, 160), window);
        QTest::touchEvent(window, touch).move(0, scrollEnd, window);
        QTest::touchEvent(window, touch).release(0, scrollEnd, window);
        QTRY_VERIFY(!list->property("moving").toBool());
    list->setProperty("contentY", list->property("originY").toReal()
        + list->property("contentHeight").toReal() - list->height());
    const auto details = [&] { return sceneItem(window->contentItem(), QStringLiteral("mapAttributes-details")); };
    QTRY_VERIFY(details() && details()->isVisible());
    saveScreenshot(window, QStringLiteral("phone-configure-map.png"));
    const auto detailsPoint = sceneCenter(details());
        QVERIFY(QRect(QPoint(), window->size()).contains(detailsPoint));
        QTest::touchEvent(window, touch).press(0, detailsPoint, window);
        QTest::touchEvent(window, touch).release(0, detailsPoint, window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("mapRenderAttributesDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *moreDetails = sceneItem(window->contentItem(), QStringLiteral("moreDetailed"));
    QVERIFY(moreDetails && moreDetails->isVisible());
    const auto controlPoint = sceneCenter(moreDetails);
    QVERIFY(QRect(QPoint(), window->size()).contains(controlPoint));
    QTest::touchEvent(window, touch).press(0, controlPoint, window);
    QTest::touchEvent(window, touch).release(0, controlPoint, window);
    QTRY_COMPARE(map->renderAttributes().value(QStringLiteral("moreDetailed")).toString(), QStringLiteral("true"));
    saveScreenshot(window, QStringLiteral("phone-map-details.png"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close);
        QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(hasNightMapColors(mapImage(window)));
        QCOMPARE(map->zoom(), 16);
        QVERIFY(QLineF(map->center(), location).length() < 0.00001);
        saveScreenshot(window, QStringLiteral("phone-night.png"));
    }
    MapView restored;
    MapSession session(restored, settings);
    QCOMPARE(restored.palette(), MapView::Night);
    QCOMPARE(restored.contourZoom(), 13);
    QCOMPARE(restored.renderAttributes().value(QStringLiteral("moreDetailed")).toString(), QStringLiteral("true"));
}

void MapViewTest::showsCoordinateGridWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("grid.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const QString format = QStringLiteral("epsg:32635");
    const QColor day(26, 0, 204);
    const QColor night(226, 31, 170);
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                     {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings, &profiles);
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        auto *touch = QTest::createTouchDevice();
        const auto tap = [&](const char *name) {
            auto *control = item(name);
            QVERIFY(control && control->isVisible());
            const auto point = sceneCenter(control);
            QTest::touchEvent(window, touch).press(0, point, window);
            QTest::touchEvent(window, touch).release(0, point, window);
        };

        map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
        QTRY_COMPARE(map->zoom(), 16);
        QTRY_VERIFY(hasMapDetail(mapImage(window)));
        QVERIFY(!map->coordinateGridEnabled());
        QVERIFY(!showsTrack(window->grabWindow(), day.rgb()));

        auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(item("mapConfigurationList"));
        auto *list = item("mapConfigurationList");
        const auto entries = list->property("model").toList();
        int gridIndex = 0;
        while (gridIndex < entries.size()
               && !entries.at(gridIndex).toMap().value(QStringLiteral("coordinateGrid")).toBool())
            ++gridIndex;
        QVERIFY(gridIndex < entries.size());
        QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex",
            Q_ARG(int, gridIndex), Q_ARG(int, 2))); // ListView.Center
        window->grabWindow();
        QTRY_VERIFY(item("coordinateGrid") && item("coordinateGrid")->isVisible()
                    && QRect(QPoint(), window->size()).contains(sceneCenter(item("coordinateGrid"))));
        tap("coordinateGrid");
        QTRY_VERIFY(item("showCoordinateGrid"));
        tap("showCoordinateGrid");
        tap("coordinateGridFormat");
        auto *formatPopup = item("coordinateGridFormat")->property("popup").value<QObject *>();
        QVERIFY(formatPopup);
        QTRY_VERIFY(formatPopup->property("opened").toBool());
        QTRY_VERIFY(item("coordinateGridFormatbuiltin:dms"));
        tap("coordinateGridFormatbuiltin:dms");
        QTRY_VERIFY(!formatPopup->property("visible").toBool());
        QTRY_VERIFY(item("showCoordinateGrid")->property("checked").toBool());
        QTRY_COMPARE(item("coordinateGridFormat")->property("currentValue").toString(), QStringLiteral("builtin:dms"));
        tap("browseProjectedGridFormats");
        auto *picker = window->findChild<QObject *>(QStringLiteral("projectedFormatsDialog"));
        QVERIFY(picker);
        QTRY_VERIFY(picker->property("opened").toBool());
        QTRY_VERIFY(item("projectedFormatQuery") && item("projectedFormatQuery")->isVisible());
        QTRY_VERIFY(item("projectedFormatQuery")->hasActiveFocus());
        for (const auto key : {Qt::Key_3, Qt::Key_2, Qt::Key_6, Qt::Key_3})
            QTest::keyClick(window, key);
        auto *results = item("projectedFormatResults");
        QVERIFY(results);
        QTRY_VERIFY(item("projectedFormat-32630") && !results->property("atYEnd").toBool());
        saveScreenshot(window, QStringLiteral("phone-projected-format-initial.png"));
        const auto start = results->mapToScene({results->width() * 0.6, results->height() * 0.88}).toPoint();
        const auto end = results->mapToScene({results->width() * 0.6, results->height() * 0.12}).toPoint();
        for (int attempt = 0; attempt < 18 && !results->property("atYEnd").toBool(); ++attempt) {
            auto swipe = QTest::touchEvent(window, touch);
            swipe.press(0, start, window).commit();
            for (int step = 1; step <= 8; ++step) {
                QTest::qWait(16);
                swipe.move(0, start + (end - start) * step / 8, window).commit();
            }
            swipe.release(0, end, window).commit();
            QTRY_VERIFY(!results->property("moving").toBool());
        }
        QVERIFY(results->property("atYEnd").toBool());
        saveScreenshot(window, QStringLiteral("phone-projected-format-bottom.png"));
        tap("projectedFormatQuery");
        QTest::keyClick(window, Qt::Key_5);
        QCOMPARE(item("projectedFormatQuery")->property("text").toString(), QStringLiteral("32635"));
        QTRY_COMPARE(results->property("count").toInt(), 1);
        QTRY_VERIFY(item("projectedFormat-32635") && item("projectedFormat-32635")->isVisible());
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(results->hasActiveFocus());
        QTRY_VERIFY(item("projectedFormat-32635")->property("keyboardCurrent").toBool());
        saveScreenshot(window, QStringLiteral("phone-projected-format-keyboard.png"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!picker->property("visible").toBool());
        QTRY_COMPARE(item("coordinateGridFormat")->property("currentValue").toString(), format);
        saveScreenshot(window, QStringLiteral("phone-coordinate-grid-settings.png"));
        tap("applyCoordinateGrid");
        QTRY_VERIFY(map->coordinateGridEnabled());
        QCOMPARE(map->coordinateGridFormat(), format);

        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(showsTrack(window->grabWindow(), day.rgb()));
        saveScreenshot(window, QStringLiteral("phone-coordinate-grid.png"));

        QVERIFY(!map->setCoordinateGrid(true, QStringLiteral("epsg:0"), 0, 22, false, day, day));
        QVERIFY(!map->setCoordinateGrid(true, format, 18, 12, false, day, day));
        QVERIFY(!map->setCoordinateGrid(true, format, 0, 22, false, {}, day));
        QCOMPARE(map->coordinateGridFormat(), format);
        QVERIFY(map->setCoordinateGrid(true, format, 18, 22, true, day, night));
        QTRY_VERIFY(!showsTrack(window->grabWindow(), day.rgb()));
        QVERIFY(map->setCoordinateGrid(true, format, 15, 20, true, day, night));
        map->setPalette(MapView::Night);
        QTRY_VERIFY(showsTrack(window->grabWindow(), night.rgb()));
        profiles.setActive(QStringLiteral("bicycle"));
        QVERIFY(!map->coordinateGridEnabled());
        QTRY_VERIFY(!showsTrack(window->grabWindow(), night.rgb()));
        profiles.setActive(QStringLiteral("default"));
        QVERIFY(map->coordinateGridEnabled());
        QTRY_VERIFY(showsTrack(window->grabWindow(), night.rgb()));
    }

    MapView restored;
    MapSession session(restored, settings, &profiles);
    QVERIFY(restored.coordinateGridEnabled());
    QCOMPARE(restored.coordinateGridFormat(), format);
    QCOMPARE(restored.coordinateGridMinimum(), 15);
    QCOMPARE(restored.coordinateGridMaximum(), 20);
    QVERIFY(restored.coordinateGridCentered());
    QCOMPARE(restored.coordinateGridNightColor(), night);
}

void MapViewTest::radiusRulerTouchAndState()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("radius.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->restoreMaps({testMap()}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    const auto tap = [&, touch = QTest::createTouchDevice()](const QString &name) {
        QTRY_VERIFY(item(name) && item(name)->isVisible());
        QVERIFY(!window->grabWindow().isNull());
        QTRY_VERIFY(item(name) && item(name)->isVisible());
        const auto point = sceneCenter(item(name));
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    tap(QStringLiteral("configureMapWidgets"));
    waitForLayers(window);
    auto *page = item(QStringLiteral("widgetsPage"));
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QObject *>();
    QVERIFY(scroll);
    auto *check = item(QStringLiteral("showWidget-radius_ruler"));
    QVERIFY(check);
    const auto y = check->mapToItem(qobject_cast<QQuickItem *>(scroll), QPointF()).y();
    QVERIFY(scroll->setProperty("contentY", scroll->property("contentY").toReal() + y - 100));
    tap(QStringLiteral("showWidget-radius_ruler"));
    QTRY_VERIFY(item(QStringLiteral("showWidget-radius_ruler"))
                && item(QStringLiteral("showWidget-radius_ruler"))->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(page, "closeRequested"));
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(item(QStringLiteral("profilesPage")), "closeRequested"));
    waitForLayers(window);
    QTRY_VERIFY(item(QStringLiteral("radiusRulerLayer")) && item(QStringLiteral("radiusRulerLayer"))->isVisible());
    auto *layer = item(QStringLiteral("radiusRulerLayer"));
    QVERIFY(layer->property("spacing").toDouble() > 0);
    QVERIFY(layer->property("roundedDistance").toDouble() > 0);
    saveScreenshot(window, QStringLiteral("phone-radius-ruler-before-touch.png"));
    auto *mapPage = item(QStringLiteral("mainMapPage"));
    QVERIFY(mapPage);
    if (mapPage->property("compactMapChrome").toBool()) {
        auto *rulerButton = item(QStringLiteral("mapWidget-radius_ruler"));
        auto *compass = item(QStringLiteral("mapCompass"));
        QVERIFY(rulerButton && compass && compass->isVisible());
        QVERIFY(rulerButton->mapToScene(QPointF()).y()
                >= compass->mapToScene(QPointF(0, compass->height())).y());
    }
    tap(QStringLiteral("mapWidget-radius_ruler"));
    QTRY_COMPARE(profiles.radiusRulerMode(), 1);
    tap(QStringLiteral("mapWidget-radius_ruler"));
    QTRY_COMPARE(profiles.radiusRulerMode(), 2);
    QVERIFY(item(QStringLiteral("radiusRulerCenter"))->isVisible());
    tap(QStringLiteral("mapWidget-radius_ruler"));
    QTRY_COMPARE(profiles.radiusRulerMode(), 0);
    profiles.setRadiusRulerMode(1);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.radiusRulerMode(), 0);
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(profiles.radiusRulerMode(), 1);
    saveScreenshot(window, QStringLiteral("phone-radius-ruler.png"));
}

void MapViewTest::measuresDistanceByTap()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("ruler.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    auto *device = new TestPositionSource;
    MapLocation location(device);
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                     {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                     {QStringLiteral("location"), QVariant::fromValue(&location)}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings, &profiles);
        const QPointF center(24.159547, 56.92607);
        map->restoreMaps({testMap()}, center, 16);
        QTRY_COMPARE(map->zoom(), 16);
        QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 15000);

        auto *touch = QTest::createTouchDevice();
        const auto tap = [&](const QPoint &point) {
            QTest::touchEvent(window, touch).press(0, point, window);
            QTest::touchEvent(window, touch).release(0, point, window);
        };
        const auto twoFingerTap = [&](const QPoint &first, const QPoint &second) {
            QTest::touchEvent(window, touch).press(0, first, window).press(1, second, window);
            QTest::touchEvent(window, touch).release(0, first, window).release(1, second, window);
        };
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        const auto screenCenter = sceneCenter(map);
        const auto first = screenCenter - QPoint(72, 10);
        const auto second = screenCenter + QPoint(76, 24);
        QVERIFY(!map->distanceByTap());
        twoFingerTap(first, second);
        QTRY_COMPARE(map->zoom(), 15);
        QCOMPARE(map->rulerDistance(), 0.0);

        auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(item("mapConfigurationList"));
        auto *list = item("mapConfigurationList");
        const auto initialY = list->property("contentY").toReal();
        const auto inViewport = [&] {
            auto *target = item("distanceByTap");
            if (!target || !target->isVisible())
                return false;
            const auto center = target->mapToItem(list, {target->width() / 2, target->height() / 2});
            return list->contains(center) && QRectF(QPointF(), QSizeF(window->size())).contains(target->mapToScene({target->width() / 2, target->height() / 2}));
        };
        const QPoint bottom = list->mapToScene({list->width() * 0.6, list->height() * 0.8}).toPoint();
        const QPoint top = list->mapToScene({list->width() * 0.6, list->height() * 0.3}).toPoint();
        for (int swipe = 0; swipe < 10 && !inViewport(); ++swipe) {
            auto sequence = QTest::touchEvent(window, touch);
            sequence.press(0, bottom, window).commit();
            for (int step = 1; step <= 12; ++step) {
                QTest::qWait(20);
                sequence.move(0, bottom + (top - bottom) * step / 12, window).commit();
            }
            sequence.release(0, top, window).commit();
            QTest::qWait(500);
            QTRY_VERIFY(!list->property("moving").toBool());
        }
        QVERIFY(list->property("contentY").toReal() > initialY);
        QVERIFY(inViewport());
        tap(sceneCenter(item("distanceByTap")));
        auto *dialog = window->findChild<QObject *>(QStringLiteral("distanceByTapDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(item("showDistanceByTap"));
        QVERIFY(!item("distanceByTapTextSize")->isEnabled());
        tap(sceneCenter(item("showDistanceByTap")));
        QTRY_VERIFY(map->distanceByTap());
        QVERIFY(item("distanceByTapTextSize")->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
        waitForLayers(window);

        // A single tap without a location is a normal map tap.
        tap(first);
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        QCOMPARE(map->rulerDistance(), 0.0);
        twoFingerTap(first, second);
        QTRY_VERIFY(map->rulerDistance() > 0);
        const double twoFingerDistance = map->rulerDistance();
        const auto sceneStart = map->mapToScene(map->rulerStart());
        const auto sceneEnd = map->mapToScene(map->rulerEnd());
        QVERIFY((QLineF(sceneStart, first).length() < 3 && QLineF(sceneEnd, second).length() < 3)
                || (QLineF(sceneStart, second).length() < 3 && QLineF(sceneEnd, first).length() < 3));
        QCOMPARE(map->zoom(), 15);
        QTRY_VERIFY(item("tapDistanceRuler") && item("tapDistanceRuler")->isVisible());
        QCOMPARE(item("tapDistanceLabel")->property("text").toString(),
                 UnitFormatter::distance(twoFingerDistance, profiles.distanceUnit()));
        saveScreenshot(window, QStringLiteral("phone-distance-by-tap.png"));
        QTRY_COMPARE_WITH_TIMEOUT(map->rulerDistance(), 0.0, 5000);

        QVERIFY(location.startUpdates());
        device->report(center, 1);
        tap(second);
        QTRY_VERIFY(map->rulerDistance() > 0 && map->rulerDistance() < twoFingerDistance);
        const auto pinchCenter = sceneCenter(map) - QPoint(0, 100);
        QTest::touchEvent(window, touch).press(0, pinchCenter - QPoint(30, 0), window)
                                       .press(1, pinchCenter + QPoint(30, 0), window);
        QTest::touchEvent(window, touch).move(0, pinchCenter - QPoint(55, 0), window)
                                       .move(1, pinchCenter + QPoint(55, 0), window);
        QTest::touchEvent(window, touch).move(0, pinchCenter - QPoint(110, 0), window)
                                        .move(1, pinchCenter + QPoint(110, 0), window);
        QTRY_COMPARE_WITH_TIMEOUT(map->rulerDistance(), 0.0, 1500);
        QTest::touchEvent(window, touch).release(0, pinchCenter - QPoint(110, 0), window)
                                        .release(1, pinchCenter + QPoint(110, 0), window);
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        QCOMPARE(map->rulerDistance(), 0.0);

        map->setDistanceByTapLarge(true);
        profiles.setActive(QStringLiteral("bicycle"));
        QVERIFY(!map->distanceByTap());
        QVERIFY(!map->distanceByTapLarge());
        profiles.setActive(QStringLiteral("default"));
        QVERIFY(map->distanceByTap());
        QVERIFY(map->distanceByTapLarge());
    }

    MapView restored;
    MapSession session(restored, settings, &profiles);
    QVERIFY(restored.distanceByTap());
    QVERIFY(restored.distanceByTapLarge());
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
        const auto delta = QLineF(expectedMetres, {projected.x * 100000, projected.y * 100000}).length();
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
    const auto choices = ProjectedCoordinates::search(QStringLiteral("32635"), {}, true);
    QCOMPARE(choices.size(), 1);
    QCOMPARE(choices.first().toMap().value(QStringLiteral("code")).toInt(), 32635);
}

void MapViewTest::switchesMapAppearanceWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    profiles.setActive(QStringLiteral("car"));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)}
    });
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->setPalette(MapView::Day);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({base}, {24.159547, 56.92607}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{base});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    QTest::qWait(400);
    const auto original = mapImage(window);
    const auto center = map->center();
    const auto zoom = map->zoom();
    QVERIFY(!map->setMapAppearance(QStringLiteral("missing"), 100, 100));
    QVERIFY(!map->setMapAppearance(QStringLiteral("default"), 0, 100));
    QVERIFY(!map->setMapAppearance(QStringLiteral("default"), 100, 301));
    QCOMPARE(map->mapStyles().size(), 12);

    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const QString &name) {
        QQuickItem *item = nullptr;
        QTRY_VERIFY2((item = sceneItem(window->contentItem(), name)) && item->isVisible(), qPrintable(name));
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(QStringLiteral("mapAppearance"));
    auto *styleChoice = sceneItem(window->contentItem(), QStringLiteral("mapStyleChoice"));
    QVERIFY(styleChoice);
    const auto containsSkiStyle = [styleChoice] {
        const auto styles = styleChoice->property("model").toList();
        return std::any_of(styles.cbegin(), styles.cend(), [](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("id")).toString() == QLatin1String("skimap");
        });
    };
    QVERIFY(!containsSkiStyle());
    QVERIFY(plugins.setEnabled(QStringLiteral("skimaps.plugin"), true));
    QTRY_VERIFY(containsSkiStyle());
    QVERIFY(plugins.setEnabled(QStringLiteral("skimaps.plugin"), false));
    QTRY_VERIFY(!containsSkiStyle());
    QVERIFY(map->setMapAppearance(QStringLiteral("skimap"), 100, 100));
    QTRY_VERIFY(containsSkiStyle());
    QVERIFY(map->setMapAppearance(QStringLiteral("default"), 100, 100));
    QTRY_VERIFY(!containsSkiStyle());
    auto *preview = sceneItem(window->contentItem(), QStringLiteral("mapAppearancePreview"));
    QVERIFY(preview && preview->isVisible() && preview->width() > 0 && preview->height() > 0);
    tap(QStringLiteral("mapStyleChoice"));
    tap(QStringLiteral("mapStyle-topo"));
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    tap(QStringLiteral("mapMagnifier"));
    tap(QStringLiteral("mapMagnifier-125"));
    tap(QStringLiteral("mapTextScale"));
    tap(QStringLiteral("mapTextScale-150"));
    QTest::qWait(1500);
    saveScreenshot(window, QStringLiteral("phone-map-appearance-settings.png"));
    QCOMPARE(map->mapMagnifier(), 100);
    QCOMPARE(map->mapTextScale(), 100);
    QVERIFY(!map->previewMapAppearance(QStringLiteral("missing"), 100, 100));
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    QCOMPARE(settings.value(QStringLiteral("map/appearance/car/style"), QStringLiteral("default")).toString(),
             QStringLiteral("default"));
    auto *appearanceDialog = window->findChild<QObject *>(QStringLiteral("mapAppearanceDialog"));
    QVERIFY(appearanceDialog && QMetaObject::invokeMethod(appearanceDialog, "reject"));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("mapAppearanceDialog"))
                || !sceneItem(window->contentItem(), QStringLiteral("mapAppearanceDialog"))->isVisible());
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    QCOMPARE(map->mapMagnifier(), 100);
    QCOMPARE(map->mapTextScale(), 100);
    tap(QStringLiteral("mapAppearance"));
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_VERIFY(!appearanceDialog->property("visible").toBool());
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    profiles.setActive(QStringLiteral("car"));
    tap(QStringLiteral("mapAppearance"));
    tap(QStringLiteral("mapStyleChoice"));
    tap(QStringLiteral("mapStyle-topo"));
    tap(QStringLiteral("mapMagnifier"));
    tap(QStringLiteral("mapMagnifier-125"));
    tap(QStringLiteral("mapTextScale"));
    tap(QStringLiteral("mapTextScale-150"));
    tap(QStringLiteral("applyMapAppearance"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("topo"));
    QCOMPARE(map->mapMagnifier(), 125);
    QCOMPARE(map->mapTextScale(), 150);
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(hasMapDetail(mapImage(window)) && mapImage(window) != original);
    QTest::qWait(300);
    saveScreenshot(window, QStringLiteral("phone-topo-map.png"));
    const auto topo = mapImage(window);
    QCOMPARE(map->center(), center);
    QCOMPARE(map->zoom(), zoom);
    settings.setValue(QStringLiteral("map/appearance/bicycle/palette"), int(MapView::Day));
    profiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    QCOMPARE(map->mapMagnifier(), 100);
    QCOMPARE(map->mapTextScale(), 100);
    QCOMPARE(map->palette(), MapView::Day);
    QTRY_VERIFY(hasMapDetail(mapImage(window)) && mapImage(window) != topo);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(map->mapStyle(), QStringLiteral("topo"));

    MapView restored;
    MapSession restoredSession(restored, settings, &profiles);
    QCOMPARE(restored.mapStyle(), QStringLiteral("topo"));
    QCOMPARE(restored.mapMagnifier(), 125);
    QCOMPARE(restored.mapTextScale(), 150);
}

void MapViewTest::managesExternalMapStyles()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto installed = directory.filePath(QStringLiteral("rendering"));
    MapView view;
    view.setMapStyleDirectory(installed);
    const auto import = [&](const QString &fileName, const QByteArray &contents) {
        const auto path = directory.filePath(fileName);
        if (!MapDownloadFixtures::writeFile(path, contents))
            return QString();
        return view.importMapStyle(QUrl::fromLocalFile(path));
    };
    const QByteArray valid = R"(<renderingStyle name="Parent" depends="default">
        <renderingConstant name="testBackground" value="#cc3388"/>
        <renderingAttribute name="defaultColor"><case attrColorValue="$testBackground"/></renderingAttribute>
    </renderingStyle>)";
    QVERIFY(import(QStringLiteral("default.render.xml"), valid).isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"), "<renderingStyle>").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"),
                   R"(<renderingStyle><line><case seq="bad" tag="" value=""/></line></renderingStyle>)").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"), "<renderingStyle><apply/></renderingStyle>").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"),
                   R"(<renderingStyle depends="invalid"><line><case tag="" value=""/></line></renderingStyle>)").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"),
                   R"(<renderingStyle><renderingConstant name="a" value="$b"/><renderingConstant name="b" value="$a"/></renderingStyle>)").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"),
                   R"(<renderingStyle><renderingAttribute name="a"><case attrColorValue="$a"/></renderingAttribute></renderingStyle>)").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.addon.render.xml"), valid).isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"), R"(<renderingStyle addon="yes"/>)").isEmpty());
    const QByteArray child = R"(<renderingStyle name="Child" depends="Parent.render.xml"/>)";
    QVERIFY(import(QStringLiteral("Child.render.xml"), child).isEmpty());
    QCOMPARE(view.mapStyles().size(), 12);
    QVERIFY(!QFileInfo::exists(installed + QStringLiteral("/Invalid.render.xml")));
    QCOMPARE(import(QStringLiteral("Parent.render.xml"), valid), QStringLiteral("parent"));
    QVERIFY2(view.mapStyleError().isEmpty(), qPrintable(view.mapStyleError()));
    QCOMPARE(import(QStringLiteral("Child.render.xml"), child), QStringLiteral("child"));
    QVERIFY(view.isExternalMapStyle(QStringLiteral("child")));
    QVERIFY(!view.removeMapStyle(QStringLiteral("parent")));
    QVERIFY(view.mapStyleError().contains(QStringLiteral("parent")));
    QVERIFY(import(QStringLiteral("Parent.render.xml"), R"(<renderingStyle depends="child"/>)").isEmpty());
    QCOMPARE(view.mapStyles().size(), 14);
    QVERIFY(QFileInfo::exists(installed + QStringLiteral("/Parent.render.xml")));

    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    MapSession session(view, settings);
    QVERIFY(view.setMapAppearance(QStringLiteral("child"), 125, 150));
    const auto installedParent = installed + QStringLiteral("/Parent.render.xml");
    QFile parentBeforeFailure(installedParent);
    QVERIFY(parentBeforeFailure.open(QIODevice::ReadOnly));
    const auto parentBytesBeforeFailure = parentBeforeFailure.readAll();
    parentBeforeFailure.close();
    // A replacement that cannot resolve must not replace the installed file,
    // collection, or the user's currently selected style.
    QVERIFY(import(QStringLiteral("Parent.render.xml"),
                   R"(<renderingStyle depends="missing-style"><renderingAttribute name="defaultColor"><case attrColorValue="#000000"/></renderingAttribute></renderingStyle>)").isEmpty());
    QCOMPARE(view.mapStyle(), QStringLiteral("child"));
    QFile parentAfterFailure(installedParent);
    QVERIFY(parentAfterFailure.open(QIODevice::ReadOnly));
    QCOMPARE(parentAfterFailure.readAll(), parentBytesBeforeFailure);
    QVERIFY(view.mapStyles().size() == 14);
    // A broken sibling file must not hide valid styles on the next launch.
    QVERIFY(MapDownloadFixtures::writeFile(installed + QStringLiteral("/Broken.render.xml"),
                                          R"(<renderingStyle depends="nowhere"/>)"));
    MapView restored;
    restored.setMapStyleDirectory(installed);
    MapSession restoredSession(restored, settings);
    QCOMPARE(restored.mapStyle(), QStringLiteral("child"));
    QCOMPARE(restored.mapStyles().size(), 14);
    QVERIFY(restored.removeMapStyle(QStringLiteral("child")));
    QCOMPARE(restored.mapStyle(), QStringLiteral("default"));
    QCOMPARE(restored.mapMagnifier(), 125);
    QVERIFY(!QFileInfo::exists(installed + QStringLiteral("/Child.render.xml")));
    QVERIFY(restored.removeMapStyle(QStringLiteral("parent")));
    QVERIFY(!restored.removeMapStyle(QStringLiteral("default")));

    MapView blocked;
    blocked.setMapStyleDirectory(QStringLiteral("/dev/null/rendering"));
    QVERIFY(blocked.importMapStyle(QUrl::fromLocalFile(directory.filePath(QStringLiteral("Parent.render.xml")))).isEmpty());
    QCOMPARE(blocked.mapStyles().size(), 12);
}

void MapViewTest::appliesExternalMapStyleWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("rose-map.render.xml"));
    QVERIFY(MapDownloadFixtures::writeFile(source, R"(<renderingStyle name="Rose map" depends="default">
        <renderingAttribute name="defaultColor"><case attrColorValue="#cc3388"/></renderingAttribute>
    </renderingStyle>)"));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapStyleDirectory(directory.filePath(QStringLiteral("rendering")));
    map->restoreMaps({testMap()}, {24.159547, 56.92607}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        QQuickItem *item = nullptr;
        QTRY_VERIFY2((item = sceneItem(window->contentItem(), name)) && item->isVisible(), qPrintable(name));
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(QStringLiteral("mapAppearance"));
    auto *picker = window->findChild<QObject *>(QStringLiteral("mapStylePicker"));
    QVERIFY(picker);
    constexpr int dontUseNativeDialog = 0x00000008;
    QVERIFY(picker->setProperty("options", dontUseNativeDialog));
    QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    tap(QStringLiteral("importMapStyle"));
    QTRY_VERIFY(picker->property("visible").toBool());
    const auto controlWithText = [](auto &search, QQuickItem *item, const QString &text) -> QQuickItem * {
        if (item->isVisible() && item->property("text").toString() == text)
            return item;
        for (auto *child : item->childItems()) {
            if (auto *control = search(search, child, text))
                return control;
        }
        return nullptr;
    };
    const auto findEntry = [&]() -> QQuickItem * {
        for (auto *topLevel : QGuiApplication::topLevelWindows()) {
            if (auto *quick = qobject_cast<QQuickWindow *>(topLevel); quick && quick->isVisible()) {
                if (auto *entry = controlWithText(controlWithText, quick->contentItem(), QStringLiteral("rose-map.render.xml")))
                    return entry;
            }
        }
        return nullptr;
    };
    QTRY_VERIFY(findEntry());
    auto *entry = findEntry();
    auto *importWindow = entry->window();
    importWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(importWindow));
    QTest::mouseClick(importWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(entry));
    QTRY_COMPARE(picker->property("selectedFile").toUrl(), QUrl::fromLocalFile(source));
    auto *open = controlWithText(controlWithText, importWindow->contentItem(), QStringLiteral("Open"));
    QVERIFY(open);
    QTRY_VERIFY(open->isEnabled());
    QTest::mouseClick(importWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(open));
    QTRY_VERIFY2(map->isExternalMapStyle(QStringLiteral("rose-map")), qPrintable(map->mapStyleError()));
    QTRY_VERIFY(!picker->property("visible").toBool());
    QVERIFY(QTest::qWaitForWindowExposed(window));
    waitForLayers(window);
    auto *choice = sceneItem(window->contentItem(), QStringLiteral("mapStyleChoice"));
    QVERIFY(choice);
    QTRY_COMPARE(choice->property("currentText").toString(), QStringLiteral("Rose map"));
    saveScreenshot(window, QStringLiteral("phone-external-map-style-settings.png"));
    auto *apply = sceneItem(window->contentItem(), QStringLiteral("applyMapAppearance"));
    QVERIFY(apply && apply->isVisible() && apply->isEnabled());
    // The headless compositor can leave input focus on the closed file picker.
    // Invoke the button's activation after exercising the picker with real input.
    QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("rose-map"));
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    const auto hasRose = [window] {
        const auto image = mapImage(window);
        for (int y = 0; y < image.height(); y += 4) {
            for (int x = 0; x < image.width(); x += 4) {
                if (image.pixelColor(x, y) == QColor(QStringLiteral("#cc3388")))
                    return true;
            }
        }
        return false;
    };
    QTRY_VERIFY(hasRose());
    saveScreenshot(window, QStringLiteral("phone-external-map-style.png"));

    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    tap(QStringLiteral("mapAppearance"));
    auto *remove = sceneItem(window->contentItem(), QStringLiteral("removeMapStyle"));
    QVERIFY(remove && !remove->isEnabled());
    tap(QStringLiteral("mapStyleChoice"));
    tap(QStringLiteral("mapStyle-default"));
    tap(QStringLiteral("applyMapAppearance"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("default"));
    tap(QStringLiteral("mapAppearance"));
    tap(QStringLiteral("mapStyleChoice"));
    tap(QStringLiteral("mapStyle-rose-map"));
    auto *styleChoice = sceneItem(window->contentItem(), QStringLiteral("mapStyleChoice"));
    QVERIFY(styleChoice);
    auto *stylePopup = styleChoice->property("popup").value<QObject *>();
    QVERIFY(stylePopup);
    QTRY_COMPARE(styleChoice->property("currentValue").toString(), QStringLiteral("rose-map"));
    QTRY_VERIFY(!stylePopup->property("visible").toBool());
    QTRY_VERIFY(remove->isVisible() && remove->isEnabled());
    window->grabWindow();
    tap(QStringLiteral("removeMapStyle"));
    tap(QStringLiteral("confirmRemoveMapStyle"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("default"));
    QVERIFY(!map->isExternalMapStyle(QStringLiteral("rose-map")));
    QVERIFY(QFileInfo::exists(source));
}

void MapViewTest::rendersOfflineContourLines()
{
    const auto base = qEnvironmentVariable("OSMLIN_TEST_MONACO");
    const auto contours = qEnvironmentVariable("OSMLIN_TEST_CONTOURS");
    if (base.isEmpty() || contours.isEmpty())
        QSKIP("Set OSMLIN_TEST_MONACO and OSMLIN_TEST_CONTOURS to the regional standard and contour OBF files.");

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setContourZoom(0);
    const QList<QUrl> maps{QUrl::fromLocalFile(base), QUrl::fromLocalFile(contours)};
    map->restoreMaps(maps, {7.419, 43.738}, 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    QTest::qWait(400);
    const auto withoutContours = mapImage(window);
    saveScreenshot(window, QStringLiteral("phone-contours-off.png"));

    map->setContourZoom(11);
    QTRY_VERIFY(hasMapDetail(mapImage(window)) && mapImage(window) != withoutContours);
    QTest::qWait(400);
    const auto withContours = mapImage(window);
    QVERIFY(withContours != withoutContours);
    saveScreenshot(window, QStringLiteral("phone-contours-on.png"));

    map->setContourZoom(0);
    QTRY_COMPARE(mapImage(window), withoutContours);
}

void MapViewTest::readsGeoTiffElevation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("elevation.tif"));
    GDALAllRegister();
    const auto driver = GetGDALDriverManager()->GetDriverByName("GTiff");
    QVERIFY(driver);
    constexpr int width = 512;
    constexpr int margin = 16;
    constexpr double earthHalf = 20037508.342789244;
    constexpr double tileSpan = 2 * earthHalf / 512;
    constexpr double spacing = tileSpan / (width - 2 * margin);
    {
        std::unique_ptr<GDALDataset, decltype(&GDALClose)> file(
            driver->Create(QFile::encodeName(path).constData(), width, width, 1, GDT_Float32, nullptr), GDALClose);
        QVERIFY(file);
        OGRSpatialReference mercator;
        QCOMPARE(mercator.importFromEPSG(3857), OGRERR_NONE);
        char *projection = nullptr;
        QCOMPARE(mercator.exportToWkt(&projection), OGRERR_NONE);
        const auto freeProjection = qScopeGuard([&] { CPLFree(projection); });
        QCOMPARE(file->SetProjection(projection), CE_None);
        // Tile (256, 256) at zoom 9 starts at the Web Mercator origin.
        double transform[] = {-margin * spacing, spacing, 0, margin * spacing, 0, -spacing};
        QCOMPARE(file->SetGeoTransform(transform), CE_None);
        QVector<float> height(width * width);
        for (int y = 0; y < width; ++y)
            for (int x = 0; x < width; ++x)
                height[y * width + x] = 100.0f + x + y * 0.5f;
        QCOMPARE(file->GetRasterBand(1)->RasterIO(GF_Write, 0, 0, width, width, height.data(),
            width, width, GDT_Float32, 0, 0, nullptr), CE_None);
    }

    auto collection = std::make_shared<OsmAnd::GeoTiffCollection>(false);
    collection->addFile(path);
    constexpr uint32_t tileSize = 67;
    OsmAnd::SqliteHeightmapTileProvider provider(collection, tileSize);
    OsmAnd::IMapElevationDataProvider::Request request;
    request.tileId.x = 256;
    request.tileId.y = 256;
    request.zoom = OsmAnd::ZoomLevel9;
    std::shared_ptr<OsmAnd::IMapElevationDataProvider::Data> data;
    QVERIFY(provider.obtainElevationData(request, data, nullptr));
    QVERIFY(data);
    QCOMPARE(data->size, tileSize);
    QVERIFY(data->pRawData);
    float minimum = std::numeric_limits<float>::max();
    float maximum = std::numeric_limits<float>::lowest();
    for (uint32_t y = 0; y < data->size; ++y) {
        const auto row = reinterpret_cast<const float *>(
            reinterpret_cast<const char *>(data->pRawData) + y * data->rowLength);
        for (uint32_t x = 0; x < data->size; ++x) {
            QVERIFY(std::isfinite(row[x]));
            minimum = std::min(minimum, row[x]);
            maximum = std::max(maximum, row[x]);
        }
    }
    QVERIFY(minimum >= 100.0f);
    QVERIFY(maximum <= 867.0f);
    QVERIFY(maximum - minimum > 100.0f);
}

void MapViewTest::rendersTerrainOverlayWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto previousDataHome = qgetenv("XDG_DATA_HOME");
    const auto restoreDataHome = qScopeGuard([&] {
        if (previousDataHome.isNull())
            qunsetenv("XDG_DATA_HOME");
        else
            qputenv("XDG_DATA_HOME", previousDataHome);
    });
    qputenv("XDG_DATA_HOME", QFile::encodeName(directory.path()));
    const QDir data(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    QVERIFY(data.mkpath(QStringLiteral("color-palette")));
    const auto writePalette = [&data](const QString &name,
                                      const QByteArray &colors = QByteArray("0 230 20 180\n1000 230 20 180\nnv 0 0 0 0\n")) {
        QFile palette(data.filePath(QStringLiteral("color-palette/") + name));
        if (!palette.open(QIODevice::WriteOnly))
            return false;
        return palette.write(colors) == colors.size() && palette.flush();
    };
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    QVERIFY(writePalette(QStringLiteral("hillshade_main_without_companion.txt")));
    QVERIFY(writePalette(QStringLiteral("slope_broken.txt"), QByteArray("not a palette\n")));
    const auto path = directory.filePath(QStringLiteral("elevation.tif"));
    const QPointF location(24.159547, 56.92607);
    constexpr double radius = 6378137.0;
    const double centerX = radius * qDegreesToRadians(location.x());
    const double centerY = radius * std::asinh(std::tan(qDegreesToRadians(location.y())));
    constexpr int width = 512;
    constexpr double spacing = 5;
    const auto driver = GetGDALDriverManager()->GetDriverByName("GTiff");
    QVERIFY(driver);
    {
        std::unique_ptr<GDALDataset, decltype(&GDALClose)> file(
            driver->Create(QFile::encodeName(path).constData(), width, width, 1, GDT_Float32, nullptr), GDALClose);
        QVERIFY(file);
        OGRSpatialReference mercator;
        QCOMPARE(mercator.importFromEPSG(3857), OGRERR_NONE);
        char *projection = nullptr;
        QCOMPARE(mercator.exportToWkt(&projection), OGRERR_NONE);
        const auto freeProjection = qScopeGuard([&] { CPLFree(projection); });
        QCOMPARE(file->SetProjection(projection), CE_None);
        double transform[] = {centerX - width * spacing / 2, spacing, 0,
                              centerY + width * spacing / 2, 0, -spacing};
        QCOMPARE(file->SetGeoTransform(transform), CE_None);
        QVector<float> height(width * width);
        for (int y = 0; y < width; ++y)
            for (int x = 0; x < width; ++x)
                height[y * width + x] = 220 + 160 * std::sin(x / 60.0) + 60 * std::cos(y / 30.0);
        QCOMPARE(file->GetRasterBand(1)->RasterIO(GF_Write, 0, 0, width, width, height.data(),
            width, width, GDT_Float32, 0, 0, nullptr), CE_None);
    }

    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto downloadsPath = directory.filePath(QStringLiteral("downloads"));
    QVERIFY(QDir().mkpath(downloadsPath));
    MapDownloads downloads(downloadsPath);
    const auto installed = QDir(downloadsPath).filePath(QStringLiteral("installed.tif"));
    QVERIFY(QFile::copy(path, installed));
    QStringList timingFiles;
    for (int i = 0; i < 11; ++i) {
        const auto file = QDir(downloadsPath).filePath(QStringLiteral("timing-%1.tif").arg(i));
        QVERIFY(QFile::copy(path, file));
        timingFiles.append(file);
    }
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    const QUrl elevation = QUrl::fromLocalFile(path);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    QVERIFY(map->setTerrainFiles({elevation, elevation}));
    QCOMPARE(map->terrainFiles(), QList<QUrl>{elevation});
    QVERIFY(!map->setTerrainFiles({elevation, base}));
    QVERIFY(!map->setTerrainFiles({QUrl(QStringLiteral("https://example.test/elevation.tif"))}));
    QCOMPARE(map->terrainFiles(), QList<QUrl>{elevation});

    map->restoreMaps({base}, location, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{base});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    QTest::qWait(400);
    const auto plain = mapImage(window);

    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QElapsedTimer pageTimer;
    pageTimer.start();
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    qInfo() << "terrain benchmark configure page ready ms" << pageTimer.elapsed();
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const QString &name) {
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY2(item && item->isVisible(), qPrintable(name));
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QElapsedTimer terrainTimer;
    terrainTimer.start();
    tap(QStringLiteral("terrainOverlay"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainMode")));
    qInfo() << "terrain benchmark dialog ready ms" << terrainTimer.elapsed();
    auto *downloadButton = sceneItem(window->contentItem(), QStringLiteral("useDownloadedElevationFiles"));
    QVERIFY(downloadButton);
    QTRY_VERIFY(downloadButton->isEnabled());
    auto *terrainDialog = window->findChild<QObject *>(QStringLiteral("terrainSettings"));
    QVERIFY(terrainDialog && QMetaObject::invokeMethod(terrainDialog, "close"));
    QTRY_VERIFY(!terrainDialog->property("visible").toBool());
    for (const auto &file : timingFiles)
        QVERIFY(QFile::remove(file));
    QVERIFY(QFile::remove(installed));
    tap(QStringLiteral("terrainOverlay"));
    QTRY_VERIFY(!downloadButton->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(terrainDialog, "close"));
    QTRY_VERIFY(!terrainDialog->property("visible").toBool());
    QVERIFY(QFile::copy(path, installed));
    tap(QStringLiteral("terrainOverlay"));
    QTRY_VERIFY(downloadButton->isEnabled());
    tap(QStringLiteral("useDownloadedElevationFiles"));
    QTRY_COMPARE(map->terrainFiles(), QList<QUrl>{QUrl::fromLocalFile(installed)});
    QVERIFY(QMetaObject::invokeMethod(terrainDialog, "close"));
    QTRY_VERIFY(!terrainDialog->property("visible").toBool());
    QVERIFY(QFile::remove(installed));
    tap(QStringLiteral("terrainOverlay"));
    QTRY_VERIFY(!downloadButton->isEnabled());
    QVERIFY(map->setTerrainFiles({elevation}));
    tap(QStringLiteral("terrainMode"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainMode3")));
    tap(QStringLiteral("terrainMode3"));
    QTRY_COMPARE(map->terrainMode(), MapView::Altitude);
    QCOMPARE(map->terrainOpacity(), 80);
    tap(QStringLiteral("terrainAppearance"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainMinimumZoom")));
    auto *minimumZoom = sceneItem(window->contentItem(), QStringLiteral("terrainMinimumZoom"));
    auto *maximumZoom = sceneItem(window->contentItem(), QStringLiteral("terrainMaximumZoom"));
    QVERIFY(minimumZoom && maximumZoom);
    const auto tapSpinIncrement = [&](QQuickItem *control) -> bool {
        auto *up = control->property("up").value<QObject *>();
        auto *indicator = up ? qobject_cast<QQuickItem *>(up->property("indicator").value<QObject *>()) : nullptr;
        if (!indicator || !indicator->isVisible() || !indicator->isEnabled())
            return false;
        QRectF previousRect;
        int stableSamples = 0;
        for (int sample = 0; sample < 30 && stableSamples < 3; ++sample) {
            QTest::qWait(100);
            const auto currentRect = indicator->mapRectToScene(indicator->boundingRect());
            stableSamples = !currentRect.isEmpty() && currentRect == previousRect ? stableSamples + 1 : 0;
            previousRect = currentRect;
        }
        if (stableSamples < 3)
            return false;
        const auto point = indicator->mapToScene(indicator->boundingRect().center()).toPoint();
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    };
    const int initialMaximumZoom = map->terrainMaximumZoom();
    QVERIFY(tapSpinIncrement(maximumZoom));
    QTRY_COMPARE(map->terrainMaximumZoom(), initialMaximumZoom + 1);
    QCOMPARE(map->terrainOpacity(), 80);
    const int initialMinimumZoom = map->terrainMinimumZoom();
    QVERIFY(tapSpinIncrement(minimumZoom));
    QTRY_COMPARE(map->terrainMinimumZoom(), initialMinimumZoom + 1);
    QCOMPARE(map->terrainOpacity(), 80);
    tap(QStringLiteral("terrainPalette"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainPaletteOptiontest_magenta")));
    tap(QStringLiteral("terrainPaletteOptiontest_magenta"));
    QTRY_COMPARE(map->terrainPalette(), QStringLiteral("test_magenta"));
    tap(QStringLiteral("editTerrainPalette"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainPaletteText")));
    auto *paletteEditor = sceneItem(window->contentItem(), QStringLiteral("terrainPaletteText"));
    QVERIFY(paletteEditor);
    const auto originalPaletteText = paletteEditor->property("text").toString();
    paletteEditor->setProperty("text", QStringLiteral("invalid"));
    tap(QStringLiteral("saveTerrainPalette"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainPaletteError"))->isVisible());
    QCOMPARE(map->terrainPaletteText(), originalPaletteText);
    paletteEditor->setProperty("text", originalPaletteText + QStringLiteral("# edited\n"));
    tap(QStringLiteral("saveTerrainPalette"));
    QTRY_COMPARE(map->terrainPaletteText(), originalPaletteText + QStringLiteral("# edited\n"));
    map->setTerrainOpacity(43);
    saveScreenshot(window, QStringLiteral("phone-terrain-settings.png"));
    auto *appearance = window->findChild<QObject *>(QStringLiteral("terrainAppearanceDialog"));
    QVERIFY(appearance && QMetaObject::invokeMethod(appearance, "close"));
    QCOMPARE(map->terrainPalette(), QString());
    QCOMPARE(map->terrainOpacity(), 80);
    QCOMPARE(map->terrainMinimumZoom(), initialMinimumZoom);
    QCOMPARE(map->terrainMaximumZoom(), initialMaximumZoom);
    tap(QStringLiteral("terrainAppearance"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("terrainMinimumZoom")));
    map->setTerrainZoomRange(initialMinimumZoom + 1, initialMaximumZoom + 1);
    map->setTerrainPalette(QStringLiteral("test_magenta"));
    QVERIFY(appearance && QMetaObject::invokeMethod(appearance, "applied"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("terrainSettings"));
    QVERIFY(dialog && QMetaObject::invokeMethod(dialog, "close"));
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(hasMapDetail(mapImage(window)) && mapImage(window) != plain);
    QTest::qWait(300);
    const auto altitudeImage = mapImage(window);
    QVERIFY(altitudeImage != plain);
    saveScreenshot(window, QStringLiteral("phone-terrain-altitude.png"));
    // Alternate two covered sources repeatedly: each replacement must render
    // its own data rather than retaining tiles from the previous provider.
    const auto secondPath = directory.filePath(QStringLiteral("elevation-second.tif"));
    QVERIFY(QFile::copy(path, secondPath));
    {
        std::unique_ptr<GDALDataset, decltype(&GDALClose)> second(
            static_cast<GDALDataset *>(GDALOpen(QFile::encodeName(secondPath).constData(), GA_Update)), GDALClose);
        QVERIFY(second);
        QVector<float> height(width * width, 900.0f);
        QCOMPARE(second->GetRasterBand(1)->RasterIO(GF_Write, 0, 0, width, width, height.data(),
            width, width, GDT_Float32, 0, 0, nullptr), CE_None);
    }
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt"),
                         QByteArray("0 230 20 20\n1000 20 230 20\nnv 0 0 0 0\n")));
    map->refreshTerrainPalettes();
    QTRY_VERIFY(mapImage(window) != altitudeImage && mapImage(window) != plain);
    QTest::qWait(400);
    const auto firstSourceImage = mapImage(window);
    const QUrl secondElevation = QUrl::fromLocalFile(secondPath);
    QImage expectedSecondImage;
    for (int i = 0; i < 3; ++i) {
        QVERIFY(map->setTerrainFiles({secondElevation}));
        QTRY_VERIFY(mapImage(window) != firstSourceImage && mapImage(window) != plain);
        QTest::qWait(400);
        const auto secondSourceImage = mapImage(window);
        QVERIFY(secondSourceImage != firstSourceImage);
        if (i == 0) {
            expectedSecondImage = secondSourceImage;
            saveScreenshot(window, QStringLiteral("phone-terrain-second-source.png"));
        } else {
            QTRY_COMPARE(mapImage(window), expectedSecondImage);
        }
        QVERIFY(map->setTerrainFiles({elevation}));
        QTRY_COMPARE(mapImage(window), firstSourceImage);
    }
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    map->refreshTerrainPalettes();
    QTRY_COMPARE(mapImage(window), altitudeImage);
    // Editing an installed file in place must replace the native cached provider.
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt"),
                         QByteArray("0 20 230 30\n1000 20 230 30\nnv 0 0 0 0\n")));
    map->refreshTerrainPalettes();
    QTRY_VERIFY(mapImage(window) != altitudeImage && mapImage(window) != plain);
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    map->refreshTerrainPalettes();
    QTRY_COMPARE(mapImage(window), altitudeImage);
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt"), QByteArray("invalid\n")));
    map->refreshTerrainPalettes();
    QCOMPARE(map->terrainPalette(), QString());
    QCOMPARE(map->requestedTerrainPalette(), QStringLiteral("test_magenta"));
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    map->refreshTerrainPalettes();
    QCOMPARE(map->terrainPalette(), QStringLiteral("test_magenta"));
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(map->terrainPalette(), QString());
    QTRY_VERIFY(mapImage(window) != altitudeImage && mapImage(window) != plain);
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(map->terrainPalette(), QStringLiteral("test_magenta"));
    QSignalSpy paletteListChanged(map, &MapView::terrainPalettesChanged);
    QVERIFY(QFile::remove(data.filePath(QStringLiteral("color-palette/height_test_magenta.txt"))));
    map->refreshTerrainPalettes();
    QCOMPARE(paletteListChanged.size(), 1);
    QCOMPARE(map->terrainPalette(), QString());
    QCOMPARE(map->terrainPalettes().size(), 1);
    profiles.setActive(QStringLiteral("car"));
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(map->terrainPalette(), QString());
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    map->refreshTerrainPalettes();
    QCOMPARE(paletteListChanged.size(), 2);
    QCOMPARE(map->terrainPalettes().size(), 2);
    QCOMPARE(map->terrainPalette(), QStringLiteral("test_magenta"));
    QVERIFY(QFile::remove(data.filePath(QStringLiteral("color-palette/height_test_magenta.txt"))));
    map->refreshTerrainPalettes();
    QCOMPARE(map->terrainPalette(), QString());
    map->setTerrainPalette(QString());
    QVERIFY(writePalette(QStringLiteral("height_test_magenta.txt")));
    map->refreshTerrainPalettes();
    QCOMPARE(map->terrainPalette(), QString());
    map->setTerrainPalette(QStringLiteral("test_magenta"));

    map->setTopographyEnabled(false);
    QTRY_COMPARE(mapImage(window), plain);
    QCOMPARE(map->terrainMode(), MapView::Altitude);
    QCOMPARE(map->terrainOpacity(), 80);
    QCOMPARE(map->terrainFiles(), QList<QUrl>{elevation});
    map->setTopographyEnabled(true);
    QTRY_VERIFY(mapImage(window) != plain);

    map->setTerrainOpacity(0);
    QTRY_COMPARE(mapImage(window), plain);
    map->setTerrainMode(MapView::Hillshade);
    QCOMPARE(map->terrainOpacity(), 100);
    QCOMPARE(map->terrainPalettes().size(), 1);
    map->setTerrainPalette(QStringLiteral("without_companion"));
    QVERIFY(map->terrainPalette().isEmpty());
    QTRY_VERIFY(mapImage(window) != plain);
    QTest::qWait(300);
    const auto hillshadeImage = mapImage(window);
    saveScreenshot(window, QStringLiteral("phone-terrain-hillshade.png"));
    map->setTerrainMode(MapView::Slope);
    QTRY_VERIFY(mapImage(window) != plain && mapImage(window) != altitudeImage && mapImage(window) != hillshadeImage);
    map->setTerrainOpacity(54);

    MapView restored;
    MapSession restoredSession(restored, settings);
    QCOMPARE(restored.terrainMode(), MapView::Slope);
    QCOMPARE(restored.terrainOpacity(), 54);
    QCOMPARE(restored.terrainFiles(), QList<QUrl>{elevation});
    QVERIFY(map->setTerrainFiles({}));
    QTRY_COMPARE(mapImage(window), plain);
}

void MapViewTest::terrainZoomRangeModel()
{
    MapView map;
    map.setTerrainMode(MapView::Altitude);
    map.setTerrainPalette(QStringLiteral("missing"));
    QCOMPARE(map.requestedTerrainPalette(), QStringLiteral("missing"));
    QVERIFY(map.terrainPalette().isEmpty());
    QSignalSpy paletteChanged(&map, &MapView::terrainPaletteChanged);
    map.setTerrainMode(MapView::Slope);
    QCOMPARE(map.requestedTerrainPalette(), QString());
    QCOMPARE(paletteChanged.size(), 1);
    map.setTerrainMode(MapView::NoTerrain);
    QCOMPARE(map.terrainMinimumZoom(), 4);
    QCOMPARE(map.terrainMaximumZoom(), 17);
    map.setTerrainMinimumZoom(5);
    QCOMPARE(map.terrainMinimumZoom(), 5);
    map.setTerrainMaximumZoom(19);
    QCOMPARE(map.terrainMaximumZoom(), 19);
    map.setTerrainMaximumZoom(20);
    QCOMPARE(map.terrainMaximumZoom(), 19);
    map.setTerrainMinimumZoom(20);
    QCOMPARE(map.terrainMinimumZoom(), 5);
    map.setTerrainMaximumZoom(4);
    QCOMPARE(map.terrainMaximumZoom(), 19);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    {
        MapSession session(map, settings, &profiles);
        map.setTerrainMode(MapView::Slope);
        map.setTerrainPalette(QStringLiteral("missing_slope"));
        map.setTerrainZoomRange(18, 19);
        map.setTerrainOpacity(42);
        QCOMPARE(map.terrainMinimumZoom(), 18);
        QCOMPARE(map.terrainMaximumZoom(), 19);
        map.setTerrainMode(MapView::Altitude);
        map.setTerrainPalette(QStringLiteral("missing_altitude"));
        QCOMPARE(map.terrainMaximumZoom(), 17);
        map.setTerrainZoomRange(5, 10);
        profiles.setActive(QStringLiteral("car"));
        QVERIFY(map.requestedTerrainPalette().isEmpty());
        QCOMPARE(map.terrainMinimumZoom(), 4);
        QCOMPARE(map.terrainMaximumZoom(), 17);
        map.setTerrainZoomRange(6, 12);
        map.setTerrainPalette(QStringLiteral("missing_car"));
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.requestedTerrainPalette(), QStringLiteral("missing_altitude"));
        QCOMPARE(map.terrainMinimumZoom(), 5);
        QCOMPARE(map.terrainMaximumZoom(), 10);
        map.setTerrainMode(MapView::Slope);
        QCOMPARE(map.requestedTerrainPalette(), QStringLiteral("missing_slope"));
        QCOMPARE(map.terrainMinimumZoom(), 18);
        QCOMPARE(map.terrainMaximumZoom(), 19);
    }
    MapView restored;
    settings.sync();
    QSettings reopened(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles reopenedProfiles(reopened);
    MapSession restoredSession(restored, reopened, &reopenedProfiles);
    QCOMPARE(restored.terrainMinimumZoom(), 18);
    QCOMPARE(restored.terrainMaximumZoom(), 19);
    QCOMPARE(restored.requestedTerrainPalette(), QStringLiteral("missing_slope"));
    restored.setTerrainMode(MapView::Altitude);
    QCOMPARE(restored.requestedTerrainPalette(), QStringLiteral("missing_altitude"));
    reopenedProfiles.setActive(QStringLiteral("car"));
    QCOMPARE(restored.requestedTerrainPalette(), QStringLiteral("missing_car"));
    QCOMPARE(restored.terrainMinimumZoom(), 6);
    QCOMPARE(restored.terrainMaximumZoom(), 12);
}

void MapViewTest::terrainOpacityProfiles()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("map/terrainMode"), int(MapView::Slope));
    settings.setValue(QStringLiteral("map/terrainOpacity"), 41);
    ApplicationProfiles profiles(settings);
    {
        MapView map;
        MapSession session(map, settings, &profiles);
        QCOMPARE(map.terrainOpacity(), 41);
        map.setTerrainMode(MapView::Hillshade);
        QCOMPARE(map.terrainOpacity(), 100);
        map.setTerrainOpacity(64);
        map.setTerrainMode(MapView::Slope);
        QCOMPARE(map.terrainOpacity(), 41);
        profiles.setActive(QStringLiteral("car"));
        QCOMPARE(map.terrainOpacity(), 80);
        map.setTerrainOpacity(23);
        map.setTerrainMode(MapView::Hillshade);
        QCOMPARE(map.terrainOpacity(), 100);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.terrainOpacity(), 64);
    }
    settings.setValue(QStringLiteral("map/appearance/default/terrainOpacity/1"), 900);
    MapView restored;
    MapSession session(restored, settings, &profiles);
    QCOMPARE(restored.terrainMode(), MapView::Hillshade);
    QCOMPARE(restored.terrainOpacity(), 100);
    restored.setTerrainMode(MapView::Slope);
    QCOMPARE(restored.terrainOpacity(), 41);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(restored.terrainOpacity(), 23);

    QSettings deferred(directory.filePath(QStringLiteral("deferred.ini")), QSettings::IniFormat);
    deferred.setValue(QStringLiteral("map/terrainOpacity"), 37);
    {
        MapView map;
        MapSession session(map, deferred);
        QCOMPARE(map.terrainMode(), MapView::NoTerrain);
    }
    {
        MapView map;
        MapSession session(map, deferred);
        map.setTerrainMode(MapView::Altitude);
        QCOMPARE(map.terrainOpacity(), 37);
        map.setTerrainMode(MapView::Slope);
        QCOMPARE(map.terrainOpacity(), 80);
    }
    QSettings explicitValue(directory.filePath(QStringLiteral("explicit.ini")), QSettings::IniFormat);
    explicitValue.setValue(QStringLiteral("map/terrainOpacity"), 37);
    explicitValue.setValue(QStringLiteral("map/appearance/default/terrainOpacity/3"), 52);
    MapView explicitMap;
    MapSession explicitSession(explicitMap, explicitValue);
    explicitMap.setTerrainMode(MapView::Altitude);
    QCOMPARE(explicitMap.terrainOpacity(), 52);
    explicitMap.setTerrainMode(MapView::Slope);
    QCOMPARE(explicitMap.terrainOpacity(), 80);
}
