#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "MapComboTouch.h"
#include "MapChromeTest.h"
#include "mapview/FramePresentation.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/MapStyles.h"
#include "map/appearance/MapAppearance.h"
#include "settings/ApplicationProfiles.h"
#include "settings/UnitFormatter.h"
#include "search/ProjectedCoordinates.h"
#include "map/MapSession.h"
#include "plugins/BundledPlugins.h"
#include "desktop/PhonePalette.h"

#include <QStandardPaths>
#include <QGuiApplication>
#include <QImage>
#include <QMetaEnum>
#include <QMetaProperty>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/Map/MapRendererTypes.h>
#include <OsmAndCore/Utilities.h>

#include <algorithm>

using namespace MapViewTestSupport;

void StartupSearchScenariosTest::preservesAppearancePreviewAfterRejectedStyle()
{
    const MapStyles styles;
    MapAppearancePreferences preferences;
    const MapAppearance committed;
    const MapAppearance preview{QStringLiteral("topo"), 125, 150};

    QVERIFY(preferences.committed() == committed);
    QVERIFY(preferences.preview(styles, preview.style, preview.magnifier, preview.textScale));
    QVERIFY(preferences.committed() == committed);
    QVERIFY(preferences.effective() == preview);

    QVERIFY(!preferences.preview(styles, QStringLiteral("missing"), 100, 100));
    QVERIFY(preferences.committed() == committed);
    QVERIFY(preferences.effective() == preview);

    QVERIFY(preferences.endPreview());
    QVERIFY(preferences.committed() == committed);
    QVERIFY(preferences.effective() == committed);
}

void MapScenariosTest::previewAppTheme()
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

void MapScenariosTest::effectiveAppTheme()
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

void MapScenariosTest::missingBreezeScheme()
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

void MapScenariosTest::nativePaletteFallback()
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
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 1000}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setPalette(MapView::Day);
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));

    auto *touch = QTest::createTouchDevice();
    const auto tap = MapComboTouch::makeTap(window, touch);
    QVERIFY(tap(QStringLiteral("openMapMode")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("mapModeDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *description = sceneItem(window->contentItem(), QStringLiteral("desktopMapModeDescription"));
    QVERIFY(description && description->isVisible());
    QCOMPARE(description->property("text").toString(),
             QStringLiteral("Always displays the map in a light theme, ideal for daytime visibility."));
    saveScreenshot(window, QStringLiteral("desktop-map-mode-day-description.png"));
    QVERIFY(tap(QStringLiteral("mapMode4")));
    QCOMPARE(description->property("text").toString(),
             QStringLiteral("Uses the device's light sensor to toggle between light and dark themes according to ambient light levels."));
    saveScreenshot(window, QStringLiteral("desktop-map-mode-sensor-description.png"));
    QCOMPARE(map->palette(), MapView::Day);
    QVERIFY(tap(QStringLiteral("cancelMapMode")));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(map->palette(), MapView::Day);
}

namespace {
void chooseNightPalette(QQuickWindow *window, MapView *map, ApplicationProfiles &profiles,
                        QSignalSpy &nightChanges, QPointingDevice *touch)
{
    const auto tap = MapComboTouch::makeTap(window, touch);
    auto *modeDialog = window->findChild<QObject *>(QStringLiteral("mapModeDialog"));
    QVERIFY(modeDialog);
    for (int attempt = 0; attempt < 3; ++attempt) {
        QVERIFY(tap(QStringLiteral("openMapMode")));
        QTRY_VERIFY(modeDialog->property("opened").toBool());
        QVERIFY(tap(QStringLiteral("cancelMapMode")));
        QTRY_VERIFY(!modeDialog->property("visible").toBool());
        QCOMPARE(map->palette(), MapView::Day);
    }
    QVERIFY(tap(QStringLiteral("openMapMode")));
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
    QVERIFY(tap(QStringLiteral("mapMode1")));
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
    QVERIFY(tap(QStringLiteral("mapMode2")));
    QCOMPARE(description->property("text").toString(),
             QStringLiteral("Uses the app's color scheme for the map."));
    QCOMPARE(map->palette(), MapView::Day);
    QVERIFY(tap(QStringLiteral("mapMode3")));
    QCOMPARE(description->property("text").toString(),
             QStringLiteral("Automatically switches between day and night themes based on local sunrise and sunset times."));
    QCOMPARE(map->palette(), MapView::Day);
    QVERIFY(tap(QStringLiteral("mapMode4")));
    QCOMPARE(description->property("text").toString(),
             QStringLiteral("Uses the device's light sensor to toggle between light and dark themes according to ambient light levels."));
    QCOMPARE(map->palette(), MapView::Day);
    QVERIFY(tap(QStringLiteral("cancelMapMode")));
    QCOMPARE(map->palette(), MapView::Day);
    QVERIFY(!map->nightColors());
    QCOMPARE(map->property("nightColors").toBool(), false);
    QVERIFY(tap(QStringLiteral("openMapMode")));
    QVERIFY(tap(QStringLiteral("mapMode1")));
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_VERIFY(!modeDialog->property("visible").toBool());
    QCOMPARE(map->palette(), MapView::Automatic);
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(map->palette(), MapView::Day);
    QVERIFY(tap(QStringLiteral("openMapMode")));
    QVERIFY(tap(QStringLiteral("mapMode1")));
    QVERIFY(tap(QStringLiteral("applyMapMode")));
    QTRY_COMPARE(map->palette(), MapView::Night);
    QTRY_VERIFY(!modeDialog->property("visible").toBool());
}

void configureContourAndDetails(QQuickWindow *window, MapView *map, QPointingDevice *touch)
{
    const auto tap = MapComboTouch::makeTap(window, touch);
    for (const auto &name : {QStringLiteral("contourZoom"), QStringLiteral("contourZoom13")}) {
        QVERIFY(tap(name));
    }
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
    const auto details = QStringLiteral("mapAttributes-details");
    const auto detailsRow = [&] { return sceneItem(window->contentItem(), details); };
    QTRY_VERIFY(detailsRow() && detailsRow()->isVisible());
    saveScreenshot(window, QStringLiteral("phone-configure-map.png"));
    QVERIFY(tap(details));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("mapRenderAttributesDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    const auto attribute = QStringLiteral("moreDetailed");
    QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
    QPointer<QQuickItem> control;
    const auto ready = [&] {
        control = sceneItem(window->contentItem(), attribute);
        QPointF center;
        if (!CheckedTouch::centerVisibleThroughClips(control, center))
            return false;
        return window->contentItem()->contains(center);
    };
    QTRY_VERIFY(ready());
    QVERIFY(!control->property("checked").toBool());
    QVERIFY(!map->renderAttributes().value(attribute).toBool());
    QSignalSpy clicked(control, SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    QVERIFY(CheckedTouch::tapControl(window, touch, control));
    QTRY_COMPARE(clicked.size(), 1);
    QTRY_VERIFY(control && control->property("checked").toBool());
    QTRY_COMPARE(map->renderAttributes().value(attribute).toString(), QStringLiteral("true"));
    saveScreenshot(window, QStringLiteral("phone-map-details.png"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
}
}

#include "MapModeCycleTest.h"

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
        QImage dayFrame;
        QTRY_VERIFY(hasMapDetail(dayFrame = mapImage(window)));
        QVERIFY(!hasNightMapColors(dayFrame));

        auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        QVERIFY(layersReady(window));
        auto *touch = QTest::createTouchDevice();
        {
            const auto tap = MapComboTouch::makeTap(window, touch);
            QVERIFY(tap(QStringLiteral("openMapMode")));
            auto *dialog = window->findChild<QObject *>(QStringLiteral("mapModeDialog"));
            QVERIFY(dialog);
            QTRY_VERIFY(dialog->property("opened").toBool());
            window->resize(580, 272);
            QTest::qWait(300);
            auto *control = sceneItem(window->contentItem(), QStringLiteral("mapMode4"));
            auto *scroll = sceneItem(window->contentItem(), QStringLiteral("mapModeSettings"));
            QVERIFY(control && scroll && scroll->isVisible());
            control->forceActiveFocus(Qt::TabFocusReason);
            QTest::qWait(300);
            QVERIFY2(scroll->mapRectToScene(scroll->boundingRect()).adjusted(-1, -1, 1, 1)
                         .contains(control->mapRectToScene(control->boundingRect())),
                     "Keyboard-focused map mode is clipped");
            QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
            QTRY_VERIFY(!dialog->property("opened").toBool());
            window->resize(390, 720);
            QTest::qWait(300);
        }
        chooseNightPalette(window, map, profiles, nightChanges, touch);
        if (QTest::currentTestFailed())
            return;
        configureContourAndDetails(window, map, touch);
        if (QTest::currentTestFailed())
            return;
        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close);
        QVERIFY(QMetaObject::invokeMethod(close, "trigger"));
        QVERIFY(layersReady(window));
        QTRY_VERIFY(hasNightMapColors(mapImage(window)));
        QCOMPARE(map->zoom(), 16);
        QVERIFY(QLineF(map->center(), location).length() < 0.00001);
        saveScreenshot(window, QStringLiteral("phone-night.png"));
        verifyMapModeCycles(window, map, profiles, touch);
        if (QTest::currentTestFailed())
            return;
    }
    MapView restored;
    MapSession session(restored, settings);
    QCOMPARE(restored.palette(), MapView::Night);
    QCOMPARE(restored.contourZoom(), 13);
    QCOMPARE(restored.renderAttributes().value(QStringLiteral("moreDetailed")).toString(), QStringLiteral("true"));
}

template<class Find, class Tap>
static void selectProjectedGrid(QQuickWindow *window, QPointingDevice *touch, const QString &format,
                                const Find &item, const Tap &tap)
{
    QVERIFY(tap("browseProjectedGridFormats"));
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
    QVERIFY(tap("projectedFormatQuery"));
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
}

void MapViewTest::configureMapProfileTabsAndSections()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) { return CheckedTouch::tapControl(window, touch, item(name)); };
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("configureMapCategory-show"));
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QSignalSpy activeChanges(&profiles, &ApplicationProfiles::activeChanged);
    const auto custom = profiles.createProfile(QStringLiteral("bicycle"), QStringLiteral("Test bicycle"));
    QVERIFY(!custom.isEmpty());
    QCoreApplication::processEvents();
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(activeChanges.count(), 0);
    QVERIFY(tap("configureMapCategory-show"));
    QTRY_VERIFY(!item("coordinateGridVisibility") || !item("coordinateGridVisibility")->isVisible());
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("configureMapCategory-show"));
    QTRY_VERIFY(!item("coordinateGridVisibility") || !item("coordinateGridVisibility")->isVisible());
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(activeChanges.count(), 0);
    QVERIFY(tap("configureMapProfile-bicycle"));
    QTRY_COMPARE(profiles.active(), QStringLiteral("bicycle"));
    QCOMPARE(activeChanges.count(), 1);
    QTRY_VERIFY(item("coordinateGridVisibility") && item("coordinateGridVisibility")->isVisible());
    QVERIFY(tap("configureMapProfile-default"));
    QTRY_COMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(activeChanges.count(), 2);
    QTRY_VERIFY(!item("coordinateGridVisibility") || !item("coordinateGridVisibility")->isVisible());
    QVERIFY(tap("configureMapCategory-show"));
    QTRY_VERIFY(item("coordinateGridVisibility") && item("coordinateGridVisibility")->isVisible());
}

void MapViewTest::togglesCoordinateGridFromMapPage()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("grid.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) { return CheckedTouch::tapControl(window, touch, item(name)); };
    const QColor color(26, 0, 204);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    QVERIFY(!showsTrack(window->grabWindow(), color.rgb()));
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    const auto originalProfile = profiles.active();
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QCOMPARE(profiles.active(), originalProfile);
    QTRY_VERIFY(item("configureMapProfileScope"));
    QTRY_VERIFY(item("configureMapProfile-default"));
    QTRY_VERIFY(item("configureMapCategory-show"));
    QTRY_VERIFY(item("coordinateGridVisibility"));
    saveScreenshot(window, QStringLiteral("phone-configure-map-first-viewport.png"));
    QSignalSpy changes(map, &MapView::coordinateGridChanged);
    QVERIFY(tap("coordinateGridVisibility"));
    QTRY_VERIFY(map->coordinateGridEnabled());
    QCOMPARE(changes.count(), 1);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("coordinateGridDialog"));
    QVERIFY(dialog && !dialog->property("visible").toBool());
    QVERIFY(tap("coordinateGrid"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(changes.count(), 1);
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(showsTrack(window->grabWindow(), color.rgb()));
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
        auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                               {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                      MainWindowReady::Exposed);
        QVERIFY(window);
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings, &profiles);
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        auto *touch = QTest::createTouchDevice();
        const auto tap = [&](const char *name) {
            return CheckedTouch::tapControl(window, touch, item(name));
        };

        map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
        QTRY_COMPARE(map->zoom(), 16);
        QTRY_VERIFY(hasMapDetail(mapImage(window)));
        QVERIFY(!map->coordinateGridEnabled());
        QVERIFY(!showsTrack(window->grabWindow(), day.rgb()));

        auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        QVERIFY(layersReady(window));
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
        QVERIFY(tap("coordinateGrid"));
        QTRY_VERIFY(item("showCoordinateGrid"));
        QVERIFY(tap("showCoordinateGrid"));
        QTRY_VERIFY(item("showCoordinateGrid")->property("checked").toBool());
        auto *gridDialog = window->findChild<QObject *>(QStringLiteral("coordinateGridDialog"));
        QVERIFY(gridDialog && QMetaObject::invokeMethod(gridDialog, "reject"));
        QTRY_VERIFY(!gridDialog->property("visible").toBool());
        QVERIFY(!map->coordinateGridEnabled());
        QVERIFY(tap("coordinateGrid"));
        QTRY_VERIFY(gridDialog->property("opened").toBool());
        QVERIFY(!item("showCoordinateGrid")->property("checked").toBool());
        QVERIFY(tap("showCoordinateGrid"));
        QVERIFY(tap("coordinateGridFormat"));
        auto *formatPopup = item("coordinateGridFormat")->property("popup").value<QObject *>();
        QVERIFY(formatPopup);
        QTRY_VERIFY(formatPopup->property("opened").toBool());
        QTRY_VERIFY(item("coordinateGridFormatbuiltin:dms"));
        QVERIFY(tap("coordinateGridFormatbuiltin:dms"));
        QTRY_VERIFY(!formatPopup->property("visible").toBool());
        QTRY_VERIFY(item("showCoordinateGrid")->property("checked").toBool());
        QTRY_COMPARE(item("coordinateGridFormat")->property("currentValue").toString(), QStringLiteral("builtin:dms"));
        selectProjectedGrid(window, touch, format, item, tap);
        if (QTest::currentTestFailed())
            return;
        saveScreenshot(window, QStringLiteral("phone-coordinate-grid-settings.png"));
        QVERIFY(tap("applyCoordinateGrid"));
        QTRY_VERIFY(map->coordinateGridEnabled());
        QCOMPARE(map->coordinateGridFormat(), format);

        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
        QVERIFY(layersReady(window));
        QTRY_VERIFY(showsTrack(window->grabWindow(), day.rgb()));
        saveScreenshot(window, QStringLiteral("phone-coordinate-grid.png"));

        QVERIFY(!map->setCoordinateGrid(true, QStringLiteral("epsg:0"), 0, 22, false, day, day));
        QVERIFY(!map->setCoordinateGrid(true, format, 18, 12, false, day, day));
        QVERIFY(!map->setCoordinateGrid(true, format, 0, 22, false, {}, day));
        QCOMPARE(map->coordinateGridFormat(), format);
        QVERIFY(map->setCoordinateGrid(true, format, 18, 22, true, day, night));
        QTRY_VERIFY(!showsTrack(window->grabWindow(), day.rgb()));
        QVERIFY(map->setCoordinateGrid(true, format, 15, 20, true, QColor(80, 90, 100), night));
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
    QCOMPARE(restored.coordinateGridDayColor(), QColor(80, 90, 100));
    QCOMPARE(restored.coordinateGridNightColor(), night);
}

static void verifySkiStyleAvailability(QQuickItem *styleChoice, BundledPlugins &plugins, MapView *map)
{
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
}

static bool previewTopo(QQuickWindow *window, QPointingDevice *touch, MapView *map)
{
    using namespace Qt::StringLiterals;
    return MapComboTouch::select(window, touch, u"mapStyleChoice"_s, u"mapStyle-topo"_s, u"topo"_s)
        && map->mapStyle() == u"default"_s
        && MapComboTouch::select(window, touch, u"mapMagnifier"_s, u"mapMagnifier-125"_s, 125)
        && MapComboTouch::select(window, touch, u"mapTextScale"_s, u"mapTextScale-150"_s, 150);
}

void MapViewTest::mapAttributesSwipeShortLandscape()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {
        {QStringLiteral("width"), 360}, {QStringLiteral("height"), 580},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)}
    }, MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = MapComboTouch::makeTap(window, touch);
    auto *list = sceneItem(window->contentItem(), QStringLiteral("mapConfigurationList"));
    QVERIFY(list);
    list->setProperty("contentY", list->property("originY").toReal()
        + list->property("contentHeight").toReal() - list->height());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("mapAttributes-details")));
    QVERIFY(tap(QStringLiteral("mapAttributes-details")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("mapRenderAttributesDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->showNormal();
    window->resize(580, 258);
    QTRY_COMPARE(window->size(), QSize(580, 258));
    auto *scroll = sceneItem(window->contentItem(), QStringLiteral("mapRenderAttributesScroll"));
    QVERIFY(scroll);
    QTRY_VERIFY(scroll->height() >= 100);
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    auto *row = sceneItem(window->contentItem(), QStringLiteral("coloredBuildings"));
    QVERIFY(row);
    QTRY_VERIFY(row->isVisible());
    auto sequence = QTest::touchEvent(window, touch, false);
    const QPoint top = scroll->mapToScene({scroll->width() / 2, 8}).toPoint();
    sequence.press(0, top, window).commit();
    QTRY_VERIFY(row->property("pressed").toBool());
    const bool before = row->property("checked").toBool();
    for (int i = 1; i <= 16; ++i) {
        sequence.move(0, top + QPoint(0, i * 5), window).commit();
        QTest::qWait(20);
    }
    sequence.release(0, top + QPoint(0, 80), window).commit();
    QTest::qWait(300);
    QCOMPARE(row->property("checked").toBool(), before);
    QCOMPARE(map->renderAttributes().value(QStringLiteral("coloredBuildings")).toString() == QStringLiteral("true"), before);
    QTRY_VERIFY(!flick->property("moving").toBool());
    auto *pressedRow = sceneItem(window->contentItem(), QStringLiteral("moreDetailed"));
    QVERIFY(pressedRow);
    QPointF visibleCenter;
    QVERIFY(CheckedTouch::centerVisibleThroughClips(pressedRow, visibleCenter));
    const QPoint start = visibleCenter.toPoint();
    qInfo() << "scroll target" << pressedRow->objectName() << "viewport"
            << scroll->mapToScene({0, 0}) << scroll->size() << "start" << start
            << "row" << pressedRow->mapToScene({0, 0}) << pressedRow->size();
    const QPoint end = start - QPoint(0, 80);
    sequence.press(0, start, window).commit();
    QTRY_VERIFY(pressedRow->property("pressed").toBool());
    const bool scrollBefore = pressedRow->property("checked").toBool();
    for (int i = 1; i <= 16; ++i) {
        sequence.move(0, start - QPoint(0, i * 5), window).commit();
        QTest::qWait(20);
    }
    sequence.release(0, end, window).commit();
    QTRY_VERIFY(flick->property("contentY").toReal() > 0);
    QCOMPARE(pressedRow->property("checked").toBool(), scrollBefore);
    flick->setProperty("contentY", 0);
    QTest::qWait(500);
    QVERIFY(CheckedTouch::tapControl(window, touch, row));
    QTRY_COMPARE(row->property("checked").toBool(), !before);
}

void MapViewTest::mapAppearanceShortLandscape()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {
        {QStringLiteral("width"), 360}, {QStringLiteral("height"), 580},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)}
    }, MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = MapComboTouch::makeTap(window, touch);
    QVERIFY(tap(QStringLiteral("mapAppearance")));
    auto *scroll = MapComboTouch::waitForControl(window, QStringLiteral("mapAppearanceScroll"));
    QVERIFY(scroll);
    window->showNormal();
    window->resize(580, 258);
    QTRY_COMPARE(window->size(), QSize(580, 258));
    QTRY_VERIFY(scroll->height() >= 70);
    auto *last = sceneItem(window->contentItem(), QStringLiteral("mapTextScale"));
    auto *apply = sceneItem(window->contentItem(), QStringLiteral("applyMapAppearance"));
    QVERIFY(last && apply);
    for (int attempt = 0; attempt < 20 && !scroll->contains(scroll->mapFromScene(sceneCenter(last))); ++attempt) {
        const auto start = scroll->mapToScene({scroll->width() - 30, scroll->height() - 8}).toPoint();
        const auto end = scroll->mapToScene({scroll->width() - 30, 8}).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        QTest::touchEvent(window, touch).move(0, end, window);
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(250);
    }
    QPointF center;
    QVERIFY(CheckedTouch::centerVisibleThroughClips(last, center));
    QVERIFY(CheckedTouch::centerVisibleThroughClips(apply, center));
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    QTRY_VERIFY(!flick->property("moving").toBool());
    qInfo() << "appearance viewport" << scroll->mapToScene({0, 0}) << scroll->size()
            << "contentY" << flick->property("contentY") << "choice" << sceneCenter(last)
            << "moving" << flick->property("moving") << "end" << flick->property("atYEnd");
    auto *popup = last->property("popup").value<QObject *>();
    QVERIFY(popup);
    auto sequence = QTest::touchEvent(window, touch, false);
    const auto point = sceneCenter(last);
    sequence.press(0, point, window).commit();
    qInfo() << "press choice down" << last->property("down") << "pressed" << last->property("pressed")
            << "flick dragging" << flick->property("dragging") << "moving" << flick->property("moving");
    sequence.release(0, point, window).commit();
    qInfo() << "release choice down" << last->property("down") << "pressed" << last->property("pressed")
            << "flick dragging" << flick->property("dragging") << "moving" << flick->property("moving");
    QTRY_VERIFY(popup->property("opened").toBool());
    auto *option = MapComboTouch::waitForControl(window, QStringLiteral("mapTextScale-125"));
    QVERIFY(option);
    qInfo() << "option scene" << sceneCenter(option) << "size" << option->size()
            << "visible through clips" << CheckedTouch::centerVisibleThroughClips(option, center);
    QVERIFY(CheckedTouch::tapControl(window, touch, option));
    QTRY_COMPARE(last->property("currentValue").toInt(), 125);
    QVERIFY(CheckedTouch::tapControl(window, touch, apply));
    QTRY_COMPARE(map->mapTextScale(), 125);
    window->resize(360, 580);
    QTRY_COMPARE(window->size(), QSize(360, 580));
    QVERIFY(tap(QStringLiteral("mapAppearance")));
    QTRY_COMPARE(last->property("currentValue").toInt(), 125);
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
    auto *window = loadMainWindow(engine, {
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)}
    }, MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->setPalette(MapView::Day);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({base}, {24.159547, 56.92607}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{base});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    QTest::qWait(400);
    QImage original;
    QTRY_VERIFY(hasMapDetail(original = mapImage(window)));
    const auto center = map->center();
    const auto zoom = map->zoom();
    QVERIFY(!map->setMapAppearance(QStringLiteral("missing"), 100, 100));
    QVERIFY(!map->setMapAppearance(QStringLiteral("default"), 0, 100));
    QVERIFY(!map->setMapAppearance(QStringLiteral("default"), 100, 301));
    QCOMPARE(map->mapStyles().size(), 12);

    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = MapComboTouch::makeTap(window, touch);
    QVERIFY(tap(QStringLiteral("mapAppearance")));
    auto *appearanceDialog = window->findChild<QObject *>(QStringLiteral("mapAppearanceDialog"));
    QTRY_VERIFY(appearanceDialog && appearanceDialog->property("opened").toBool());
    auto *styleChoice = sceneItem(window->contentItem(), QStringLiteral("mapStyleChoice"));
    QVERIFY(styleChoice);
    verifySkiStyleAvailability(styleChoice, plugins, map);
    if (QTest::currentTestFailed())
        return;
    auto *preview = sceneItem(window->contentItem(), QStringLiteral("mapAppearancePreview"));
    QVERIFY(preview && preview->isVisible() && preview->width() > 0 && preview->height() > 0);
    QVERIFY(previewTopo(window, touch, map));
    QTest::qWait(1500);
    saveScreenshot(window, QStringLiteral("phone-map-appearance-settings.png"));
    QCOMPARE(map->mapMagnifier(), 100);
    QCOMPARE(map->mapTextScale(), 100);
    QVERIFY(!map->previewMapAppearance(QStringLiteral("missing"), 100, 100));
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    QCOMPARE(settings.value(QStringLiteral("map/appearance/car/style"), QStringLiteral("default")).toString(),
             QStringLiteral("default"));
    QVERIFY(appearanceDialog && QMetaObject::invokeMethod(appearanceDialog, "reject"));
    QTRY_VERIFY(!appearanceDialog->property("visible").toBool());
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    QCOMPARE(map->mapMagnifier(), 100);
    QCOMPARE(map->mapTextScale(), 100);
    QVERIFY(tap(QStringLiteral("mapAppearance")));
    QTRY_VERIFY(appearanceDialog->property("opened").toBool());
    QCOMPARE(styleChoice->property("currentValue").toString(), QStringLiteral("default"));
    auto *magnifierChoice = sceneItem(window->contentItem(), QStringLiteral("mapMagnifier"));
    auto *textScaleChoice = sceneItem(window->contentItem(), QStringLiteral("mapTextScale"));
    QVERIFY(magnifierChoice && textScaleChoice);
    QCOMPARE(magnifierChoice->property("currentValue").toInt(), 100);
    QCOMPARE(textScaleChoice->property("currentValue").toInt(), 100);
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_VERIFY(!appearanceDialog->property("visible").toBool());
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    profiles.setActive(QStringLiteral("car"));
    QVERIFY(tap(QStringLiteral("mapAppearance")));
    QTRY_VERIFY(appearanceDialog->property("opened").toBool());
    QVERIFY(previewTopo(window, touch, map));
    QVERIFY(tap(QStringLiteral("applyMapAppearance")));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("topo"));
    QTRY_VERIFY(!appearanceDialog->property("visible").toBool());
    QCOMPARE(map->mapMagnifier(), 125);
    QCOMPARE(map->mapTextScale(), 150);
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(hasMapDetail(changedMapImage(window, {original})));
    QTest::qWait(300);
    saveScreenshot(window, QStringLiteral("phone-topo-map.png"));
    QImage topo;
    QTRY_VERIFY(hasMapDetail(topo = changedMapImage(window, {original})));
    QCOMPARE(map->center(), center);
    QCOMPARE(map->zoom(), zoom);
    settings.setValue(QStringLiteral("map/appearance/bicycle/palette"), int(MapView::Day));
    profiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    QCOMPARE(map->mapMagnifier(), 100);
    QCOMPARE(map->mapTextScale(), 100);
    QCOMPARE(map->palette(), MapView::Day);
    QTRY_VERIFY(hasMapDetail(changedMapImage(window, {topo})));
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(map->mapStyle(), QStringLiteral("topo"));

    MapView restored;
    MapSession restoredSession(restored, settings, &profiles);
    QCOMPARE(restored.mapStyle(), QStringLiteral("topo"));
    QCOMPARE(restored.mapMagnifier(), 125);
    QCOMPARE(restored.mapTextScale(), 150);
}
