#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "MapViewTest.h"
#include "desktop/TouchpadScroll.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/OnlineRasterSources.h"
#include "settings/ApplicationProfiles.h"
#include "backup/CloudBackup.h"
#include "backup/PlaceBackup.h"
#include "backup/ProfileArchive.h"
#include "search/CoordinateFormats.h"
#include "search/MapSearch.h"
#include "map/MapSession.h"
#include "places/MapMarkers.h"
#include "places/Favorites.h"
#include "plugins/BundledPlugins.h"
#include "search/ProjectedCoordinates.h"
#include "search/SearchHistory.h"
#include "storage/StorageLocation.h"
#include "tracks/Tracks.h"
#include "tracks/TrackRecorder.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QClipboard>
#include <QFile>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QWheelEvent>
#include <QtTest>

#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void MapViewTest::profileHeaderLargeTextWithTouch()
{
    const QFont previousFont = QGuiApplication::font();
    struct RestoreFont {
        QFont font;
        ~RestoreFont() { QGuiApplication::setFont(font); }
    } restore{previousFont};
    QFont enlarged = previousFont;
    QVERIFY(enlarged.pointSizeF() > 0);
    enlarged.setPointSizeF(enlarged.pointSizeF() * 1.5);
    QGuiApplication::setFont(enlarged);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && !drawer->property("isMenu").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *configure = sceneItem(content, QStringLiteral("drawerConfigureProfile"));
    QTRY_VERIFY(configure && configure->isVisible());
    QTest::qWait(500);
    auto *name = sceneItem(content, QStringLiteral("drawerProfileName"));
    auto *label = configure->property("contentItem").value<QQuickItem *>();
    QVERIFY(name && label);
    auto *icon = sceneItem(content, QStringLiteral("drawerProfileIcon"));
    auto *backing = sceneItem(content, QStringLiteral("drawerProfileIconBacking"));
    QVERIFY(icon && backing);
    QTRY_VERIFY(icon->isVisible() && backing->isVisible());
    QCOMPARE(icon->width(), 24.0);
    QCOMPARE(icon->height(), 24.0);
    QVERIFY(backing->width() > icon->width() && backing->height() > icon->height());
    QCOMPARE(backing->mapToScene(backing->boundingRect().center()),
             icon->mapToScene(icon->boundingRect().center()));
    QTRY_VERIFY(name->isVisible() && label->isVisible()
                && name->width() > 0 && name->height() > 0
                && label->width() > 0 && label->height() > 0);
    const auto verifyFullTextFits = [](QQuickItem *item, const QString &expected) {
        QVERIFY(item->isVisible());
        QVERIFY(std::isfinite(item->width()) && std::isfinite(item->height()));
        QVERIFY(item->width() > 0 && item->height() > 0);
        const auto text = item->property("text");
        QVERIFY(text.isValid());
        QVERIFY(!expected.isEmpty());
        QCOMPARE(text.toString(), expected);
        QVERIFY(!expected.contains(QLatin1Char('\n')));
        const auto truncated = item->property("truncated");
        QVERIFY(truncated.isValid() && truncated.metaType().id() == QMetaType::Bool);
        QVERIFY(!truncated.toBool());
        const auto lines = item->property("lineCount");
        QVERIFY(lines.isValid());
        QCOMPARE(lines.toInt(), 1);
        const auto font = item->property("font");
        QVERIFY(font.isValid() && font.canConvert<QFont>());
        const auto left = item->property("leftPadding");
        const auto right = item->property("rightPadding");
        bool leftOk = false, rightOk = false;
        const qreal leftPadding = left.toReal(&leftOk);
        const qreal rightPadding = right.toReal(&rightOk);
        QVERIFY(leftOk && rightOk && leftPadding >= 0 && rightPadding >= 0);
        const qreal available = item->width() - leftPadding - rightPadding;
        QVERIFY(std::isfinite(available) && available > 0);
        bool contentOk = false;
        const qreal contentWidth = item->property("contentWidth").toReal(&contentOk);
        QVERIFY(contentOk && std::isfinite(contentWidth) && contentWidth > 0);
        QVERIFY(contentWidth <= available);
        const qreal textWidth = QFontMetricsF(font.value<QFont>()).horizontalAdvance(expected);
        QVERIFY(std::isfinite(textWidth) && textWidth > 0);
        QVERIFY(textWidth <= available);
    };
    verifyFullTextFits(name, drawer->property("title").toString());
    verifyFullTextFits(label, configure->property("text").toString());
    QVERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(configure)));
    auto *touch = QTest::createTouchDevice();
    const auto point = sceneCenter(configure);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("profilesPage"))
                && sceneItem(window->contentItem(), QStringLiteral("profilesPage"))->isVisible());
}

namespace {
template<typename Predicate>
QQuickItem *visibleItemMatching(QQuickItem *item, const Predicate &matches)
{
    if (!item->isVisible())
        return nullptr;
    if (matches(item))
        return item;
    for (auto *child : item->childItems()) {
        if (auto *found = visibleItemMatching(child, matches))
            return found;
    }
    return nullptr;
}

QQuickItem *desktopDrawerHandle(QQuickWindow *window, const QObject *drawer)
{
    return visibleItemMatching(window->contentItem(), [drawer](const QQuickItem *item) {
        return item->isEnabled()
            && item->property("drawer").value<QObject *>() == drawer
            && item->property("menu").value<QObject *>()
            && item->width() > 0 && item->height() > 0;
    });
}

QQuickItem *desktopDrawerAction(QQuickWindow *window, const QObject *action)
{
    return visibleItemMatching(window->contentItem(), [action](const QQuickItem *item) {
        return item->property("action").value<QObject *>() == action;
    });
}
}

void MapViewTest::selectsDisplayLanguageWithTouch()
{
    QSettings settings;
    const auto localeKey = QStringLiteral("localization/preferredLocale");
    const auto originalLocale = settings.value(localeKey).toString();
    const auto nextLocale = originalLocale == QStringLiteral("ar") ? QStringLiteral("de") : QStringLiteral("ar");
    QQmlApplicationEngine engine;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings profileSettings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(profileSettings);
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 310},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("displayLanguageDialog"));
    QVERIFY(drawer && dialog);
    QVERIFY(dialog->property("compactLayout").toBool());
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    const auto tap = [&](QQuickItem *control) {
        QVERIFY(control && control->isVisible() && control->isEnabled());
        const auto point = sceneCenter(control);
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto reveal = [&](QQuickItem *scroll, QQuickItem *row, qreal x) {
        QVERIFY(scroll && row);
        const auto rowInView = [&] {
            return scroll->contains(row->mapToItem(scroll, row->boundingRect().center()));
        };
        const auto start = scroll->mapToScene({x, scroll->height() * 0.8}).toPoint();
        const auto end = scroll->mapToScene({x, scroll->height() * 0.2}).toPoint();
        auto gesture = QTest::touchEvent(window, touch, false);
        for (int attempt = 0; attempt < 8 && !rowInView(); ++attempt) {
            gesture.press(0, start, window).commit();
            for (int step = 1; step <= 6; ++step) {
                QTest::qWait(16);
                gesture.move(0, start + (end - start) * step / 6, window).commit();
            }
            gesture.release(0, end, window).commit();
            QTRY_VERIFY(!scroll->property("moving").toBool());
        }
        QVERIFY2(rowInView(), qPrintable(QStringLiteral("%1: contentY %2, contentHeight %3, height %4, interactive %5")
                                            .arg(scroll->objectName())
                                            .arg(scroll->property("contentY").toReal())
                                            .arg(scroll->property("contentHeight").toReal())
                                            .arg(scroll->height())
                                            .arg(scroll->property("interactive").toBool())));
    };
    const auto openDialog = [&] {
        tap(item(QStringLiteral("compactMapMenu")));
        QTRY_VERIFY(drawer->property("opened").toBool());
        auto *row = item(QStringLiteral("compactDrawerAction-displayLanguageAction"));
        QVERIFY(row);
        auto *scroll = row->parentItem();
        while (scroll && !scroll->property("contentY").isValid())
            scroll = scroll->parentItem();
        QVERIFY(scroll);
        reveal(scroll, row, scroll->width() * 0.6);
        tap(row);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(!drawer->property("visible").toBool());
    };
    const auto footerButton = [dialog](const QString &label) -> QQuickItem * {
        auto *footer = dialog->property("footer").value<QQuickItem *>();
        if (!footer)
            return nullptr;
        for (auto *button : footer->findChildren<QQuickItem *>()) {
            if (button->property("text").toString().remove(QLatin1Char('&')) == label)
                return button;
        }
        return nullptr;
    };
    QSignalSpy confirmed(dialog, SIGNAL(localeConfirmed(QString)));
    QVERIFY(confirmed.isValid());
    const auto choiceName = QStringLiteral("displayLanguageRadio-") + nextLocale;
    openDialog();
    QTRY_VERIFY(item(choiceName) && item(choiceName)->isVisible());
    saveScreenshot(window, QStringLiteral("phone-display-language-initial.png"));
    auto *options = item(QStringLiteral("displayLanguageOptions"));
    QVERIFY(options);
    const auto initialScroll = options->property("contentY").toReal();
    reveal(options, item(choiceName), 4);
    saveScreenshot(window, QStringLiteral("phone-display-language-scrolled.png"));
    QVERIFY(options->property("contentY").toReal() > initialScroll);
    tap(item(choiceName));
    QTRY_COMPARE(dialog->property("selectedLocale").toString(), nextLocale);
    QCOMPARE(dialog->property("preferredLocale").toString(), originalLocale);
    saveScreenshot(window, QStringLiteral("phone-display-language-staged.png"));
    tap(footerButton(QStringLiteral("Cancel")));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(confirmed.size(), 0);

    openDialog();
    QTRY_COMPARE(dialog->property("selectedLocale").toString(), originalLocale);
    reveal(options, item(choiceName), 4);
    tap(item(choiceName));
    tap(footerButton(QStringLiteral("Apply")));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(confirmed.size(), 1);
    QCOMPARE(confirmed.first().first().toString(), nextLocale);
    QTRY_COMPARE(settings.value(localeKey).toString(), nextLocale);
}

void MapViewTest::persistsQuickActions()
{
    MapSearch search;
    QSignalSpy addressReady(&search, &MapSearch::quickActionAddressReady);
    search.lookupQuickActionAddress(QPointF(181, 91), 47);
    QTRY_COMPARE(addressReady.size(), 1);
    QCOMPARE(addressReady.first().at(0).toInt(), 47);
    QVERIFY(addressReady.first().at(1).toString().isEmpty());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("quick.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("Up")).toString(), QStringLiteral("scrollUp"));
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("S")).toString(), QStringLiteral("search"));
    QVERIFY(!profiles.setKeyboardAction(QStringLiteral("unknown"), QStringLiteral("search")));
    QVERIFY(!profiles.setKeyboardAction(QStringLiteral("S"), QStringLiteral("unknown")));
    QVERIFY(profiles.setKeyboardAction(QStringLiteral("S"), QStringLiteral("zoomIn")));
    QVERIFY(profiles.setKeyboardAction(QStringLiteral("C"), QString()));
    QVERIFY(!profiles.setInputDeviceProfile(QStringLiteral("invalid")));
    QVERIFY(profiles.setInputDeviceProfile(QStringLiteral("parrot")));
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("Left")).toString(), QStringLiteral("zoomOut"));
    QVERIFY(profiles.setKeyboardAction(QStringLiteral("Left"), QStringLiteral("search")));
    QVERIFY(profiles.setInputDeviceProfile(QStringLiteral("wunderlinq")));
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("Up")).toString(), QStringLiteral("zoomIn"));
    QVERIFY(profiles.setInputDeviceProfile(QStringLiteral("keyboard")));
    QVERIFY(!profiles.quickActionsEnabled());
    QVERIFY(!profiles.addQuickAction(QStringLiteral("invalid")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("zoomIn")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("zoomOut")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("myLocation")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("orientation")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("tilt")));
    QVERIFY(!profiles.addQuickAction(QStringLiteral("tilt")));
    QVERIFY(profiles.moveQuickAction(QStringLiteral("tilt"), -1));
    QVERIFY(!profiles.moveQuickAction(QStringLiteral("zoomIn"), -1));
    QVERIFY(!profiles.moveQuickAction(QStringLiteral("orientation"), 1));
    QVERIFY(!profiles.moveQuickActionTo(QStringLiteral("missing"), 0));
    QVERIFY(!profiles.moveQuickActionTo(QStringLiteral("tilt"), -1));
    QVERIFY(!profiles.moveQuickActionTo(QStringLiteral("tilt"), 3));
    QVERIFY(!profiles.moveQuickActionTo(QStringLiteral("tilt"), 5));
    profiles.setQuickActionsEnabled(true);
    profiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("S")).toString(), QStringLiteral("search"));
    QVERIFY(!profiles.quickActionsEnabled());
    QVERIFY(profiles.quickActions().isEmpty());
    QVERIFY(profiles.addQuickAction(QStringLiteral("search")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("tilt")));
    QVERIFY(profiles.moveQuickActionTo(QStringLiteral("search"), 1));
    profiles.setActive(QStringLiteral("default"));
    ApplicationProfiles reloaded(settings);
    QCOMPARE(reloaded.keyboardActions().value(QStringLiteral("S")).toString(), QStringLiteral("zoomIn"));
    QCOMPARE(reloaded.keyboardActions().value(QStringLiteral("C")).toString(), QString());
    QVERIFY(reloaded.setInputDeviceProfile(QStringLiteral("parrot")));
    QCOMPARE(reloaded.keyboardActions().value(QStringLiteral("Left")).toString(), QStringLiteral("search"));
    QVERIFY(reloaded.setInputDeviceProfile(QStringLiteral("keyboard")));
    settings.setValue(QStringLiteral("keyboard/default/actions"),
                      QVariantMap{{QStringLiteral("S"), QStringLiteral("invalid")},
                                  {QStringLiteral("C"), 42}});
    QCOMPARE(reloaded.keyboardActions().value(QStringLiteral("S")).toString(), QStringLiteral("search"));
    QCOMPARE(reloaded.keyboardActions().value(QStringLiteral("C")).toString(), QStringLiteral("myLocation"));
    QCOMPARE(reloaded.quickActions(), (QStringList{QStringLiteral("zoomIn"), QStringLiteral("zoomOut"),
                                                   QStringLiteral("myLocation"), QStringLiteral("tilt"),
                                                   QStringLiteral("orientation")}));
    QVERIFY(reloaded.quickActionsEnabled());
    reloaded.setActive(QStringLiteral("bicycle"));
    QCOMPARE(reloaded.quickActions(), (QStringList{QStringLiteral("tilt"), QStringLiteral("search")}));
    reloaded.setActive(QStringLiteral("default"));
    QVERIFY(reloaded.removeQuickAction(QStringLiteral("tilt")));
    QVERIFY(!reloaded.removeQuickAction(QStringLiteral("tilt")));
    for (const auto &id : {QStringLiteral("navDirectionsFrom"), QStringLiteral("navReplaceDestination"),
                           QStringLiteral("navAddDestination"), QStringLiteral("navAddFirstIntermediate")})
        QVERIFY(reloaded.addQuickAction(id));
    ApplicationProfiles navigationReloaded(settings);
    for (const auto &id : {QStringLiteral("navDirectionsFrom"), QStringLiteral("navReplaceDestination"),
                           QStringLiteral("navAddDestination"), QStringLiteral("navAddFirstIntermediate")})
        QVERIFY(navigationReloaded.quickActions().contains(id));
    for (const auto &id : {QStringLiteral("nav.voice"), QStringLiteral("add.favorite"),
                           QStringLiteral("add.marker"), QStringLiteral("gpx.add")}) {
        QVERIFY(navigationReloaded.addQuickAction(id));
        QVERIFY(!navigationReloaded.addQuickAction(id));
    }
    ApplicationProfiles placesReloaded(settings);
    for (const auto &id : {QStringLiteral("nav.voice"), QStringLiteral("add.favorite"),
                           QStringLiteral("add.marker"), QStringLiteral("gpx.add")})
        QVERIFY(placesReloaded.quickActions().contains(id));
    QVERIFY(placesReloaded.moveQuickActionTo(QStringLiteral("gpx.add"), 0));
    placesReloaded.setMapQuickActionChoices(QStringLiteral("mapsource.change"),
                                            {QStringLiteral("2"), QStringLiteral("1"), QStringLiteral("2")});
    ApplicationProfiles configuredReloaded(settings);
    QCOMPARE(configuredReloaded.quickActions().first(), QStringLiteral("gpx.add"));
    QCOMPARE(configuredReloaded.mapQuickActionChoices(QStringLiteral("mapsource.change")),
             (QStringList{QStringLiteral("2"), QStringLiteral("1")}));
    QVERIFY(configuredReloaded.addQuickAction(QStringLiteral("tracks.showhide")));
    configuredReloaded.setMapQuickActionChoices(QStringLiteral("tracks.showhide"),
                                                 {QStringLiteral("a.gpx"), QStringLiteral("b.gpx"),
                                                  QStringLiteral("a.gpx")});
    ApplicationProfiles tracksReloaded(settings);
    QVERIFY(tracksReloaded.quickActions().contains(QStringLiteral("tracks.showhide")));
    QCOMPARE(tracksReloaded.mapQuickActionChoices(QStringLiteral("tracks.showhide")),
             (QStringList{QStringLiteral("a.gpx"), QStringLiteral("b.gpx")}));
    tracksReloaded.setSavedQuickActionOptions("gpx.add", {{"track", "a.gpx"}, {"name", "Camp"}, {"predefined", true}});
    tracksReloaded.setSavedQuickActionOptions("add.favorite", {{"name", "Home"}, {"category", "Trips"}, {"dialog", false}});
    tracksReloaded.setActive(QStringLiteral("bicycle"));
    QVERIFY(tracksReloaded.mapQuickActionChoices(QStringLiteral("tracks.showhide")).isEmpty());
    QVERIFY(tracksReloaded.savedQuickActionOptions("gpx.add").isEmpty());
    tracksReloaded.setMapQuickActionChoices("tracks.showhide", {"a.gpx", "other.gpx"});
    tracksReloaded.relocateQuickActionTracks({{"a.gpx", "folder/new.gpx"}});
    QCOMPARE(tracksReloaded.mapQuickActionChoices("tracks.showhide"), (QStringList{"folder/new.gpx", "other.gpx"}));
    tracksReloaded.setActive(QStringLiteral("default"));
    QCOMPARE(tracksReloaded.mapQuickActionChoices("tracks.showhide"), (QStringList{"folder/new.gpx", "b.gpx"}));
    ApplicationProfiles optionsReloaded(settings);
    QCOMPARE(optionsReloaded.savedQuickActionOptions("gpx.add").value("track").toString(), QStringLiteral("folder/new.gpx"));
    QCOMPARE(optionsReloaded.savedQuickActionOptions("gpx.add").value("name").toString(), QStringLiteral("Camp"));
    QCOMPARE(optionsReloaded.savedQuickActionOptions("add.favorite").value("category").toString(), QStringLiteral("Trips"));
    configuredReloaded.setActive(QStringLiteral("bicycle"));
    QVERIFY(configuredReloaded.mapQuickActionChoices(QStringLiteral("mapsource.change")).isEmpty());
    const QStringList androidNavigation{QStringLiteral("nav.startstop"), QStringLiteral("nav.resumepause"),
        QStringLiteral("nav.directions"), QStringLiteral("nav.destination.replace"),
        QStringLiteral("nav.destination.add"), QStringLiteral("nav.intermediate.add"),
        QStringLiteral("nav.autozoom"), QStringLiteral("nav.destination.remove"), QStringLiteral("change.profile.next"),
        QStringLiteral("change.profile.previous"), QStringLiteral("location.simulation"),
        QStringLiteral("navigation.view.showhide")};
    for (const auto &id : androidNavigation) {
        QVERIFY(placesReloaded.addQuickAction(id));
        QVERIFY(!placesReloaded.addQuickAction(id));
    }
    ApplicationProfiles androidReloaded(settings);
    for (const auto &id : androidNavigation)
        QVERIFY(androidReloaded.quickActions().contains(id));
    QVERIFY(androidReloaded.navigationQuickActionManual(QStringLiteral("nav.directions")));
    QVERIFY(!androidReloaded.navigationQuickActionConfirmStop());
    androidReloaded.setNavigationQuickActionManual(QStringLiteral("nav.directions"), false);
    androidReloaded.setNavigationQuickActionConfirmStop(true);
    androidReloaded.setGpxSimulationQuickAction({{QStringLiteral("selected"), true},
        {QStringLiteral("file"), QStringLiteral("/test/route.gpx")},
        {QStringLiteral("speedup"), 2.5}, {QStringLiteral("cutoff"), 120}});
    ApplicationProfiles navigationOptionsReloaded(settings);
    QVERIFY(!navigationOptionsReloaded.navigationQuickActionManual(QStringLiteral("nav.directions")));
    QVERIFY(navigationOptionsReloaded.navigationQuickActionManual(QStringLiteral("nav.destination.add")));
    QVERIFY(navigationOptionsReloaded.navigationQuickActionConfirmStop());
    QCOMPARE(navigationOptionsReloaded.gpxSimulationQuickAction().value(QStringLiteral("file")).toString(), QStringLiteral("/test/route.gpx"));
    QCOMPARE(navigationOptionsReloaded.gpxSimulationQuickAction().value(QStringLiteral("speedup")).toDouble(), 2.5);
    QCOMPARE(navigationOptionsReloaded.gpxSimulationQuickAction().value(QStringLiteral("cutoff")).toInt(), 120);
    navigationOptionsReloaded.setGpxSimulationQuickAction({{QStringLiteral("speedup"), 9}});
    QCOMPARE(navigationOptionsReloaded.gpxSimulationQuickAction().value(QStringLiteral("speedup")).toDouble(), 2.5);
    navigationOptionsReloaded.setActive(QStringLiteral("bicycle"));
    QVERIFY(navigationOptionsReloaded.navigationQuickActionManual(QStringLiteral("nav.directions")));
    QVERIFY(!navigationOptionsReloaded.navigationQuickActionConfirmStop());
    QVERIFY(!navigationOptionsReloaded.gpxSimulationQuickAction().value(QStringLiteral("selected")).toBool());
    androidReloaded.setActive(QStringLiteral("bicycle"));
    for (const auto &id : androidNavigation)
        QVERIFY(!androidReloaded.quickActions().contains(id));
    const QStringList mapActions{"daynight.switch", "map.scroll.up", "map.scroll.down",
                                 "map.scroll.left", "map.scroll.right", "mapoverlay.change", "mapunderlay.change"};
    androidReloaded.setActive(QStringLiteral("default"));
    for (const auto &id : mapActions)
        QVERIFY(androidReloaded.addQuickAction(id));
    ApplicationProfiles mapReloaded(settings);
    for (const auto &id : mapActions)
        QVERIFY(mapReloaded.quickActions().contains(id));
    mapReloaded.setMapQuickActionChoices("mapoverlay.change", {"none", "online:Survey"});
    mapReloaded.setMapQuickActionChoices("mapunderlay.change", {"online:Survey", "none"});
    mapReloaded.setMapQuickActionShowsDialog("mapoverlay.change", true);
    mapReloaded.setMapQuickActionShowsDialog("invalid", true);
    ApplicationProfiles layerReloaded(settings);
    QCOMPARE(layerReloaded.mapQuickActionChoices("mapoverlay.change"), (QStringList{"none", "online:Survey"}));
    QCOMPARE(layerReloaded.mapQuickActionChoices("mapunderlay.change"), (QStringList{"online:Survey", "none"}));
    QVERIFY(layerReloaded.mapQuickActionShowsDialog("mapoverlay.change"));
    QVERIFY(!layerReloaded.mapQuickActionShowsDialog("invalid"));
    layerReloaded.setActive("bicycle");
    QVERIFY(layerReloaded.mapQuickActionChoices("mapoverlay.change").isEmpty());
    QVERIFY(!layerReloaded.mapQuickActionShowsDialog("mapoverlay.change"));
    settings.setValue("quickActions/bicycle/list", QStringList{"change.map.orientation", "orientation", "map.zoom.in", "map.zoom.out"});
    QCOMPARE(layerReloaded.quickActions(), (QStringList{"orientation", "zoomIn", "zoomOut"}));
    QVERIFY(layerReloaded.addQuickAction("daynight.switch"));
    ApplicationProfiles migrated(settings);
    migrated.setActive("bicycle");
    QCOMPARE(migrated.quickActions(), (QStringList{"orientation", "zoomIn", "zoomOut", "daynight.switch"}));
}

void MapViewTest::mapModeQuickActionWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("quick-mode.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction("daynight.switch"));
    QVERIFY(profiles.addQuickAction("map.scroll.right"));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
QVERIFY(window && QTest::qWaitForWindowActive(window));
window->showMaximized();
QTRY_COMPARE(window->visibility(), QWindow::Maximized);
auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    map->setPalette(MapView::Day);
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    const auto tap = [window, touch](QQuickItem *target) {
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("quickActionsButton") && item("quickActionsButton")->isVisible());
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-daynight.switch") && item("quickActionRun-daynight.switch")->isVisible());
    tap(item("quickActionRun-daynight.switch"));
    QTRY_COMPARE(map->palette(), MapView::Night);
    saveScreenshot(window, QStringLiteral("phone-quick-map-night.png"));
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-daynight.switch") && item("quickActionRun-daynight.switch")->isVisible());
    tap(item("quickActionRun-daynight.switch"));
    QTRY_COMPARE(map->palette(), MapView::Day);
    const auto center = map->center();
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-map.scroll.right") && item("quickActionRun-map.scroll.right")->isVisible());
    tap(item("quickActionRun-map.scroll.right"));
    QTRY_VERIFY(map->center() != center);
}

void MapViewTest::mapLayerQuickActionsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto xml = directory.filePath("catalog.xml");
    QVERIFY(MapDownloadFixtures::writeFile(xml, "<tile_sources>"
        "<tile_source name=\"Survey\" url_template=\"https://tiles.example/{z}/{x}/{y}.png\"/>"
        "</tile_sources>"));
    OnlineRasterSources sources(directory.filePath("installed.xml"), directory.filePath("tiles"), QUrl::fromLocalFile(xml));
    sources.refresh();
    QTRY_VERIFY(!sources.loading());
    QVERIFY(sources.install("Survey"));
    QSettings settings(directory.filePath("quick-layer.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction("mapoverlay.change"));
    QVERIFY(profiles.addQuickAction("mapsource.change"));
    QVERIFY(profiles.addQuickAction("mapstyle.change"));
    profiles.setMapQuickActionChoices("mapoverlay.change", {"online:Survey", "none"});
    profiles.setMapQuickActionChoices("mapsource.change", {QString::number(MapView::OfflineVector), "online:Survey"});
    profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("onlineRasterSources"), QVariant::fromValue(&sources)},
                                 {QStringLiteral("startupMaps"), QVariantList{testMap()}}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
QVERIFY(window && QTest::qWaitForWindowActive(window));
window->showMaximized();
QTRY_COMPARE(window->visibility(), QWindow::Maximized);
auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    map->setRasterLayersEnabled(true);
    MapSession session(*map, settings, &profiles, &sources);
    session.restore();
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    const auto tap = [window, touch](QQuickItem *target) {
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("quickActionsButton") && item("quickActionsButton")->isVisible());
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapoverlay.change") && item("quickActionRun-mapoverlay.change")->isVisible());
    tap(item("quickActionRun-mapoverlay.change"));
    QTRY_VERIFY(map->rasterOverlay());
    QCOMPARE(map->onlineRasterSource(MapView::OverlayRaster), QStringLiteral("Survey"));
    QCOMPARE(settings.value(QStringLiteral("map/onlineOverlaySource")).toString(), QStringLiteral("Survey"));
    saveScreenshot(window, QStringLiteral("phone-quick-map-overlay.png"));
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapoverlay.change") && item("quickActionRun-mapoverlay.change")->isVisible());
    tap(item("quickActionRun-mapoverlay.change"));
    QTRY_VERIFY(!map->rasterOverlay());
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapsource.change") && item("quickActionRun-mapsource.change")->isVisible());
    tap(item("quickActionRun-mapsource.change"));
    QTRY_COMPARE(map->mapSource(), MapView::OnlineRaster);
    QCOMPARE(map->onlineRasterSource(MapView::BaseRaster), QStringLiteral("Survey"));
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapstyle.change") && item("quickActionRun-mapstyle.change")->isVisible());
    tap(item("quickActionRun-mapstyle.change"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("topo"));
    profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapstyle.change") && item("quickActionRun-mapstyle.change")->isVisible());
    tap(item("quickActionRun-mapstyle.change"));
    QTRY_VERIFY(item("mapQuickActionChoose-default") && item("mapQuickActionChoose-default")->isVisible());
    auto *chooser = window->findChild<QObject *>(QStringLiteral("mapQuickActionChooser"));
    QVERIFY(chooser);
    QTRY_VERIFY(chooser->property("opened").toBool());
    auto *defaultChoice = item("mapQuickActionChoose-default");
    auto *popupItem = qobject_cast<QQuickItem *>(chooser->property("contentItem").value<QObject *>());
    QVERIFY(popupItem);
    QTRY_VERIFY(QRect(QPoint(0, 0), window->size()).contains(sceneCenter(defaultChoice)));
    QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(defaultChoice))));
    tap(defaultChoice);
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_VERIFY2_WITH_TIMEOUT(map->mapStyle() == QStringLiteral("default"), qPrintable(map->mapStyleError()), 5000);
    // Cycling skips a disabled plugin style while retaining the configured choice.
    profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    const QStringList cycleStyles{"nautical", "topo"};
    profiles.setMapQuickActionChoices("mapstyle.change", cycleStyles);
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapstyle.change") && item("quickActionRun-mapstyle.change")->isVisible());
    tap(item("quickActionRun-mapstyle.change"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("topo"));
    QCOMPARE(profiles.mapQuickActionChoices("mapstyle.change"), cycleStyles);
    QVERIFY(map->setMapAppearance(QStringLiteral("default"), map->mapMagnifier(), map->mapTextScale()));
    profiles.setMapQuickActionShowsDialog("mapstyle.change", true);

    const auto runStyleAction = [&] {
        tap(item("quickActionsButton"));
        QTRY_VERIFY(item("quickActionRun-mapstyle.change") && item("quickActionRun-mapstyle.change")->isVisible());
        tap(item("quickActionRun-mapstyle.change"));
    };
    const QStringList unavailableStyles{"removed-custom-style", "nautical"};
    profiles.setMapQuickActionChoices("mapstyle.change", unavailableStyles);
    runStyleAction();
    QTest::qWait(300);
    QVERIFY(!chooser->property("visible").toBool());
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    QCOMPARE(profiles.mapQuickActionChoices("mapstyle.change"), unavailableStyles);

    const QStringList savedStyles{"removed-custom-style", "nautical", "topo"};
    profiles.setMapQuickActionChoices("mapstyle.change", savedStyles);
    runStyleAction();
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(!item("mapQuickActionChoose-removed-custom-style"));
    QVERIFY(!item("mapQuickActionChoose-nautical"));
    QTRY_VERIFY(item("mapQuickActionChoose-topo") && item("mapQuickActionChoose-topo")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-quick-style-nautical-disabled.png"));
    tap(item("mapQuickActionChoose-topo"));
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("topo"));

    profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    QVERIFY(plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), true));
    runStyleAction();
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("nautical"));
    profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    runStyleAction();
    QTRY_VERIFY(chooser->property("opened").toBool());
    QTRY_VERIFY(item("mapQuickActionChoose-nautical") && item("mapQuickActionChoose-nautical")->isVisible());
    QTRY_VERIFY(item("mapQuickActionChoose-topo") && item("mapQuickActionChoose-topo")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-quick-style-nautical-enabled.png"));
    tap(item("mapQuickActionChoose-nautical"));
    QTRY_VERIFY(!chooser->property("visible").toBool());

    // The chosen value can outlive the menu snapshot when a plugin is disabled.
    QVERIFY(plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), false));
    QVERIFY(map->setMapAppearance(QStringLiteral("topo"), map->mapMagnifier(), map->mapTextScale()));
    QVERIFY(QMetaObject::invokeMethod(window, "runQuickAction",
        Q_ARG(QVariant, QStringLiteral("mapstyle.change")), Q_ARG(QVariant, false),
        Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QStringLiteral("nautical"))));
    QCOMPARE(map->mapStyle(), QStringLiteral("topo"));
    profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    runStyleAction();
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("topo"));
    QCOMPARE(profiles.mapQuickActionChoices("mapstyle.change"), savedStyles);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    const auto copiedSettings = directory.filePath("quick-layer-reopened.ini");
    QVERIFY(QFile::copy(directory.filePath("quick-layer.ini"), copiedSettings));
    QSettings reopenedStyles(copiedSettings, QSettings::IniFormat);
    ApplicationProfiles restoredStyles(reopenedStyles);
    QCOMPARE(restoredStyles.mapQuickActionChoices("mapstyle.change"), savedStyles);
    profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});
    profiles.setMapQuickActionShowsDialog("mapstyle.change", true);

    // A removed custom style must not prevent choosing the remaining valid styles.
    const QStringList mixedStyles{"removed-custom-style", "default", "topo"};
    profiles.setMapQuickActionChoices("mapstyle.change", mixedStyles);
    runStyleAction();
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(!item("mapQuickActionChoose-removed-custom-style"));
    QTRY_VERIFY(item("mapQuickActionChoose-default") && item("mapQuickActionChoose-default")->isVisible());
    QTRY_VERIFY(item("mapQuickActionChoose-topo") && item("mapQuickActionChoose-topo")->isVisible());
    QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(item("mapQuickActionChoose-default")))));
    saveScreenshot(window, QStringLiteral("phone-quick-style-mixed.png"));
    tap(item("mapQuickActionChoose-default"));
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_VERIFY2_WITH_TIMEOUT(map->mapStyle() == QStringLiteral("default"), qPrintable(map->mapStyleError()), 5000);
    QCOMPARE(profiles.mapQuickActionChoices("mapstyle.change"), mixedStyles);
    profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});

    // A configured local file can disappear after configuration. Keep the
    // current layer intact instead of replacing it with an invalid source.
    profiles.setMapQuickActionChoices("mapoverlay.change", {"local:file:///does-not-exist/tiles.sqlitedb"});
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapoverlay.change") && item("quickActionRun-mapoverlay.change")->isVisible());
    tap(item("quickActionRun-mapoverlay.change"));
    QVERIFY(!map->rasterOverlay());
    QCOMPARE(map->onlineRasterSource(MapView::OverlayRaster), QStringLiteral("Survey"));
    profiles.setMapQuickActionChoices("mapoverlay.change", {"online:Survey", "none"});
    auto *profilesAction = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    QTRY_VERIFY(item("profilesPage") && item("profilesPage")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "configureQuickActionsRequested"));
    QTRY_VERIFY(item("quickActionsPage") && item("quickActionsPage")->isVisible());
    waitForLayers(window);
    QVERIFY(!item("quickActionOption-mapstyle.change-nautical"));
    profiles.setMapQuickActionChoices("mapstyle.change", savedStyles);
    QTRY_VERIFY(item("quickActionOption-mapstyle.change-nautical"));
    QVERIFY(item("quickActionOption-mapstyle.change-nautical")->property("checked").toBool());
    profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});
    QTRY_VERIFY(!item("quickActionOption-mapstyle.change-nautical"));
    QVERIFY(!item("quickActionOption-mapstyle.change-skimap"));
    QVERIFY(plugins.setEnabled(QStringLiteral("skimaps.plugin"), true));
    QTRY_VERIFY(item("quickActionOption-mapstyle.change-skimap"));
    auto *skiChoice = item("quickActionOption-mapstyle.change-skimap");
    auto *flick = skiChoice->parentItem();
    while (flick && !flick->property("contentY").isValid())
        flick = flick->parentItem();
    QVERIFY(flick);
    const auto visibleInClips = [window, flick](QQuickItem *control) {
        const auto center = control->mapToScene({control->width() / 2, control->height() / 2});
        if (!QRectF(QPointF(), QSizeF(window->size())).contains(center))
            return false;
        if (!flick->contains(flick->mapFromScene(center)))
            return false;
        for (auto *parent = control->parentItem(); parent; parent = parent->parentItem()) {
            if (parent->clip() && !parent->contains(parent->mapFromScene(center)))
                return false;
        }
        return true;
    };
    const auto initialY = flick->property("contentY").toReal();
    const QPoint start(window->width() / 2, window->height() * 3 / 4);
    const QPoint end(window->width() / 2, window->height() / 3);
    for (int swipe = 0; swipe < 8 && (swipe == 0 || !visibleInClips(skiChoice)); ++swipe) {
        auto sequence = QTest::touchEvent(window, touch);
        sequence.press(0, start, window).commit();
        for (int step = 1; step <= 12; ++step) {
            QTest::qWait(20);
            sequence.move(0, start + (end - start) * step / 12, window).commit();
        }
        sequence.release(0, end, window).commit();
        QTest::qWait(500);
    }
    QTRY_VERIFY(!flick->property("moving").toBool());
    QVERIFY(flick->property("contentY").toReal() > initialY);
    QTRY_VERIFY(skiChoice->isVisible() && skiChoice->isEnabled());
    QVERIFY(visibleInClips(skiChoice));
    saveScreenshot(window, QStringLiteral("phone-ski-quick-action-option.png"));
    tap(skiChoice);
    QTRY_VERIFY(profiles.mapQuickActionChoices("mapstyle.change").contains("skimap"));
    QVERIFY(plugins.setEnabled(QStringLiteral("skimaps.plugin"), false));
    QTRY_VERIFY(item("quickActionOption-mapstyle.change-skimap"));
    ApplicationProfiles savedWithSki(settings);
    QVERIFY(savedWithSki.mapQuickActionChoices("mapstyle.change").contains("skimap"));
    skiChoice = item("quickActionOption-mapstyle.change-skimap");
    QTest::qWait(500);
    QVERIFY(skiChoice && visibleInClips(skiChoice));
    QVERIFY(skiChoice->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-ski-quick-action-retained.png"));
    tap(skiChoice);
    QTRY_VERIFY(!profiles.mapQuickActionChoices("mapstyle.change").contains("skimap"));
    QTRY_VERIFY(!item("quickActionOption-mapstyle.change-skimap"));
    auto *choice = item("quickActionOption-mapoverlay.change-online:Survey");
    QVERIFY(choice);
    revealControl(choice);
    QTRY_VERIFY(!flick->property("moving").toBool());
    QTRY_VERIFY(choice->isVisible() && choice->isEnabled() && visibleInClips(choice));
    QTest::qWait(500);
    QVERIFY(visibleInClips(choice));
    tap(choice);
    QTRY_VERIFY(!profiles.mapQuickActionChoices("mapoverlay.change").contains("online:Survey"));
    ApplicationProfiles reloaded(settings);
    QCOMPARE(reloaded.mapQuickActionChoices("mapoverlay.change"), (QStringList{"none"}));
    QVERIFY(reloaded.mapQuickActionShowsDialog("mapstyle.change"));
}

void MapViewTest::overlayQuickActionsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"/><trkpt lat=\"56\" lon=\"24.1\"/>"
        "</trkseg></trk></gpx>";
    for (const auto &name : {"a.gpx", "b.gpx", "c.gpx"})
        QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(name), gpx));
    QSettings settings(directory.filePath("profiles.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction("favorites.showhide"));
    QVERIFY(profiles.addQuickAction("gpx.showhide"));
    QVERIFY(profiles.addQuickAction("tracks.showhide"));
    profiles.setMapQuickActionChoices("tracks.showhide", {"a.gpx", "c.gpx", "missing.gpx"});
    QVERIFY(profiles.addQuickAction("nav.voice"));
    QVERIFY(profiles.addQuickAction("add.marker"));
    QVERIFY(profiles.addQuickAction("gpx.add"));
    QVERIFY(profiles.addQuickAction("add.favorite"));
    Tracks tracks(directory.path());
    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, directory.filePath("recording.sqlite"), &settings);
    MapMarkers markers(directory.filePath("markers.json"));
    Favorites favorites(directory.filePath("favorites.gpx"));
    connect(&tracks, &Tracks::tracksRelocated, &profiles, &ApplicationProfiles::relocateQuickActionTracks);
    QVERIFY(tracks.setShownFiles({"a.gpx", "b.gpx"}));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720},
                                 {"startupMaps", QVariantList{testMap()}},
                                 {"profiles", QVariant::fromValue(&profiles)},
                                 {"tracks", QVariant::fromValue(&tracks)},
                                 {"recorder", QVariant::fromValue(&recorder)},
                                 {"favorites", QVariant::fromValue(&favorites)},
                                 {"markers", QVariant::fromValue(&markers)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    window->showFullScreen();
    QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    auto *menu = window->findChild<QObject *>("quickActionsMenu");
    QVERIFY(menu);
    auto *profilesAction = window->findChild<QObject *>("profilesAction");
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), "profilesPage"));
    QVERIFY(QMetaObject::invokeMethod(sceneItem(window->contentItem(), "profilesPage"),
                                      "configureQuickActionsRequested"));
    QTRY_VERIFY(sceneItem(window->contentItem(), "quickActionTracksAsk"));
    waitForLayers(window);
    auto *askSetting = sceneItem(window->contentItem(), "quickActionTracksAsk");
    revealControl(askSetting);
    saveScreenshot(window, QStringLiteral("phone-quick-settings-before-touch.png"));
    const auto askPoint = sceneCenter(askSetting);
    QTest::touchEvent(window, touch).press(0, askPoint, window);
    QTest::touchEvent(window, touch).release(0, askPoint, window);
    QTRY_VERIFY(profiles.savedQuickActionOptions("tracks.showhide").value("ask").toBool());
    saveScreenshot(window, QStringLiteral("phone-quick-settings-before-second-touch.png"));
    QTest::touchEvent(window, touch).press(0, askPoint, window);
    QTest::touchEvent(window, touch).release(0, askPoint, window);
    QTRY_VERIFY(!profiles.savedQuickActionOptions("tracks.showhide").value("ask").toBool());
    auto *stack = window->property("pageStack").value<QObject *>();
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers && QMetaObject::invokeMethod(layers, "clear"));
    waitForLayers(window);
    int touchCapture = 0;
    const auto tap = [touch, &touchCapture](QQuickItem *target) {
        QVERIFY(target && target->isVisible());
        auto *window = target->window();
        saveScreenshot(window, QStringLiteral("phone-quick-before-touch-%1.png").arg(++touchCapture, 2, 10, QLatin1Char('0')));
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto run = [&](const QString &id) {
        QTRY_VERIFY(!menu->property("opened").toBool());
        tap(sceneItem(window->contentItem(), "quickActionsButton"));
        QTRY_VERIFY(menu->property("opened").toBool());
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        auto *action = sceneItem(content, "quickActionRun-" + id);
        QTRY_VERIFY(action && action->isVisible());
        tap(action);
    };
    run("favorites.showhide");
    QTRY_VERIFY(!profiles.showFavorites());
    QTRY_VERIFY(!map->showFavorites());
    ApplicationProfiles reloaded(settings);
    QVERIFY(!reloaded.showFavorites());
    QVERIFY(reloaded.quickActions().contains("favorites.showhide"));
    QVERIFY(reloaded.quickActions().contains("gpx.showhide"));
    reloaded.setActive("bicycle");
    QVERIFY(reloaded.showFavorites());
    run("tracks.showhide");
    QTRY_COMPARE(tracks.shownFiles(), (QStringList{"a.gpx", "b.gpx", "c.gpx"}));
    run("tracks.showhide");
    QTRY_COMPARE(tracks.shownFiles(), (QStringList{"b.gpx"}));
    run("tracks.showhide");
    QTRY_COMPARE(tracks.shownFiles(), (QStringList{"a.gpx", "b.gpx", "c.gpx"}));
    profiles.setSavedQuickActionOptions("tracks.showhide", {{"ask", true}});
    run("tracks.showhide");
    auto *visibility = window->findChild<QObject *>("quickTrackVisibilityDialog");
    QTRY_VERIFY(visibility && visibility->property("opened").toBool());
    auto *cancelVisibility = sceneItem(window->contentItem(), "cancelTrackVisibility");
    QTRY_VERIFY(cancelVisibility && cancelVisibility->isVisible());
    tap(cancelVisibility);
    QTRY_VERIFY(!visibility->property("opened").toBool());
    QCOMPARE(tracks.shownFiles(), (QStringList{"a.gpx", "b.gpx", "c.gpx"}));
    run("tracks.showhide");
    QTRY_VERIFY(visibility->property("opened").toBool());
    auto *recordingVisibility = sceneItem(window->contentItem(), "stageCurrentRecordingVisibility");
    QTRY_VERIFY(recordingVisibility && recordingVisibility->isVisible());
    auto *accessibleRecording = QAccessible::queryAccessibleInterface(recordingVisibility);
    QVERIFY(accessibleRecording);
    QCOMPARE(accessibleRecording->role(), QAccessible::CheckBox);
    QCOMPARE(accessibleRecording->text(QAccessible::Name), QStringLiteral("Show current track recording on map"));
    QVERIFY(accessibleRecording->state().checked);
    tap(recordingVisibility);
    QTRY_VERIFY(!accessibleRecording->state().checked);
    auto *applyVisibility = sceneItem(window->contentItem(), "applyTrackVisibility");
    QTRY_VERIFY(applyVisibility && applyVisibility->isEnabled());
    tap(applyVisibility);
    QTRY_VERIFY(!visibility->property("opened").toBool());
    QVERIFY(!recorder.shown());
    recorder.setShown(true);
    profiles.setSavedQuickActionOptions("tracks.showhide", {{"ask", false}});
    profiles.setMapQuickActionChoices("tracks.showhide", {"@current-recording"});
    run("tracks.showhide");
    QTRY_VERIFY(!recorder.shown());
    run("tracks.showhide");
    QTRY_VERIFY(recorder.shown());
    profiles.setMapQuickActionChoices("tracks.showhide", {"a.gpx", "c.gpx", "missing.gpx"});
    run("gpx.showhide");
    QTRY_VERIFY(tracks.shownFiles().isEmpty());
    Tracks reopened(directory.path());
    QVERIFY(reopened.shownFiles().isEmpty());
    QVERIFY(QFile::remove(directory.filePath("b.gpx")));
    QVERIFY(reopened.toggleAllShown());
    QCOMPARE(reopened.shownFiles(), (QStringList{"a.gpx", "c.gpx"}));
    Tracks restored(directory.path());
    QCOMPARE(restored.shownFiles(), (QStringList{"a.gpx", "c.gpx"}));
    QVERIFY(restored.toggleAllShown());
    const int row = restored.rowForFile("a.gpx");
    QVERIFY(row >= 0);
    QCOMPARE(restored.renameTrack(row, "renamed"), QStringLiteral("renamed"));
    QVERIFY(restored.toggleAllShown());
    QCOMPARE(restored.shownFiles(), (QStringList{"renamed.gpx", "c.gpx"}));
    QCOMPARE(restored.renameTrack(restored.rowForFile("renamed.gpx"), "a"), QStringLiteral("a"));
    run("favorites.showhide");
    QTRY_VERIFY(profiles.showFavorites());
    const bool muted = map->routePlanner()->voiceMuted();
    run("nav.voice");
    QTRY_COMPARE(map->routePlanner()->voiceMuted(), !muted);
    run("nav.voice");
    QTRY_COMPARE(map->routePlanner()->voiceMuted(), muted);
    QVERIFY(profiles.removeQuickAction("favorites.showhide"));
    QVERIFY(profiles.removeQuickAction("gpx.showhide"));
    QVERIFY(profiles.removeQuickAction("tracks.showhide"));
    QVERIFY(profiles.removeQuickAction("nav.voice"));
    run("add.marker");
    auto *cancel = sceneItem(window->contentItem(), "navigationPointCancel");
    QTRY_VERIFY(cancel && cancel->isVisible());
    tap(cancel);
    QCOMPARE(markers.rowCount(), 0);
    run("add.marker");
    auto *confirm = sceneItem(window->contentItem(), "navigationPointConfirm");
    QTRY_VERIFY(confirm && confirm->isVisible());
    tap(confirm);
    QTRY_COMPARE(markers.rowCount(), 1);
    MapMarkers reopenedMarkers(directory.filePath("markers.json"));
    QCOMPARE(reopenedMarkers.rowCount(), 1);
    profiles.setSavedQuickActionOptions("add.marker", {{"manual", false}});
    run("add.marker");
    QTRY_COMPARE(markers.rowCount(), 2);
    QVERIFY(!confirm->isVisible());
    run("gpx.add");
    QTRY_VERIFY(cancel && cancel->isVisible());
    tap(cancel);
    auto *waypoint = window->findChild<QObject *>("trackWaypointDialog");
    QVERIFY(waypoint);
    QVERIFY(!waypoint->property("opened").toBool());
    run("gpx.add");
    QTRY_VERIFY(confirm && confirm->isVisible());
    tap(confirm);
    QTRY_VERIFY(waypoint->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-quick-waypoint.png"));
    QMetaObject::invokeMethod(waypoint, "close");
    profiles.setSavedQuickActionOptions("add.favorite", {{"name", "Camp"}, {"category", "Trips"}, {"dialog", false}});
    run("add.favorite");
    QTRY_VERIFY(confirm && confirm->isVisible());
    tap(confirm);
    QTRY_COMPARE(favorites.rowCount(), 1);
    Favorites reopenedFavorites(directory.filePath("favorites.gpx"));
    QCOMPARE(reopenedFavorites.rowCount(), 1);
    profiles.setSavedQuickActionOptions("add.favorite", {{"dialog", false}, {"manual", false}});
    run("add.favorite");
    auto *addressDialog = window->findChild<QObject *>("quickAddressDialog");
    auto *favoriteDialog = window->findChild<QObject *>("addFavoriteDialog");
    QTRY_VERIFY((addressDialog && addressDialog->property("opened").toBool())
                || (favoriteDialog && favoriteDialog->property("opened").toBool())
                || favorites.rowCount() == 2);
    QTRY_VERIFY(!addressDialog->property("opened").toBool());
    if (favoriteDialog->property("opened").toBool())
        QVERIFY(QMetaObject::invokeMethod(favoriteDialog, "close"));
    else
        QCOMPARE(favorites.rowCount(), 2);
    recorder.start();
    profiles.setSavedQuickActionOptions("gpx.add", {{"track", "@current-recording"},
        {"predefined", true}, {"name", "Recording waypoint"}, {"address", "Trail"}});
    run("gpx.add");
    QTRY_VERIFY(confirm && confirm->isVisible());
    tap(confirm);
    QTRY_COMPARE(recorder.waypoints().size(), 1);
    QCOMPARE(recorder.waypoints().first().toMap().value("address").toString(), QStringLiteral("Trail"));
    profiles.setSavedQuickActionOptions("gpx.add", {{"track", "a.gpx"}, {"predefined", true},
        {"name", "Spring"}, {"category", "Water"}, {"description", "Safe"},
        {"address", "Forest road"}, {"color", "#ff0000"}, {"icon", "special_star"}, {"background", "circle"}});
    run("gpx.add");
    QTRY_VERIFY(confirm && confirm->isVisible());
    tap(confirm);
    QFile updated(directory.filePath("a.gpx"));
    QVERIFY(updated.open(QIODevice::ReadOnly));
    const auto contents = updated.readAll();
    QVERIFY(contents.contains("Spring"));
    QVERIFY(contents.contains("Forest road"));
    QVERIFY(contents.contains("Water"));
    QVERIFY(contents.contains("Safe"));
    const auto savedPoints = tracks.overview(tracks.rowForFile("a.gpx")).value("waypoints").toList();
    QCOMPARE(savedPoints.size(), 1);
    const auto savedPoint = savedPoints.first().toMap();
    QCOMPARE(savedPoint.value("address").toString(), QStringLiteral("Forest road"));
    QVERIFY(!tracks.addWaypoint("a.gpx", QPointF(24, 56), "Invalid", {}, {},
                                {{"color", "invalid-color"}}));
    QCOMPARE(tracks.overview(tracks.rowForFile("a.gpx")).value("waypoints").toList().size(), 1);
    QVERIFY(!tracks.addWaypoint("missing.gpx", QPointF(24, 56), "Missing", {}, {}));
    QVERIFY(!tracks.setShownFiles({"missing.gpx"}));
    QVERIFY(tracks.updateWaypoint("a.gpx", savedPoint, "Spring renamed", "Water", "Safe",
                                  {{"color", "#ff0000"}, {"icon", "special_star"}, {"background", "circle"}}));
    const auto updatedPoint = tracks.overview(tracks.rowForFile("a.gpx")).value("waypoints").toList().first().toMap();
    QCOMPARE(updatedPoint.value("address").toString(), QStringLiteral("Forest road"));
    QVERIFY(tracks.updateWaypointGroup("a.gpx", "Water", {{"category", "Springs"}}));
    QCOMPARE(tracks.overview(tracks.rowForFile("a.gpx")).value("waypoints").toList().first().toMap()
                 .value("address").toString(), QStringLiteral("Forest road"));
    QCOMPARE(tracks.renameTrack(tracks.rowForFile("a.gpx"), "moved"), QStringLiteral("moved"));
    QCOMPARE(profiles.savedQuickActionOptions("gpx.add").value("track").toString(), QStringLiteral("moved.gpx"));
    QVERIFY(profiles.mapQuickActionChoices("tracks.showhide").contains("moved.gpx"));
}

void MapViewTest::quickMapActions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("quick-map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    for (const auto &id : {QStringLiteral("zoomIn"), QStringLiteral("zoomOut"), QStringLiteral("myLocation")})
        QVERIFY(profiles.addQuickAction(id));

    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    map->forceActiveFocus();
    const auto originalCenter = map->center();
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(map->center().y() > originalCenter.y());
    const auto keyboardZoom = map->zoom();
    QTest::keyClick(window, Qt::Key_Equal);
    QTRY_VERIFY(map->zoom() > keyboardZoom);
    QVERIFY(profiles.setKeyboardAction(QStringLiteral("S"), QStringLiteral("zoomOut")));
    const auto remappedZoom = map->zoom();
    QTest::keyClick(window, Qt::Key_S);
    QTRY_VERIFY(map->zoom() < remappedZoom);
    QVERIFY(profiles.setKeyboardAction(QStringLiteral("S"), QStringLiteral("search")));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [window, touch](QQuickItem *target) {
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto zoom = map->zoom();
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-zoomIn") && item("quickActionRun-zoomIn")->isVisible());
    tap(item("quickActionRun-zoomIn"));
    QTRY_VERIFY(map->zoom() > zoom);
    const auto zoomedIn = map->zoom();
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-zoomOut") && item("quickActionRun-zoomOut")->isVisible());
    tap(item("quickActionRun-zoomOut"));
    QTRY_VERIFY(map->zoom() < zoomedIn);

    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-myLocation") && item("quickActionRun-myLocation")->isVisible());
    tap(item("quickActionRun-myLocation"));
    QTRY_VERIFY(location.following());
    QCOMPARE(source->starts, 1);
    const QPointF fix(24.159547, 56.92607);
    source->report(fix, 1);
    QTRY_VERIFY(QLineF(map->center(), fix).length() < 0.00001);
    map->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Right);
    QTRY_VERIFY(map->center().x() > fix.x());
    QTest::keyClick(window, Qt::Key_C);
    QTRY_VERIFY(QLineF(map->center(), fix).length() < 0.00001);
    QTest::keyClick(window, Qt::Key_N);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routePanel"))->isVisible());
    auto *planner = map->routePlanner();
    planner->clear();
    QVERIFY(profiles.addQuickAction(QStringLiteral("navigation.view.showhide")));
    const auto openNavigation = [&] {
        tap(item("quickActionsButton"));
        QTRY_VERIFY(item("quickActionRun-navigation.view.showhide")
                    && item("quickActionRun-navigation.view.showhide")->isVisible());
        tap(item("quickActionRun-navigation.view.showhide"));
    };
    openNavigation();
    QTRY_COMPARE(planner->state(), RoutePlanner::PickStart);
    planner->choosePoint(fix);
    QTRY_COMPARE(planner->state(), RoutePlanner::PickDestination);
    openNavigation();
    QCOMPARE(planner->state(), RoutePlanner::PickDestination);
    map->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_S);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    auto *query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    query->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_C);
    QTest::keyClick(window, Qt::Key_S);
    QTest::keyClick(window, Qt::Key_N);
    QCOMPARE(query->property("text").toString(), QStringLiteral("csn"));
}

void MapViewTest::persistsAccessibilitySpeechRate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("speech-rate.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.accessibilitySpeechRate(), 1.0);
    QVERIFY(!profiles.setAccessibilitySpeechRate(0.6));
    QVERIFY(!profiles.setAccessibilitySpeechRate(std::numeric_limits<double>::quiet_NaN()));
    QCOMPARE(profiles.accessibilitySpeechRate(), 1.0);
    QVERIFY(profiles.setAccessibilitySpeechRate(0.5));
    QCOMPARE(profiles.accessibilitySpeechRate(), 0.5);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.accessibilitySpeechRate(), 1.0);
    QVERIFY(profiles.setAccessibilitySpeechRate(2.0));
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(profiles.accessibilitySpeechRate(), 0.5);
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.accessibilitySpeechRate(), 0.5);
    reopened.setActive(QStringLiteral("car"));
    QCOMPARE(reopened.accessibilitySpeechRate(), 2.0);
    QCOMPARE(ApplicationProfiles::qtSpeechRate(0.5), -1.0);
    QCOMPARE(ApplicationProfiles::qtSpeechRate(0.75), std::log2(0.75));
    QCOMPARE(ApplicationProfiles::qtSpeechRate(1.0), 0.0);
    QCOMPARE(ApplicationProfiles::qtSpeechRate(1.25), std::log2(1.25));
    QCOMPARE(ApplicationProfiles::qtSpeechRate(1.5), std::log2(1.5));
    QCOMPARE(ApplicationProfiles::qtSpeechRate(2.0), 1.0);
    QCOMPARE(ApplicationProfiles::qtSpeechRate(9.0), 0.0);
    settings.setValue(QStringLiteral("profiles/car/accessibility/speechRate"), 9.0);
    QCOMPARE(reopened.accessibilitySpeechRate(), 1.0);
}

void MapViewTest::changesAccessibilitySpeechRateWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("speech-rate.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("profileAccessibilitySpeechRate")
                && item("profileAccessibilitySpeechRate")->isVisible());
    waitForLayers(window);
    revealControl(item("profileAccessibilitySpeechRate"));
    const auto point = sceneCenter(item("profileAccessibilitySpeechRate"));
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(item("profileAccessibilitySpeechRate")
                    ->property("popup").value<QObject *>()->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(profiles.accessibilitySpeechRate(), 2.0);
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.accessibilitySpeechRate(), 2.0);
}

void MapViewTest::quickActionsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("quick.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction(QStringLiteral("tilt")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("quickActionsButton") && item("quickActionsButton")->isVisible());
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *target) {
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-tilt") && item("quickActionRun-tilt")->isVisible());
    tap(item("quickActionRun-tilt"));
    QTRY_COMPARE(item("mapTilt")->property("text").toString(), QStringLiteral("2D"));
    QVERIFY(profiles.addQuickAction(QStringLiteral("search")));
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("profilesPage") && item("profilesPage")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "configureQuickActionsRequested"));
    QTRY_VERIFY(item("quickActionDrag-tilt") && item("quickActionDrag-tilt")->isVisible());
    waitForLayers(window);
    auto *first = item("quickActionDrag-tilt");
    auto *second = item("quickActionDrag-search");
    QVERIFY(first && second && second->isVisible());
    const QPoint start = sceneCenter(first);
    const QPoint end = sceneCenter(second);
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::touchEvent(window, touch).release(0, end, window);
    QTRY_COMPARE(profiles.quickActions(), (QStringList{QStringLiteral("search"), QStringLiteral("tilt")}));
    ApplicationProfiles reloaded(settings);
    QCOMPARE(reloaded.quickActions(), profiles.quickActions());
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.destination.replace")));
    auto *page = item("quickActionsPage");
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll && QMetaObject::invokeMethod(scroll, "cancelFlick"));
    auto *manual = item("quickActionManual-nav.destination.replace");
    QVERIFY(manual && manual->isVisible());
    const auto offset = scroll->property("contentY").toReal()
        + scroll->mapFromScene(sceneCenter(manual)).y() - scroll->height() / 2;
    const auto origin = scroll->property("originY").toReal();
    const auto overflow = qMax(0.0, scroll->property("contentHeight").toReal() - scroll->height());
    QVERIFY(scroll->setProperty("contentY", qBound(origin, offset, origin + overflow)));
    QSignalSpy frame(window, &QQuickWindow::frameSwapped);
    window->update();
    QTRY_VERIFY(!frame.isEmpty());
    QTRY_VERIFY(scroll->mapRectToScene(scroll->boundingRect()).contains(sceneCenter(manual)));
    QVERIFY(window->contentItem()->contains(sceneCenter(manual)));
    QVERIFY(manual->property("checked").toBool());
    tap(manual);
    QTRY_VERIFY(!profiles.navigationQuickActionManual(QStringLiteral("nav.destination.replace")));
    ApplicationProfiles optionsReloaded(settings);
    QVERIFY(!optionsReloaded.navigationQuickActionManual(QStringLiteral("nav.destination.replace")));
    saveScreenshot(window, QStringLiteral("phone-quick-actions.png"));
}

void MapViewTest::cyclesOrientationWithQuickAction()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("orientation-quick-action.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction(QStringLiteral("orientation")));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    session.restore();
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [touch](QQuickItem *target) {
        QVERIFY(target && target->window());
        auto *targetWindow = target->window();
        const auto point = sceneCenter(target);
        QTest::touchEvent(targetWindow, touch).press(0, point, targetWindow);
        QTest::touchEvent(targetWindow, touch).release(0, point, targetWindow);
    };

    QCOMPARE(map->orientation(), MapView::ManualRotation);
    const QList<MapView::Orientation> expected{
        MapView::MovementDirection, MapView::CompassDirection, MapView::NorthUp, MapView::ManualRotation
    };
    auto *menu = window->findChild<QObject *>(QStringLiteral("quickActionsMenu"));
    QVERIFY(menu);
    for (const auto orientation : expected) {
        tap(item("quickActionsButton"));
        QTRY_VERIFY(menu->property("opened").toBool());
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        auto *action = sceneItem(content, QStringLiteral("quickActionRun-orientation"));
        QTRY_VERIFY(action && action->isVisible());
        tap(action);
        QTRY_COMPARE(map->orientation(), orientation);
    }

    profiles.setMapQuickActionChoices(QStringLiteral("orientation"),
                                      {QString::number(MapView::NorthUp), QString::number(MapView::MovementDirection)});
    ApplicationProfiles optionsReloaded(settings);
    QCOMPARE(optionsReloaded.mapQuickActionChoices(QStringLiteral("orientation")),
             (QStringList{QString::number(MapView::NorthUp), QString::number(MapView::MovementDirection)}));
    tap(item("quickActionsButton"));
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *content = menu->property("contentItem").value<QQuickItem *>();
    auto *configuredAction = sceneItem(content, QStringLiteral("quickActionRun-orientation"));
    QVERIFY(configuredAction && configuredAction->isVisible());
    tap(configuredAction);
    QTRY_COMPARE(map->orientation(), MapView::NorthUp);

    QVERIFY(profiles.addQuickAction(QStringLiteral("mapstyle.change")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("mapsource.change")));
    profiles.setMapQuickActionChoices(QStringLiteral("mapstyle.change"), {QStringLiteral("missing-style")});
    ApplicationProfiles stylesReloaded(settings);
    QCOMPARE(stylesReloaded.mapQuickActionChoices(QStringLiteral("mapstyle.change")),
             (QStringList{QStringLiteral("missing-style")}));

    // The active profile's orientation is saved independently; bicycle defaults to bearing-up.
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_COMPARE(map->orientation(), MapView::MovementDirection);
    profiles.setActive(QStringLiteral("default"));
    QTRY_COMPARE(map->orientation(), MapView::NorthUp);
}

void MapViewTest::pausesAndResumesNavigationWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation-quick-actions.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("profiles/available"),
                      QStringList{RouteProvider::aircraftProfile, QStringLiteral("car")});
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.development"), true));
    profiles.setActive(RouteProvider::aircraftProfile);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction(QStringLiteral("location.simulation")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("navigationStartStop")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("navigationPauseResume")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.destination.replace")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.autozoom")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.intermediate.add")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.destination.remove")));
    profiles.setNavigationQuickActionManual(QStringLiteral("nav.destination.replace"), false);

    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TOUCH"))
        window->showFullScreen();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    if (qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TOUCH")) {
        QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
        QTRY_COMPARE(window->grabWindow().size(), QSize(720, 1280));
        QCOMPARE(window->devicePixelRatio(), 1.5);
    }
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);

    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    planner->beginTo({0.02, 0}, fix);
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [touch](QQuickItem *target) {
        QVERIFY(target && target->isVisible() && target->window());
        auto *targetWindow = target->window();
        const auto point = sceneCenter(target);
        QTest::touchEvent(targetWindow, touch).press(0, point, targetWindow);
        QTest::touchEvent(targetWindow, touch).release(0, point, targetWindow);
    };
    auto *menu = window->findChild<QObject *>(QStringLiteral("quickActionsMenu"));
    QVERIFY(menu);
    const auto runAction = [&](const QString &id) {
        QTRY_VERIFY(!menu->property("opened").toBool());
        // Guidance and profile changes can move the map controls during polish.
        QSignalSpy frame(window, &QQuickWindow::frameSwapped);
        window->update();
        QTRY_VERIFY(!frame.isEmpty());
        const auto button = [&] {
            return sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
        };
        QTRY_VERIFY(button() && button()->isVisible() && button()->isEnabled()
                    && window->contentItem()->contains(sceneCenter(button())));
        tap(button());
        QTRY_VERIFY(menu->property("opened").toBool());
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        const auto action = [&] { return sceneItem(content, QStringLiteral("quickActionRun-") + id); };
        QTRY_VERIFY(action() && action()->isVisible());
        auto *scrollView = sceneItem(window->contentItem(), QStringLiteral("quickActionsScroll"));
        QVERIFY(scrollView);
        auto *flickable = scrollView->property("contentItem").value<QQuickItem *>();
        QVERIFY(flickable);
        auto *scrollContent = flickable->property("contentItem").value<QQuickItem *>();
        QVERIFY(scrollContent);
        const auto origin = flickable->property("originY").toReal();
        const auto overflow = qMax(0.0, flickable->property("contentHeight").toReal() - flickable->height());
        const auto y = action()->mapToItem(scrollContent, QPointF(0, action()->height() / 2)).y();
        QVERIFY(flickable->setProperty("contentY", qBound(origin, y - flickable->height() / 2, origin + overflow)));
        QTRY_VERIFY(flickable->contains(flickable->mapFromScene(sceneCenter(action()))));
        QVERIFY(window->contentItem()->contains(sceneCenter(action())));
        tap(action());
    };
    const auto simulationPath = directory.filePath(QStringLiteral("quick-simulation.gpx"));
    QFile simulation(simulationPath);
    QVERIFY(simulation.open(QIODevice::WriteOnly));
    QVERIFY(simulation.write(R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"><time>2020-01-01T00:00:00Z</time></trkpt><trkpt lat="0.001" lon="0"><time>2020-01-01T00:01:00Z</time></trkpt></trkseg></trk></gpx>)") > 0);
    simulation.close();
    profiles.setGpxSimulationQuickAction({{QStringLiteral("selected"), true},
                                          {QStringLiteral("file"), simulationPath},
                                          {QStringLiteral("speedup"), 1.0},
                                          {QStringLiteral("cutoff"), 0}});
    runAction(QStringLiteral("location.simulation"));
    QTRY_VERIFY(map->gpxSimulationActive());
    saveScreenshot(window, QStringLiteral("phone-quick-gpx-simulation.png"));
    runAction(QStringLiteral("location.simulation"));
    QTRY_VERIFY(!map->gpxSimulationActive());
    QVERIFY(profiles.removeQuickAction(QStringLiteral("location.simulation")));

    // Selecting the map center immediately replaces the planned destination.
    map->showPlace({0.03, 0.01});
    QTRY_VERIFY(std::abs(map->center().x() - 0.03) < 0.001);
    const auto center = map->center();
    runAction(QStringLiteral("nav.destination.replace"));
    QTRY_COMPARE(planner->nextTarget(), QGeoCoordinate(center.y(), center.x()));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->beginTo({0.02, 0}, fix);
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);

    // A calculated route in planning mode can be started by Resume as on Android.
    runAction(QStringLiteral("navigationPauseResume"));
    QTRY_VERIFY(planner->guiding());
    planner->updatePosition(fix);
    planner->setAutoZoomScale(RoutePlanner::ZoomFarthest);
    runAction(QStringLiteral("nav.autozoom"));
    QCOMPARE(planner->autoZoomScale(), RoutePlanner::ZoomOff);
    runAction(QStringLiteral("nav.autozoom"));
    QCOMPARE(planner->autoZoomScale(), RoutePlanner::ZoomFarthest);
    map->showPlace({0.04, 0});
    QTRY_VERIFY(std::abs(map->center().x() - 0.04) < 0.001);
    const auto guidanceCenter = map->center();
    runAction(QStringLiteral("nav.destination.replace"));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->guiding());
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(guidanceCenter.y(), guidanceCenter.x()));
    map->showPlace({0.01, 0.01});
    QTRY_VERIFY(std::abs(map->center().x() - 0.01) < 0.001);
    const auto intermediate = map->center();
    runAction(QStringLiteral("nav.intermediate.add"));
    auto *confirmPoint = sceneItem(window->contentItem(), QStringLiteral("navigationPointConfirm"));
    QTRY_VERIFY(confirmPoint && confirmPoint->isVisible());
    tap(confirmPoint);
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->guiding());
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(intermediate.y(), intermediate.x()));
    runAction(QStringLiteral("nav.destination.remove"));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->guiding());
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(guidanceCenter.y(), guidanceCenter.x()));
    const auto points = planner->points();
    runAction(QStringLiteral("navigationPauseResume"));
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(!planner->guiding());
    QCOMPARE(planner->points(), points);
    const auto savedRoute = settings.value(QStringLiteral("navigation/activeRoute")).toMap();
    QVERIFY(savedRoute.value(QStringLiteral("paused")).toBool());
    QCOMPARE(savedRoute.value(QStringLiteral("profile")).toString(), RouteProvider::aircraftProfile);
    saveScreenshot(window, QStringLiteral("phone-navigation-paused.png"));

    profiles.setActive(QStringLiteral("car"));
    QVERIFY(planner->guidancePaused());
    QCOMPARE(planner->profile(), RouteProvider::aircraftProfile);

    RoutePlanner restored;
    restored.setSettings(settings);
    restored.restoreNavigation(nullptr, fix);
    QTRY_VERIFY(restored.guidancePaused());
    QVERIFY(!restored.guiding());
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(guidanceCenter.y(), guidanceCenter.x()));

    profiles.setActive(RouteProvider::aircraftProfile);
    QTRY_VERIFY(profiles.quickActionsEnabled());
    QTRY_VERIFY(profiles.quickActions().contains(QStringLiteral("navigationPauseResume")));
    runAction(QStringLiteral("navigationPauseResume"));
    QTRY_VERIFY(planner->guiding());
    QVERIFY(!planner->guidancePaused());
    QCOMPARE(planner->points(), points);
    profiles.setNavigationQuickActionConfirmStop(true);
    runAction(QStringLiteral("navigationStartStop"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("stopNavigationQuickAction"));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
    QVERIFY(planner->guiding());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QVERIFY(planner->guiding());
    profiles.setNavigationQuickActionConfirmStop(false);
    runAction(QStringLiteral("navigationStartStop"));
    QTRY_COMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));

    auto document = std::make_shared<OsmAnd::GpxDocument>();
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const QPointF point : {QPointF(0, 0), QPointF(0.01, 0), QPointF(0.02, 0)}) {
        auto entry = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        entry->position = {point.y(), point.x()};
        segment->points.append(entry);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    QVERIFY(planner->followTrack({document}, fix));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->quickActionPoint({0.01, 0}, 3));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->stops().size(), 1);
    runAction(QStringLiteral("nav.destination.remove"));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->stops().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-follow-track-remove-next.png"));
}

void MapViewTest::persistsApplicationProfiles()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        ApplicationProfiles profiles(settings);
        QCOMPARE(profiles.active(), QStringLiteral("default"));
        profiles.setActive(QStringLiteral("truck"));
        QCOMPARE(profiles.active(), QStringLiteral("default"));
        QVERIFY(!profiles.setAvailable(QStringLiteral("missing"), true));
        QVERIFY(!profiles.setAvailable(QStringLiteral("default"), false));
        QVERIFY(profiles.setAvailable(QStringLiteral("truck"), true));
        profiles.setStartup(QStringLiteral("bicycle"));
        profiles.setActive(QStringLiteral("truck"));
    }
    {
        ApplicationProfiles profiles(settings);
        QCOMPARE(profiles.active(), QStringLiteral("bicycle"));
        profiles.setActive(QStringLiteral("truck"));
        profiles.setRememberLast(true);
    }
    {
        ApplicationProfiles profiles(settings);
        QCOMPARE(profiles.active(), QStringLiteral("truck"));
        QVERIFY(profiles.setAvailable(QStringLiteral("truck"), false));
        QCOMPARE(profiles.active(), QStringLiteral("default"));
        profiles.setActive(QStringLiteral("bicycle"));
        QVERIFY(profiles.setAvailable(QStringLiteral("bicycle"), false));
        QCOMPARE(profiles.startup(), QStringLiteral("default"));
    }
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(profiles.startup(), QStringLiteral("default"));
}

void MapViewTest::formatsProfileUnits()
{
    const QLocale previous;
    struct RestoreLocale {
        QLocale locale;
        ~RestoreLocale() { QLocale::setDefault(locale); }
    } restore{previous};
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesMeters);
    QCOMPARE(profiles.speedUnit(), UnitFormatter::MilesPerHour);
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Meters);
    profiles.setActive(QStringLiteral("pedestrian"));
    for (const auto &[distance, altitude] : {
             std::pair{UnitFormatter::KilometersMeters, UnitFormatter::Meters},
             std::pair{UnitFormatter::MilesMeters, UnitFormatter::Meters},
             std::pair{UnitFormatter::NauticalMeters, UnitFormatter::Meters},
             std::pair{UnitFormatter::MilesFeet, UnitFormatter::Feet},
             std::pair{UnitFormatter::MilesYards, UnitFormatter::Feet},
             std::pair{UnitFormatter::NauticalFeet, UnitFormatter::Feet}}) {
        profiles.setDistanceUnit(distance);
        QCOMPARE(profiles.distanceUnit(), distance);
        QCOMPARE(profiles.altitudeUnit(), altitude);
    }
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    QCOMPARE(profiles.speedUnit(), UnitFormatter::MinutesPerKilometer);
    profiles.setDistanceUnit(UnitFormatter::MilesFeet);
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    profiles.setAltitudeUnit(UnitFormatter::Meters);
    profiles.setDistanceUnit(UnitFormatter::NauticalFeet);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::NauticalFeet);
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Meters);
    profiles.setDistanceUnit(UnitFormatter::MilesFeet);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesFeet);
    profiles.setSpeedUnit(UnitFormatter::MetersPerSecond);
    profiles.setRememberLast(true);
    settings.setValue(QStringLiteral("units/car/speed"), QStringLiteral("invalid"));
    ApplicationProfiles reloaded(settings);
    QCOMPARE(reloaded.distanceUnit(), UnitFormatter::MilesFeet);
    QCOMPARE(reloaded.altitudeUnit(), UnitFormatter::Meters);
    QCOMPARE(reloaded.speedUnit(), UnitFormatter::MetersPerSecond);
    reloaded.setActive(QStringLiteral("car"));
    QCOMPARE(reloaded.distanceUnit(), UnitFormatter::MilesMeters);
    QCOMPARE(reloaded.speedUnit(), UnitFormatter::MilesPerHour);

    QCOMPARE(UnitFormatter::distance(999, UnitFormatter::KilometersMeters), QStringLiteral("999 m"));
    QCOMPARE(UnitFormatter::distance(1250, UnitFormatter::KilometersMeters), QStringLiteral("1.25 km"));
    QCOMPARE(UnitFormatter::distance(10'240, UnitFormatter::KilometersMeters), QStringLiteral("10.2 km"));
    QCOMPARE(UnitFormatter::distance(100, UnitFormatter::MilesFeet), QStringLiteral("328 ft"));
    QCOMPARE(UnitFormatter::distance(100, UnitFormatter::MilesYards), QStringLiteral("109 yd"));
    QCOMPARE(UnitFormatter::distance(410, UnitFormatter::MilesFeet), QStringLiteral("0.25 mi"));
    QCOMPARE(UnitFormatter::distance(1852, UnitFormatter::NauticalFeet), QStringLiteral("1.00 nm"));
    QCOMPARE(UnitFormatter::altitudeRange(-100, 100, UnitFormatter::Feet), QStringLiteral("-328–328 ft"));
    QCOMPARE(UnitFormatter::speed(2.5, UnitFormatter::KilometersPerHour, false), QStringLiteral("9.0 km/h"));
    QCOMPARE(UnitFormatter::speed(2.5, UnitFormatter::MinutesPerKilometer, false), QStringLiteral("6:40 min/km"));
    QCOMPARE(UnitFormatter::speed(0, UnitFormatter::MinutesPerMile, false), QStringLiteral("– min/mi"));
    QCOMPARE(UnitFormatter::speedLimit(10, UnitFormatter::MinutesPerMile, true), QStringLiteral("22 mph"));
    QCOMPARE(UnitFormatter::altitude(-35, UnitFormatter::Feet), QStringLiteral("-115 ft"));
    QCOMPARE(UnitFormatter::azimuth(-90, UnitFormatter::SignedDegrees), QStringLiteral("-90°"));
    QCOMPARE(UnitFormatter::azimuth(-90, UnitFormatter::CompassDegrees), QStringLiteral("270°"));
    QCOMPARE(UnitFormatter::azimuth(359.6, UnitFormatter::CompassDegrees), QStringLiteral("0°"));
    QCOMPARE(UnitFormatter::azimuth(180, UnitFormatter::Mils), QStringLiteral("3200 mil"));
    QVERIFY(UnitFormatter::distance(-1, UnitFormatter::MilesFeet).isEmpty());
    QVERIFY(UnitFormatter::speed(-1, UnitFormatter::KilometersPerHour, false).isEmpty());
    QVERIFY(UnitFormatter::altitudeRange(100, -100, UnitFormatter::Feet).isEmpty());
}

void MapViewTest::opensSettingsLanding_data()
{
    QTest::addColumn<bool>("compact");
    QTest::newRow("phone") << true;
    QTest::newRow("desktop") << false;
}

void MapViewTest::opensSettingsLanding()
{
    QFETCH(bool, compact);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setActive(QStringLiteral("bicycle"));
    StorageLocation storage(settings, directory.filePath("data"));
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup localBackup(favorites, tracks);
    CloudBackup cloud(settings, QUrl(QStringLiteral("http://127.0.0.1:1/")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), compact ? 390 : 1280},
                                 {QStringLiteral("height"), compact ? 720 : 800},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                                 {QStringLiteral("placeBackup"), QVariant::fromValue(&localBackup)},
                                 {QStringLiteral("cloudBackup"), QVariant::fromValue(&cloud)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QCOMPARE(drawer->property("isMenu").toBool(), !compact);
    auto *touch = QTest::createTouchDevice();
    const auto activate = [&](const QQuickItem *control) {
        const auto point = sceneCenter(control);
        if (compact) {
            QTest::touchEvent(window, touch).press(0, point, window);
            QTest::touchEvent(window, touch).release(0, point, window);
        } else {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
        }
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("settingsAction"));
    QVERIFY(action);
    if (compact) {
        auto *menu = item("compactMapMenu");
        QVERIFY(menu && menu->isVisible());
        activate(menu);
        QTRY_VERIFY(drawer->property("opened").toBool());
        auto *row = item("compactDrawerAction-settingsAction");
        auto *lastRow = item("compactDrawerAction-helpAction");
        QVERIFY(row);
        QVERIFY(lastRow);
        auto *settingsIcon = item("compactDrawerAction-settingsAction-icon");
        QVERIFY(settingsIcon);
        QTRY_VERIFY(settingsIcon->property("valid").toBool());
        auto *scroll = row->parentItem();
        while (scroll && !scroll->property("contentY").isValid())
            scroll = scroll->parentItem();
        QVERIFY(scroll);
        const auto initialY = scroll->property("contentY").toReal();
        const QPoint start(115, window->height() - 112);
        const QPoint end(115, 145);
        saveScreenshot(window, QStringLiteral("settings-drawer-initial.png"));
        for (int i = 0; i < 5 && !scroll->property("atYEnd").toBool(); ++i) {
            QTest::touchEvent(window, touch).press(0, start, window);
            QTest::qWait(35);
            QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
            QTest::qWait(35);
            QTest::touchEvent(window, touch).move(0, end, window);
            QTest::touchEvent(window, touch).release(0, end, window);
            QTRY_VERIFY(!scroll->property("moving").toBool());
        }
        QVERIFY(scroll->property("atYEnd").toBool());
        QVERIFY(scroll->property("contentY").toReal() > initialY);
        QVERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(row))));
        QVERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(lastRow))));
        saveScreenshot(window, QStringLiteral("settings-drawer-scrolled.png"));
        activate(row);
    } else {
        QQuickItem *menuHandle = nullptr;
        QTRY_VERIFY((menuHandle = desktopDrawerHandle(window, drawer)));
        activate(menuHandle);
        auto *toolbarMenu = menuHandle->property("menu").value<QObject *>();
        QVERIFY(toolbarMenu);
        QTRY_VERIFY(toolbarMenu->property("opened").toBool());
        QQuickItem *settingsItem = nullptr;
        QTRY_VERIFY((settingsItem = desktopDrawerAction(window, action)));
        saveScreenshot(window, QStringLiteral("settings-desktop-menu.png"));
        activate(settingsItem);
    }

    QTRY_VERIFY(item("settingsLandingPage") && item("settingsLandingPage")->isVisible());
    waitForLayers(window);
    saveScreenshot(window, compact ? QStringLiteral("settings-landing-phone.png")
                                   : QStringLiteral("settings-landing-desktop.png"));
    auto *selectedProfile = item("settingsSelectedProfile");
    QVERIFY(selectedProfile && item("settingsManageProfiles") && item("settingsGlobal")
            && item("settingsLocalBackup") && item("settingsCloud"));
    QCOMPARE(selectedProfile->property("text").toString(), QStringLiteral("Cycling"));
    activate(selectedProfile);
    QTRY_VERIFY(item("profilesPage") && item("profilesPage")->isVisible());
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    waitForLayers(window);
    activate(item("settingsManageProfiles"));
    QTRY_VERIFY(item("profilesPage") && item("profilesPage")->isVisible());
    waitForLayers(window);
    auto *profile = item("enableProfile-car");
    QVERIFY(profile);
    QTRY_VERIFY(sceneCenter(profile).y() > 0 && sceneCenter(profile).y() < window->height());
    QCOMPARE(profiles.active(), QStringLiteral("bicycle"));
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    waitForLayers(window);

    activate(item("settingsCloud"));
    QTRY_VERIFY(item("cloudBackupPage") && item("cloudBackupPage")->isVisible());
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(item("cloudBackupPage"), "closeRequested"));
    waitForLayers(window);

    activate(item("settingsGlobal"));
    QTRY_VERIFY(item("globalPreferencesPage") && item("globalPreferencesPage")->isVisible());
    waitForLayers(window);
    saveScreenshot(window, compact ? QStringLiteral("settings-global-phone.png")
                                   : QStringLiteral("settings-global-desktop.png"));
    auto *remember = item("globalSettingsRememberProfile");
    auto *startup = item("globalSettingsStartupProfile");
    QVERIFY(remember && startup && item("globalSettingsStorage")
            && item("globalSettingsLanguage"));
    profiles.setStartup(QStringLiteral("bicycle"));
    QTRY_COMPARE(startup->property("currentValue").toString(), QStringLiteral("bicycle"));
    const bool remembered = profiles.rememberLast();
    QTRY_COMPARE(startup->isEnabled(), !remembered);
    activate(remember);
    QTRY_COMPARE(profiles.rememberLast(), !remembered);
    QTRY_COMPARE(startup->isEnabled(), remembered);
    activate(remember);
    QTRY_COMPARE(profiles.rememberLast(), remembered);
    QTRY_COMPARE(startup->isEnabled(), !remembered);
    activate(item("globalSettingsLanguage"));
    auto *language = window->findChild<QObject *>(QStringLiteral("displayLanguageDialog"));
    QVERIFY(language);
    QTRY_VERIFY(language->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(language, "close"));
    QTRY_VERIFY(!language->property("visible").toBool());
    activate(item("globalSettingsStorage"));
    QTRY_VERIFY(item("storageLocationPage") && item("storageLocationPage")->isVisible());
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(item("storageLocationPage"), "closeRequested"));
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(item("globalPreferencesPage"), "closeRequested"));
    waitForLayers(window);

    activate(item("settingsLocalBackup"));
    auto *backup = window->findChild<QObject *>(QStringLiteral("placeBackupDialog"));
    QVERIFY(backup);
    QTRY_VERIFY(backup->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(backup, "close"));
    QTRY_VERIFY(!backup->property("visible").toBool());
}

void MapViewTest::changesUnitsOnDesktop()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("desktop-units.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 1280}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("profileDistanceUnit") && item("profileDistanceUnit")->isVisible());
    QVERIFY(!item("profileDistanceUnitMobile")->isVisible());
    waitForLayers(window);
    auto *scroll = qobject_cast<QQuickItem *>(item("profilesPage")->property("flickable").value<QObject *>());
    QVERIFY(scroll);
    auto *remember = item("rememberApplicationProfile");
    auto *startup = item("startupApplicationProfile");
    QVERIFY(remember && startup);
    QVERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(remember))));
    QCOMPARE(startup->isEnabled(), !profiles.rememberLast());
    saveScreenshot(window, QStringLiteral("desktop-profile-settings-initial.png"));
    auto *combo = item("profileDistanceUnit");
    QCOMPARE(combo->property("currentText").toString(), QStringLiteral("Kilometers and meters"));
    revealControl(combo);
    saveScreenshot(window, QStringLiteral("desktop-profile-settings-scrolled.png"));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(combo));
    QTRY_VERIFY(combo->property("popup").value<QObject *>()->property("visible").toBool());
    saveScreenshot(window, QStringLiteral("desktop-profile-units-popup.png"));
    QTRY_VERIFY(window->activeFocusItem() == combo);
    for (int i = 0; i < 5; ++i)
        QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(combo->property("highlightedIndex").toInt(), 5);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(profiles.distanceUnit(), UnitFormatter::NauticalFeet);
    QTRY_COMPARE(combo->property("currentText").toString(), QStringLiteral("Nautical miles and feet"));
    auto *popup = combo->property("popup").value<QObject *>();
    QTRY_VERIFY(!popup->property("visible").toBool());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(combo));
    QTRY_VERIFY(popup->property("visible").toBool());
    QTRY_VERIFY(window->activeFocusItem() == combo);
    QTest::mouseMove(window, QPoint(window->width() - 10, window->height() - 10));
    QTRY_COMPARE(combo->property("highlightedIndex").toInt(), 5);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_COMPARE(combo->property("highlightedIndex").toInt(), 4);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!popup->property("visible").toBool());
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::NauticalFeet);
    QCOMPARE(combo->property("currentText").toString(), QStringLiteral("Nautical miles and feet"));

    QTest::keyClick(window, Qt::Key_Tab);
    QTRY_VERIFY(window->activeFocusItem() && window->activeFocusItem() != combo);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::NauticalFeet);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(combo));
    QTRY_VERIFY(popup->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Tab);
    QTRY_VERIFY(window->activeFocusItem() && window->activeFocusItem() != combo);
    QTRY_VERIFY(!popup->property("visible").toBool());
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::NauticalFeet);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(combo));
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *content = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    QQuickItem *choice = nullptr;
    const auto findChoice = [&](auto &&self, QQuickItem *parent) -> void {
        if (parent->property("index").isValid() && parent->property("index").toInt() == 0
            && parent->isVisible() && parent->width() > 0 && parent->height() > 0)
            choice = parent;
        for (auto *child : parent->childItems())
            self(self, child);
    };
    QTRY_VERIFY(([&] { findChoice(findChoice, content); return choice != nullptr; })());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(choice));
    QTRY_COMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    QTRY_COMPARE(combo->property("currentText").toString(), QStringLiteral("Kilometers and meters"));
    QTRY_VERIFY(!popup->property("visible").toBool());

    auto *angle = item("profileAngleUnit");
    QTRY_VERIFY(angle && angle->isVisible());
    QVERIFY(item("profileAngleUnitMobile") && !item("profileAngleUnitMobile")->isVisible());
    profiles.setAngleUnit(UnitFormatter::SignedDegrees);
    revealControl(angle);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(angle));
    auto *anglePopup = angle->property("popup").value<QObject *>();
    QVERIFY(anglePopup);
    QTRY_VERIFY(anglePopup->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(profiles.angleUnit(), UnitFormatter::Mils);
    QTRY_VERIFY(!anglePopup->property("visible").toBool());

    const QPointF wheelPos = scroll->mapToScene(QPointF(scroll->width() * 0.7, scroll->height() * 0.7));
    for (int step = 0; step < 30 && !scroll->property("atYEnd").toBool(); ++step) {
        QWheelEvent wheel(wheelPos, window->mapToGlobal(wheelPos.toPoint()), QPoint(), QPoint(0, -120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QTest::qWait(100);
        saveScreenshot(window, QStringLiteral("desktop-profile-scroll-%1.png").arg(step, 2, 10, QLatin1Char('0')));
    }
    QTRY_VERIFY(scroll->property("atYEnd").toBool());
    auto *horse = item("enableProfile-horse");
    QVERIFY(horse && horse->isVisible());
    QVERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(horse))));
    saveScreenshot(window, QStringLiteral("desktop-profile-settings-bottom.png"));
}

void MapViewTest::adjustsScreenControlWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("screen-control.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setSystemScreenTimeout(true);
    profiles.setScreenWakeSeconds(0);
    profiles.setScreenWakeInstructions(false);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 640},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("openScreenControl") && item("openScreenControl")->isVisible());
    waitForLayers(window);
    revealControl(item("openScreenControl"));
    tap(item("openScreenControl"));
    QTRY_VERIFY(item("screenControlPage") && item("screenControlPage")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());

    auto *wakeTime = item("screenControlWakeTime");
    QVERIFY(wakeTime && !wakeTime->isEnabled());
    tap(item("screenControlSystemTimeout"));
    QTRY_VERIFY(wakeTime->isEnabled());
    QVERIFY(!profiles.systemScreenTimeout());
    auto *sheet = window->findChild<QObject *>(QStringLiteral("screenControlWakeTimeSheet"));
    QVERIFY(sheet);
    tap(wakeTime);
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(!window->grabWindow().isNull());
    tap(item("screenControlKeepOn"));
    QTRY_VERIFY(item("screenControlDurationSlider")->isVisible());
    tap(item("cancelScreenControlWakeTime"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.screenWakeSeconds(), 0);

    tap(wakeTime);
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(!window->grabWindow().isNull());
    auto *keepOn = item("screenControlKeepOn");
    QVERIFY(keepOn->property("checked").toBool());
    tap(keepOn);
    auto *slider = item("screenControlDurationSlider");
    QTRY_VERIFY(slider->isVisible());
    const QPoint lastStep = slider->mapToScene(QPointF(slider->width() - 3, slider->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, lastStep, window);
    QTest::touchEvent(window, touch).release(0, lastStep, window);
    QTRY_COMPARE(slider->property("value").toInt(), 7);
    saveScreenshot(window, QStringLiteral("phone-screen-control-wake-time.png"));
    tap(item("applyScreenControlWakeTime"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_COMPARE(profiles.screenWakeSeconds(), 60);
    auto *instructions = item("screenControlNavigationInstructions");
    QVERIFY(instructions);
    revealControl(instructions);
    tap(instructions);
    QTRY_VERIFY(profiles.screenWakeInstructions());
    saveScreenshot(window, QStringLiteral("phone-screen-control-settings.png"));
}

void MapViewTest::changesCompactUnitsWithKeyboard_data()
{
    QTest::addColumn<bool>("rtl");
    QTest::addColumn<bool>("angle");
    QTest::addColumn<bool>("speed");
    QTest::addColumn<bool>("altitude");
    QTest::newRow("angle-ltr") << false << true << false << false;
    QTest::newRow("angle-rtl") << true << true << false << false;
    QTest::newRow("distance-ltr") << false << false << false << false;
    QTest::newRow("distance-rtl") << true << false << false << false;
    QTest::newRow("speed-rtl") << true << false << true << false;
    QTest::newRow("altitude-rtl") << true << false << false << true;
}

void MapViewTest::changesCompactUnitsWithKeyboard()
{
    QFETCH(bool, rtl);
    QFETCH(bool, angle);
    QFETCH(bool, speed);
    QFETCH(bool, altitude);
    const auto originalDirection = QGuiApplication::layoutDirection();
    struct RestoreDirection {
        Qt::LayoutDirection direction;
        ~RestoreDirection() { QGuiApplication::setLayoutDirection(direction); }
    } restore{originalDirection};
    QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("rtl-angle.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setAngleUnit(UnitFormatter::SignedDegrees);
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    profiles.setSpeedUnit(UnitFormatter::KilometersPerHour);
    profiles.setAltitudeUnit(altitude ? UnitFormatter::Meters : UnitFormatter::Feet);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("profileAngleUnitMobile") && item("profileAngleUnitMobile")->isVisible());
    waitForLayers(window);
    auto *button = item(altitude ? "profileAltitudeUnitMobile"
                             : speed ? "profileSpeedUnitMobile"
                             : angle ? "profileAngleUnitMobile" : "profileDistanceUnitMobile");
    QVERIFY(button && button->isVisible());
    revealControl(button);
    if (!speed && !angle && !altitude) {
        auto *accessible = QAccessible::queryAccessibleInterface(button);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("Length: Kilometers and meters"));
    }
    if (angle) {
        auto *accessible = QAccessible::queryAccessibleInterface(button);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("Angular unit: Degrees"));
    }
    button->forceActiveFocus();
    QVERIFY(button->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    auto *sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
    QVERIFY(sheet);
    QTRY_VERIFY(sheet->property("visible").toBool());
    auto *description = item("profileUnitDescription");
    QVERIFY(description);
    QCOMPARE(description->isVisible(), altitude || speed);
    if (altitude || speed) {
        QCOMPARE(description->property("text").toString(),
                 altitude ? QStringLiteral("Sets the display unit for altitude in widgets and statistics.")
                          : QStringLiteral("Define unit of speed."));
        QVERIFY(description->height() > 0);
        QVERIFY(!description->property("truncated").toBool());
    }
    const auto choiceName = altitude
        ? QStringLiteral("profileAltitudeChoice-%1").arg(int(UnitFormatter::Feet))
        : speed
        ? QStringLiteral("profileSpeedChoice-%1").arg(int(UnitFormatter::Knots))
        : angle
        ? QStringLiteral("profileAngleChoice-%1").arg(int(UnitFormatter::CompassDegrees))
        : QStringLiteral("profileDistanceChoice-%1").arg(int(UnitFormatter::MilesFeet));
    const auto value = [&] { return altitude ? int(profiles.altitudeUnit())
                                         : speed ? int(profiles.speedUnit())
                                         : angle ? int(profiles.angleUnit()) : int(profiles.distanceUnit()); };
    const int original = value();
    const int selected = altitude ? int(UnitFormatter::Feet) : speed ? int(UnitFormatter::Knots)
                               : angle ? int(UnitFormatter::CompassDegrees) : int(UnitFormatter::MilesFeet);
    auto *choice = item(qPrintable(choiceName));
    QTRY_VERIFY(choice && choice->isVisible());
    QCOMPARE(choice->property("mirrored").toBool(), rtl);
    auto *indicator = choice->property("indicator").value<QQuickItem *>();
    QVERIFY(indicator);
    if (rtl)
        QVERIFY(indicator->x() >= choice->width() / 2);
    else
        QVERIFY(indicator->x() + indicator->width() <= choice->width() / 2);
    if (angle) {
        auto *accessibleChoice = QAccessible::queryAccessibleInterface(choice);
        QVERIFY(accessibleChoice);
        QCOMPARE(accessibleChoice->role(), QAccessible::RadioButton);
        QCOMPARE(accessibleChoice->text(QAccessible::Name), QStringLiteral("Degrees (0–360°)"));
    }
    const auto navigateTo = [window](QQuickItem *target, Qt::Key key) {
        for (int i = 0; i < 20 && !target->hasActiveFocus(); ++i)
            QTest::keyClick(window, key);
        return target->hasActiveFocus();
    };
    QVERIFY2(navigateTo(choice, Qt::Key_Tab), "Tab did not reach the unit choice");
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(choice->property("checked").toBool());
    QCOMPARE(value(), original);
    auto *cancel = item("cancelProfileDistance");
    QVERIFY(cancel);
    QVERIFY2(navigateTo(cancel, Qt::Key_Tab), "Tab did not reach Cancel");
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(value(), original);

    button->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(sheet->property("visible").toBool());
    choice = item(qPrintable(choiceName));
    QTRY_VERIFY(choice && choice->isVisible());
    QVERIFY(!choice->property("checked").toBool());
    QVERIFY2(navigateTo(choice, Qt::Key_Backtab), "Backtab did not reach the unit choice");
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(choice->property("checked").toBool());
    QCOMPARE(value(), original);
    auto *apply = item("applyProfileDistance");
    QVERIFY(apply);
    QVERIFY2(navigateTo(apply, Qt::Key_Tab), "Tab did not reach Apply");
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_COMPARE(value(), selected);
    if (!speed && !angle && !altitude) {
        auto *accessible = QAccessible::queryAccessibleInterface(button);
        QVERIFY(accessible);
        QTRY_COMPARE(accessible->text(QAccessible::Name), QStringLiteral("Length: Miles and feet"));
    }
    if (speed) {
        auto *accessible = QAccessible::queryAccessibleInterface(button);
        QVERIFY(accessible);
        QTRY_COMPARE(accessible->text(QAccessible::Name), QStringLiteral("Speed: Knots"));
    }
    if (angle) {
        auto *accessible = QAccessible::queryAccessibleInterface(button);
        QVERIFY(accessible);
        QTRY_COMPARE(accessible->text(QAccessible::Name), QStringLiteral("Angular unit: Degrees (0–360°)"));
    }
    QTRY_VERIFY(button->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(sheet->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(value(), selected);
    QTRY_VERIFY(button->hasActiveFocus());
    if (altitude) {
        QCOMPARE(profiles.active(), QStringLiteral("default"));
        profiles.setActive(QStringLiteral("car"));
        profiles.setDistanceUnit(UnitFormatter::MilesFeet);
        profiles.setAltitudeUnit(UnitFormatter::Meters);
        QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesFeet);
        QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Meters);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
        QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
        QSettings reopened(settings.fileName(), QSettings::IniFormat);
        ApplicationProfiles restored(reopened);
        QCOMPARE(restored.distanceUnit(), UnitFormatter::KilometersMeters);
        QCOMPARE(restored.altitudeUnit(), UnitFormatter::Feet);
        restored.setActive(QStringLiteral("car"));
        QCOMPARE(restored.distanceUnit(), UnitFormatter::MilesFeet);
        QCOMPARE(restored.altitudeUnit(), UnitFormatter::Meters);
    }
    if (speed) {
        QCOMPARE(profiles.active(), QStringLiteral("default"));
        profiles.setActive(QStringLiteral("car"));
        profiles.setSpeedUnit(UnitFormatter::MilesPerHour);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(profiles.speedUnit(), UnitFormatter::Knots);
        settings.sync();
        ApplicationProfiles restored(settings);
        QCOMPARE(restored.speedUnit(), UnitFormatter::Knots);
        restored.setActive(QStringLiteral("car"));
        QCOMPARE(restored.speedUnit(), UnitFormatter::MilesPerHour);
    }
    if (angle) {
        QCOMPARE(profiles.active(), QStringLiteral("default"));
        profiles.setActive(QStringLiteral("car"));
        profiles.setAngleUnit(UnitFormatter::Mils);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(profiles.angleUnit(), UnitFormatter::CompassDegrees);
        settings.sync();
        ApplicationProfiles restored(settings);
        QCOMPARE(restored.angleUnit(), UnitFormatter::CompassDegrees);
        restored.setActive(QStringLiteral("car"));
        QCOMPARE(restored.angleUnit(), UnitFormatter::Mils);
    }
}

void MapViewTest::scrollsProfileWithPhasedWheel_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("angle");
    QTest::newRow("desktop") << 1100 << 12;
    QTest::newRow("mobile") << 390 << 12;
    QTest::newRow("mobile-pixel") << 390 << 0;
}

void MapViewTest::scrollsProfileWithPhasedWheel()
{
    QFETCH(int, width);
    QFETCH(int, angle);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QPointingDevice touchpad(QStringLiteral("test touchpad"), 123, QInputDevice::DeviceType::TouchPad,
                             QPointingDevice::PointerType::Finger,
                             QInputDevice::Capability::Position | QInputDevice::Capability::Scroll, 2, 0);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), width}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto row = [window, width] {
        return sceneItem(window->contentItem(), width == 390 ? QStringLiteral("profileDistanceUnitMobile") : QStringLiteral("profileDistanceUnit"));
    };
    QTRY_VERIFY(row() && row()->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    const QPoint pos(window->width() / 2, window->height() * 3 / 4);
    ulong timestamp = 1000;
    const auto wheel = [&](Qt::ScrollPhase phase, int pixels) {
        QWheelEvent event(pos, window->mapToGlobal(pos), QPoint(0, pixels), QPoint(0, pixels * angle),
                          Qt::NoButton, Qt::NoModifier, phase, false,
                          Qt::MouseEventSynthesizedBySystem, &touchpad);
        event.setTimestamp(timestamp += 16);
        QCoreApplication::sendEvent(window, &event);
    };
    QPointer<QQuickItem> scroll = row()->parentItem();
    while (scroll && !scroll->property("contentY").isValid())
        scroll = scroll->parentItem();
    QVERIFY(scroll);
    const auto before = scroll->property("contentY").toReal();
    QTest::qWait(80);
    QVERIFY(scroll);
    QCOMPARE(scroll->property("contentY").toReal(), before);
    wheel(Qt::ScrollBegin, 0);
    for (int step = 0; step < 5; ++step) {
        wheel(Qt::ScrollUpdate, -15);
        QTest::qWait(16);
        if (width == 390)
            QCOMPARE(scroll->property("contentY").toReal(), before + 15 * (step + 1));
    }
    QTRY_VERIFY(scroll && scroll->property("contentY").toReal() >= before + 10);
    wheel(Qt::ScrollEnd, 0);
    if (width == 390) {
        QTest::qWait(80);
        QCOMPARE(scroll->property("contentY").toReal(), before + 75);
        wheel(Qt::ScrollBegin, 0);
        wheel(Qt::ScrollUpdate, 15);
        QCOMPARE(scroll->property("contentY").toReal(), before + 60);
        wheel(Qt::ScrollEnd, 0);

        auto *helper = window->findChild<TouchpadScroll *>();
        QVERIFY(helper && helper->isEnabled());
        QCOMPARE(helper->view(), scroll.data());
        auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
        QVERIFY(drawer && QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        QVERIFY(!helper->isEnabled());
        wheel(Qt::ScrollBegin, 0);
        wheel(Qt::ScrollUpdate, -15);
        wheel(Qt::ScrollEnd, 0);
        QTest::qWait(80);
        QCOMPARE(scroll->property("contentY").toReal(), before + 60);
        QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
        if (drawer->property("visible").toBool())
            QVERIFY(!helper->isEnabled());
        QTRY_VERIFY(!drawer->property("visible").toBool());
        QTRY_VERIFY(helper->isEnabled());
        wheel(Qt::ScrollBegin, 0);
        wheel(Qt::ScrollUpdate, -15);
        wheel(Qt::ScrollMomentum, -5);
        wheel(Qt::ScrollEnd, 0);
        QTRY_COMPARE(scroll->property("contentY").toReal(), before + 80);

        auto *sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
        QVERIFY(sheet && QMetaObject::invokeMethod(sheet, "open"));
        QTRY_VERIFY(sheet->property("opened").toBool());
        const auto behind = scroll->property("contentY").toReal();
        wheel(Qt::ScrollBegin, 0);
        wheel(Qt::ScrollUpdate, -15);
        wheel(Qt::ScrollEnd, 0);
        QTest::qWait(80);
        QCOMPARE(scroll->property("contentY").toReal(), behind);
    }
}

void MapViewTest::changesUnitsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    profiles.setAngleUnit(UnitFormatter::SignedDegrees);
    QQmlApplicationEngine engine;
    const bool portrait = qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TOUCH");
    engine.setInitialProperties({{QStringLiteral("width"), portrait ? 480 : 390}, {QStringLiteral("height"), portrait ? 853 : 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    if (portrait) {
        window->showFullScreen();
        QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
        QTRY_COMPARE(window->grabWindow().size(), QSize(720, 1280));
        QCOMPARE(window->devicePixelRatio(), 1.5);
    }
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("profileDistanceUnitMobile") && item("profileDistanceUnitMobile")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    saveScreenshot(window, QStringLiteral("phone-profile-settings-initial.png"));
    const auto beforeScroll = item("profileDistanceUnitMobile")->mapToScene(QPointF()).y();
    // Start in the page gutter, not on the units button, which handles presses.
    const QPoint start(8, window->height() * 3 / 4);
    const QPoint end(8, window->height() / 3);
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).release(0, end, window);
    QTRY_VERIFY(item("profileDistanceUnitMobile")->mapToScene(QPointF()).y() < beforeScroll);
    // Let the Flickable settle before deriving the row's touch coordinates.
    QTest::qWait(1000);
    saveScreenshot(window, QStringLiteral("phone-profile-settings-scrolled.png"));
    auto *truck = item("enableProfile-truck");
    QVERIFY(truck);
    revealControl(truck);
    QTest::qWait(1000);
    QTRY_VERIFY(!item("enableProfile-truck")->property("checked").toBool());
    const auto tapTruckIndicator = [&] {
        auto *row = item("enableProfile-truck");
        QVERIFY(row && row->isVisible());
        auto *indicator = row->property("indicator").value<QQuickItem *>();
        QVERIFY(indicator && indicator->isVisible());
        QVERIFY(QRect(QPoint(0, 0), window->size()).contains(sceneCenter(indicator)));
        tap(indicator);
    };
    tapTruckIndicator();
    QTRY_VERIFY(item("enableProfile-truck") && item("enableProfile-truck")->property("checked").toBool());
    QTest::qWait(1000);
    revealControl(item("enableProfile-truck"));
    QTest::qWait(500);
    tapTruckIndicator();
    QTRY_VERIFY(item("enableProfile-truck") && !item("enableProfile-truck")->property("checked").toBool());
    auto *sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
    QVERIFY(sheet);
    revealControl(item("profileDistanceUnitMobile"));
    QCOMPARE(item("profileDistanceUnitMobile")->property("text").toString(), QStringLiteral("Kilometers and meters"));
    saveScreenshot(window, QStringLiteral("phone-profile-length-row.png"));
    qInfo() << "Length row touch" << sceneCenter(item("profileDistanceUnitMobile"));
    tap(item("profileDistanceUnitMobile"));
    QTRY_VERIFY(sheet->property("visible").toBool());
    auto *choice = item(qPrintable(QStringLiteral("profileDistanceChoice-%1").arg(int(UnitFormatter::NauticalFeet))));
    QTRY_VERIFY(choice && choice->isVisible());
    auto *indicator = choice->property("indicator").value<QQuickItem *>();
    QVERIFY(indicator && indicator->x() < choice->width() / 2);
    auto *cancel = item("cancelProfileDistance");
    auto *apply = item("applyProfileDistance");
    QVERIFY(cancel && apply);
    QTRY_VERIFY(qAbs(cancel->width() - apply->width()) <= 1);
    saveScreenshot(window, QStringLiteral("phone-profile-units-sheet.png"));
    const auto normalHeight = choice->height();
    QVERIFY(choice->setProperty("text", QStringLiteral("A deliberately long translated nautical distance unit label that wraps across multiple lines on a narrow phone")));
    QTRY_VERIFY(choice->height() > normalHeight);
    revealControl(choice);
    saveScreenshot(window, QStringLiteral("phone-profile-units-sheet-wrapped.png"));
    tap(choice);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    tap(item("cancelProfileDistance"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    tap(item("profileDistanceUnitMobile"));
    QTRY_VERIFY(sheet->property("visible").toBool());
    QTRY_VERIFY(choice->isVisible());
    revealControl(choice);
    tap(choice);
    tap(item("applyProfileDistance"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_COMPARE(profiles.distanceUnit(), UnitFormatter::NauticalFeet);
    QCOMPARE(item("profileAltitudeUnit")->property("currentText").toString(), QStringLiteral("Feet"));
    QCOMPARE(item("profileSpeedUnit")->property("currentText").toString(), QStringLiteral("Knots"));
    auto *altitudeRow = item("profileAltitudeUnitMobile");
    auto *speedRow = item("profileSpeedUnitMobile");
    auto *angleRow = item("profileAngleUnitMobile");
    QVERIFY(altitudeRow && speedRow && altitudeRow->isVisible() && speedRow->isVisible());
    QVERIFY(angleRow && angleRow->isVisible());
    QVERIFY(item("profileAngleUnit") && !item("profileAngleUnit")->isVisible());
    QVERIFY(item("profileDistanceUnitMobile")->mapToScene(QPointF()).y() < altitudeRow->mapToScene(QPointF()).y());
    QVERIFY(altitudeRow->mapToScene(QPointF()).y() < speedRow->mapToScene(QPointF()).y());
    QVERIFY(speedRow->mapToScene(QPointF()).y() < angleRow->mapToScene(QPointF()).y());
    QCOMPARE(altitudeRow->property("text").toString(), QStringLiteral("Feet"));
    QCOMPARE(speedRow->property("text").toString(), QStringLiteral("Knots"));
    auto *altitudeAccessible = QAccessible::queryAccessibleInterface(altitudeRow);
    QVERIFY(altitudeAccessible);
    QCOMPARE(altitudeAccessible->text(QAccessible::Name), QStringLiteral("Altitude: Feet"));
    revealControl(altitudeRow);
    saveScreenshot(window, QStringLiteral("phone-profile-unit-rows.png"));
    tap(altitudeRow);
    QTRY_VERIFY(sheet->property("opened").toBool());
    auto *meters = item(qPrintable(QStringLiteral("profileAltitudeChoice-%1").arg(int(UnitFormatter::Meters))));
    QTRY_VERIFY(meters && meters->isVisible());
    auto *accessibleChoice = QAccessible::queryAccessibleInterface(meters);
    QVERIFY(accessibleChoice);
    QCOMPARE(accessibleChoice->role(), QAccessible::RadioButton);
    QCOMPARE(accessibleChoice->text(QAccessible::Name), QStringLiteral("Meters"));
    // The reused sheet can open before its new delegates have filled the layout.
    QTRY_COMPARE(meters->width(), sheet->property("width").toReal());
    revealControl(meters);
    tap(meters);
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Meters));
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    tap(item("cancelProfileDistance"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    altitudeRow->forceActiveFocus();
    tap(altitudeRow);
    QTRY_VERIFY(sheet->property("opened").toBool());
    meters = item(qPrintable(QStringLiteral("profileAltitudeChoice-%1").arg(int(UnitFormatter::Meters))));
    QVERIFY(meters);
    QTRY_VERIFY(meters->isVisible());
    QTRY_COMPARE(meters->width(), sheet->property("width").toReal());
    revealControl(meters);
    tap(meters);
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Meters));
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    meters->forceActiveFocus();
    QTRY_VERIFY(meters->hasActiveFocus());
    QVERIFY(!altitudeRow->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    QTRY_VERIFY(altitudeRow->hasActiveFocus());
    tap(altitudeRow);
    QTRY_VERIFY(sheet->property("opened").toBool());
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Feet));
    meters = item(qPrintable(QStringLiteral("profileAltitudeChoice-%1").arg(int(UnitFormatter::Meters))));
    QVERIFY(meters);
    QTRY_VERIFY(meters->isVisible());
    QTRY_COMPARE(meters->width(), sheet->property("width").toReal());
    revealControl(meters);
    tap(meters);
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Meters));
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    tap(item("applyProfileDistance"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_COMPARE(profiles.altitudeUnit(), UnitFormatter::Meters);
    QCOMPARE(altitudeRow->property("text").toString(), QStringLiteral("Meters"));
    QTRY_COMPARE(altitudeAccessible->text(QAccessible::Name), QStringLiteral("Altitude: Meters"));
    QCOMPARE(settings.value(QStringLiteral("units/default/altitude"), -1).toInt(),
             int(UnitFormatter::Meters));
    revealControl(speedRow);
    QTest::qWait(300);
    saveScreenshot(window, QStringLiteral("phone-profile-speed-row.png"));
    tap(speedRow);
    QTRY_VERIFY(sheet->property("visible").toBool());
    auto *kmh = item(qPrintable(QStringLiteral("profileSpeedChoice-%1").arg(int(UnitFormatter::KilometersPerHour))));
    QTRY_VERIFY(kmh && kmh->isVisible());
    QTest::qWait(300);
    revealControl(kmh);
    qInfo() << "Speed choice touch" << sceneCenter(kmh) << "size" << kmh->size();
    tap(kmh);
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::KilometersPerHour));
    QCOMPARE(profiles.speedUnit(), UnitFormatter::Knots);
    tap(item("cancelProfileDistance"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.speedUnit(), UnitFormatter::Knots);
    QCOMPARE(speedRow->property("text").toString(), QStringLiteral("Knots"));
    tap(speedRow);
    QTRY_VERIFY(sheet->property("opened").toBool());
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Knots));
    QTRY_VERIFY(kmh->isVisible());
    QTRY_COMPARE(kmh->width(), sheet->property("width").toReal());
    revealControl(kmh);
    tap(kmh);
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::KilometersPerHour));
    tap(item("applyProfileDistance"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_COMPARE(profiles.speedUnit(), UnitFormatter::KilometersPerHour);
    auto *speedAccessible = QAccessible::queryAccessibleInterface(speedRow);
    QVERIFY(speedAccessible);
    QTRY_COMPARE(speedAccessible->text(QAccessible::Name), QStringLiteral("Speed: Kilometers per hour"));
    saveScreenshot(window, QStringLiteral("phone-profile-units.png"));

    const auto originalAngle = profiles.angleUnit();
    revealControl(angleRow);
    auto *angleAccessible = QAccessible::queryAccessibleInterface(angleRow);
    QVERIFY(angleAccessible);
    QCOMPARE(angleAccessible->text(QAccessible::Name), QStringLiteral("Angular unit: Degrees"));
    saveScreenshot(window, QStringLiteral("phone-profile-angle-row.png"));
    tap(angleRow);
    QTRY_VERIFY(sheet->property("visible").toBool());
    auto *mils = item(qPrintable(QStringLiteral("profileAngleChoice-%1").arg(int(UnitFormatter::Mils))));
    QTRY_VERIFY(mils && mils->isVisible());
    revealControl(mils);
    saveScreenshot(window, QStringLiteral("phone-profile-angle-sheet.png"));
    tap(mils);
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Mils));
    tap(item("cancelProfileDistance"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.angleUnit(), originalAngle);

    tap(angleRow);
    QTRY_VERIFY(sheet->property("visible").toBool());
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(originalAngle));
    QTRY_VERIFY(mils->isVisible());
    revealControl(mils);
    tap(mils);
    tap(item("applyProfileDistance"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_COMPARE(profiles.angleUnit(), UnitFormatter::Mils);
    QCOMPARE(angleRow->property("text").toString(), QStringLiteral("Mils"));
    angleAccessible = QAccessible::queryAccessibleInterface(angleRow);
    QVERIFY(angleAccessible);
    QTRY_COMPARE(angleAccessible->text(QAccessible::Name), QStringLiteral("Angular unit: Mils"));
    saveScreenshot(window, QStringLiteral("phone-profile-angle-applied.png"));
}

void MapViewTest::roundTripsCoordinateFormats()
{
    const QPointF bern(7.43863, 46.95108);
    QCOMPARE(CoordinateFormats::format(QStringLiteral("builtin:ddd"), bern), QStringLiteral("46.95108° N, 7.43863° E"));
    QCOMPARE(CoordinateFormats::format(QStringLiteral("builtin:olc"), {8.524997, 47.36559}),
             QStringLiteral("8FVC9G8F+6XQ"));
    const auto fourDecimalMinutes = CoordinateFormats::format(QStringLiteral("builtin:ddm4"), bern);
    QCOMPARE(fourDecimalMinutes, QStringLiteral("46°57.0648′ N, 07°26.3178′ E"));
    QVERIFY(CoordinateFormats::format(QStringLiteral("builtin:ddd"), {181, 0}).isEmpty());
    const auto choices = CoordinateFormats::choices();
    QCOMPARE(choices.size(), 10);
    MapSearch search;
    const auto role = search.roleNames().key("placeLocation");
    for (const auto &choice : choices) {
        const auto id = choice.toMap().value(QStringLiteral("id")).toString();
        const auto formatted = CoordinateFormats::format(id, bern);
        QVERIFY2(!formatted.isEmpty(), qPrintable(id));
        search.setQuery(formatted);
        QCOMPARE(search.rowCount(), 1);
        const auto point = search.data(search.index(0), role).toPointF();
        const QGeoCoordinate found(point.y(), point.x());
        QVERIFY2(found.distanceTo(QGeoCoordinate(bern.y(), bern.x())) < 25, qPrintable(formatted));
    }
    search.setQuery(fourDecimalMinutes);
    QCOMPARE(search.rowCount(), 1);
    search.setQuery(QStringLiteral("46°xx′ N, 7°26.3178′ E"));
    QCOMPARE(search.rowCount(), 0);
    search.setQuery(QStringLiteral("91°57.0648′ N, 7°26.3178′ E"));
    QCOMPARE(search.rowCount(), 0);
    search.setQuery(QStringLiteral("46°60.0000′ N, 7°26.3178′ E"));
    QCOMPARE(search.rowCount(), 0);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    const auto degrees = QStringLiteral("builtin:ddd");
    const auto seconds = QStringLiteral("builtin:dms");
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.coordinateFormatIds(), CoordinateFormats::defaults());
    profiles.setCoordinateFormatIds({QStringLiteral("  BUILTIN:DMS "), QStringLiteral("missing"), seconds, degrees});
    QCOMPARE(profiles.coordinateFormatIds(), QStringList({seconds, degrees}));
    profiles.setAvailable(QStringLiteral("car"), true);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.coordinateFormatIds(), CoordinateFormats::defaults());
    profiles.setActive(QStringLiteral("default"));
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.coordinateFormatIds(), QStringList({seconds, degrees}));
    reopened.setCoordinateFormatIds({});
    QCOMPARE(reopened.coordinateFormatIds(), CoordinateFormats::defaults());
}

void MapViewTest::changesCoordinateFormatsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY(control && control->isVisible());
        revealControl(control);
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("coordinateFormatsAction"));
    waitForLayers(window);
    QCOMPARE(item("coordinateFormatsAction")->property("text").toString(),
             profiles.coordinateFormatTitle(profiles.coordinateFormatIds().first()));
    profiles.setAvailable(QStringLiteral("car"), true);
    profiles.setActive(QStringLiteral("car"));
    profiles.setCoordinateFormatIds({QStringLiteral("builtin:dms"), QStringLiteral("builtin:ddd")});
    QTRY_COMPARE(item("coordinateFormatsAction")->property("text").toString(),
                 profiles.coordinateFormatTitle(QStringLiteral("builtin:dms")));
    profiles.setActive(QStringLiteral("default"));
    QTRY_COMPARE(item("coordinateFormatsAction")->property("text").toString(),
                 profiles.coordinateFormatTitle(CoordinateFormats::defaults().first()));
    tap("coordinateFormatsAction");
    QTRY_VERIFY(item("coordinateFormatsPage") && item("coordinateFormatsPage")->isVisible());
    waitForLayers(window);
    tap("raiseFormat-builtin:dms");
    QTRY_VERIFY(item("raiseFormat-builtin:dms") && item("raiseFormat-builtin:ddm4")
                && sceneCenter(item("raiseFormat-builtin:dms")).y()
                       < sceneCenter(item("raiseFormat-builtin:ddm4")).y());
    tap("raiseFormat-builtin:dms");
    QTRY_VERIFY(item("raiseFormat-builtin:dms") && item("raiseFormat-builtin:ddm")
                && sceneCenter(item("raiseFormat-builtin:dms")).y()
                       < sceneCenter(item("raiseFormat-builtin:ddm")).y());
    tap("raiseFormat-builtin:dms");
    QTRY_VERIFY(item("raiseFormat-builtin:dms") && !item("raiseFormat-builtin:dms")->isEnabled());
    tap("removeFormat-builtin:utm");
    QTRY_COMPARE(item("availableCoordinateFormats")->property("currentValue").toString(), QStringLiteral("builtin:utm"));
    tap("addCoordinateFormat");
    QCOMPARE(profiles.coordinateFormatIds(), CoordinateFormats::defaults());
    saveScreenshot(window, QStringLiteral("phone-coordinate-formats.png"));
    tap("applyCoordinateFormats");
    QTRY_COMPARE(profiles.coordinateFormatIds().last(), QStringLiteral("builtin:utm"));
    QCOMPARE(profiles.coordinateFormatIds().first(), QStringLiteral("builtin:dms"));
    waitForLayers(window);
    QTRY_COMPARE(item("coordinateFormatsAction")->property("text").toString(),
                 profiles.coordinateFormatTitle(QStringLiteral("builtin:dms")));
    tap("coordinateFormatsAction");
    QTRY_VERIFY(item("coordinateFormatsPage") && item("coordinateFormatsPage")->isVisible());
    waitForLayers(window);
    tap("raiseFormat-builtin:ddd");
    auto *back = window->findChild<QObject *>(QStringLiteral("backFromCoordinateFormats"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("keepEditingCoordinateFormats") && item("keepEditingCoordinateFormats")->isVisible());
    tap("keepEditingCoordinateFormats");
    QTRY_VERIFY(!item("keepEditingCoordinateFormats") || !item("keepEditingCoordinateFormats")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("discardCoordinateFormats") && item("discardCoordinateFormats")->isVisible());
    tap("discardCoordinateFormats");
    QTRY_VERIFY(!item("coordinateFormatsPage") || !item("coordinateFormatsPage")->isVisible());
    QCOMPARE(profiles.coordinateFormatIds().first(), QStringLiteral("builtin:dms"));
    waitForLayers(window);
    QTRY_COMPARE(item("coordinateFormatsAction")->property("text").toString(),
                 profiles.coordinateFormatTitle(QStringLiteral("builtin:dms")));
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    waitForLayers(window);
    const QPointF location(7.43863, 46.95108);
    QVariantMap link{{QStringLiteral("location"), location}, {QStringLiteral("label"), QStringLiteral("Bern")},
                     {QStringLiteral("zoom"), 12}, {QStringLiteral("query"), QString()}};
    QVERIFY(QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(link))));
    QTRY_VERIFY(item("placeCoordinates") && item("placeCoordinates")->isVisible());
    const auto degreesMinutesSeconds = CoordinateFormats::format(QStringLiteral("builtin:dms"), location);
    QCOMPARE(item("placeCoordinates")->property("text").toString(), degreesMinutesSeconds);
    auto *coordinateHeader = item("togglePlaceCoordinates");
    QVERIFY(coordinateHeader && coordinateHeader->isVisible());
    revealControl(coordinateHeader);
    const auto headerCenter = sceneCenter(coordinateHeader);
    QTest::touchEvent(window, touch).press(0, headerCenter, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), degreesMinutesSeconds);
    QTest::touchEvent(window, touch).release(0, headerCenter, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), degreesMinutesSeconds);
    QVERIFY(!item("copyShortPlaceCoordinates")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-place-dms.png"));
    const auto *placePanel = item("placePanel");
    QVERIFY(placePanel && placePanel->parentItem());
    const auto availableHeight = placePanel->parentItem()->height();
    tap("togglePlaceDetails");
    QTRY_COMPARE(placePanel->height(), qRound(availableHeight * 0.75));
    saveScreenshot(window, QStringLiteral("phone-place-partial-details.png"));
    auto *details = item("placeDetailsScroll");
    QVERIFY(details);
    const auto swipeStart = details->mapToScene({details->width() / 2, details->height() * 0.75}).toPoint();
    QTest::touchEvent(window, touch).press(0, swipeStart, window);
    QTest::qWait(30);
    QTest::touchEvent(window, touch).move(0, swipeStart - QPoint(0, 40), window);
    QTest::qWait(30);
    QTest::touchEvent(window, touch).move(0, swipeStart - QPoint(0, 85), window);
    QTest::qWait(30);
    QTest::touchEvent(window, touch).release(0, swipeStart - QPoint(0, 85), window);
    QTRY_COMPARE(placePanel->height(), availableHeight);
    tap("placeSheetHeight");
    QTRY_COMPARE(placePanel->height(), qRound(availableHeight * 0.75));
    tap("placeSheetHeight");
    QTRY_COMPARE(placePanel->height(), availableHeight);
    tap("togglePlaceCoordinates");
    QTRY_VERIFY(item("copyShortPlaceCoordinates")->isVisible());
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-place-coordinate-rows.png"));
    tap("copyShortPlaceCoordinates");
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("46.95108 7.43863"));
    QTRY_VERIFY(item("copyFormat-builtin:ddd") && item("copyFormat-builtin:ddd")->isVisible());
    tap("copyFormat-builtin:ddd");
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), CoordinateFormats::format(QStringLiteral("builtin:ddd"), location));
    const auto mapUrl = QStringLiteral("https://osmand.net/map?pin=46.95108,7.43863#%1/46.95108/7.43863")
                            .arg(placePanel->property("mapZoom").toInt());
    tap("copyPlaceCoordinatesMapLink");
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), mapUrl);
    saveScreenshot(window, QStringLiteral("phone-place-coordinate-link.png"));
    window->setHeight(420);
    auto *collapse = item("togglePlaceDetails");
    auto *navigation = item("routeToPlace");
    auto *shortcuts = item("placePrimaryActions");
    QVERIFY(details && collapse && navigation && shortcuts);
    QTRY_VERIFY(details->property("contentHeight").toReal() > details->height() + 120);
    const auto scrollStart = details->mapToScene({details->width() * 0.1, details->height() - 12}).toPoint();
    const auto scrollDistance = qRound(details->height() * 0.75);
    for (int attempt = 0; attempt < 4 && !details->property("atYEnd").toBool(); ++attempt) {
        QTest::touchEvent(window, touch).press(0, scrollStart, window);
        for (int step = 1; step <= 4; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, scrollStart - QPoint(0, step * scrollDistance / 4), window);
        }
        QTest::touchEvent(window, touch).release(0, scrollStart - QPoint(0, scrollDistance), window);
        waitForLayers(window);
    }
    QTRY_VERIFY(details->property("atYEnd").toBool());
    QTRY_VERIFY(!details->property("moving").toBool());
    waitForLayers(window);
    const auto viewportTop = details->mapToScene({0, 0}).y();
    QTRY_VERIFY(shortcuts->mapToScene({0, shortcuts->height()}).y() <= viewportTop);
    const auto actionIsPinned = [details, viewportTop](const QQuickItem *action) {
        const auto relativeY = sceneCenter(action).y() - viewportTop;
        return relativeY >= 0 && relativeY <= action->height() && relativeY < details->height();
    };
    QVERIFY(actionIsPinned(collapse));
    QVERIFY(actionIsPinned(navigation));
    saveScreenshot(window, QStringLiteral("phone-place-collapse-navigation-pinned.png"));
    const auto collapseCenter = sceneCenter(collapse);
    QTest::touchEvent(window, touch).press(0, collapseCenter, window);
    QTest::touchEvent(window, touch).release(0, collapseCenter, window);
    QTRY_VERIFY(!item("copyShortPlaceCoordinates")->isVisible());
}

void MapViewTest::searchesProjectedCoordinateSystems()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto id = QStringLiteral("epsg:3857");
    const auto title = QStringLiteral("WGS 84 / Pseudo-Mercator");
    const auto found = profiles.searchProjectedFormats(QStringLiteral("EPSG:3857"), {});
    QVERIFY(!found.isEmpty());
    QCOMPARE(found.first().toMap().value(QStringLiteral("id")).toString(), id);
    QCOMPARE(found.first().toMap().value(QStringLiteral("title")).toString(), title);
    QCOMPARE(profiles.coordinateFormatTitle(id), title);
    QVERIFY(!profiles.searchProjectedFormats(QStringLiteral("pseudo-mercator"), {}).isEmpty());
    QVERIFY(!profiles.searchProjectedFormats(QStringLiteral("France"), {}).isEmpty());
    QVERIFY(profiles.searchProjectedFormats(QStringLiteral("3857"), {id}).isEmpty());
    QVERIFY(profiles.searchProjectedFormats(QStringLiteral("4326"), {}).isEmpty());
    QVERIFY(profiles.searchProjectedFormats(QStringLiteral("not a reference system"), {}).isEmpty());
    profiles.setCoordinateFormatIds({QStringLiteral("  EPSG:03857 "), id, QStringLiteral("builtin:ddd")});
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.coordinateFormatIds(), QStringList({id, QStringLiteral("builtin:ddd")}));
    QCOMPARE(profiles.formatCoordinates(id, {1, 1}), QStringLiteral("111 319.49, 111 325.14"));
    QVERIFY(profiles.formatCoordinates(QStringLiteral("epsg:99999999"), {1, 1}).isEmpty());
    QVERIFY(profiles.formatCoordinates(QStringLiteral("epsg:4326"), {1, 1}).isEmpty());
    QCOMPARE(ProjectedCoordinates::format(3857, {0, 0}), QStringLiteral("0.00, 0.00"));
    QCOMPARE(ProjectedCoordinates::format(3857, {1, 1}), QStringLiteral("111 319.49, 111 325.14"));
    const auto projectedControl = ProjectedCoordinates::parse(QStringLiteral("epsg:3857 111 319.49, 111 325.14"));
    QVERIFY(projectedControl);
    QVERIFY(std::abs(projectedControl->x() - 1) < 1e-6);
    QVERIFY(std::abs(projectedControl->y() - 1) < 1e-6);
    QVERIFY(!ProjectedCoordinates::parse(QStringLiteral("epsg:3857 0, 1000000000")));
    QVERIFY(!ProjectedCoordinates::parse(QStringLiteral("epsg:4326 0, 0")));
    QCOMPARE(ProjectedCoordinates::format(32631, {2.2945, 48.8584}),
             QStringLiteral("448 252.00, 5 411 954.91"));
    const auto utmControl = ProjectedCoordinates::parse(QStringLiteral("epsg:32631 448252.00, 5411954.91"));
    QVERIFY(utmControl);
    QVERIFY(std::abs(utmControl->x() - 2.2945) < 1e-5);
    QVERIFY(std::abs(utmControl->y() - 48.8584) < 1e-5);
    QVERIFY(ProjectedCoordinates::format(32631, {181, 0}).isEmpty());

    MapSearch search;
    search.setQuery(QStringLiteral("EPSG:3857 111 319,49; 111 325,14"));
    QCOMPARE(search.rowCount(), 1);
    const auto location = search.data(search.index(0), search.roleNames().key("placeLocation")).toPointF();
    QVERIFY(std::abs(location.x() - 1) < 1e-6);
    QVERIFY(std::abs(location.y() - 1) < 1e-6);
    QVERIFY(!search.coordinateLocation(QStringLiteral("EPSG:99999999 0, 0")).isValid());
    QVERIFY(!search.coordinateLocation(QStringLiteral("EPSG:3857 text; 0")).isValid());
}

void MapViewTest::opensProjectedCoordinatesWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        revealControl(control);
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *profilesAction = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    QTRY_VERIFY(item("coordinateFormatsAction"));
    waitForLayers(window);
    tap("coordinateFormatsAction");
    QTRY_VERIFY(item("addProjectedFormat") && item("addProjectedFormat")->isVisible());
    waitForLayers(window);
    tap("addProjectedFormat");
    QTRY_VERIFY(item("projectedFormatQuery") && item("projectedFormatQuery")->isVisible());
    QVERIFY(item("projectedFormatQuery")->setProperty("text", QStringLiteral("3857")));
    QTRY_VERIFY(item("projectedFormat-3857") && item("projectedFormat-3857")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-projected-format-picker.png"));
    tap("projectedFormat-3857");
    QTRY_VERIFY(item("removeFormat-epsg:3857") && item("removeFormat-epsg:3857")->isVisible());
    tap("applyCoordinateFormats");
    QTRY_COMPARE(profiles.coordinateFormatIds().last(), QStringLiteral("epsg:3857"));
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    waitForLayers(window);

    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.16, 56.93}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    window->resize(1200, 720);
    QTRY_VERIFY(window->width() >= 1200 && window->height() >= 720);
    QTRY_VERIFY(drawer->property("isMenu").toBool());
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("compactMapActions"))->isVisible());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("mainMapPage"))->property("title").toString(), QString());
    saveScreenshot(window, QStringLiteral("desktop-loaded-map-chrome.png"));
    window->resize(390, 720);
    QTRY_VERIFY(!drawer->property("isMenu").toBool());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("compactMapActions"))->isVisible());
    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(searchAction && QMetaObject::invokeMethod(searchAction, "trigger"));
    QTRY_VERIFY(item("advancedCoordinateSearch") && item("advancedCoordinateSearch")->isVisible());
    waitForLayers(window);
    tap("advancedCoordinateSearch");
    QTRY_VERIFY(item("chooseProjectedSearchFormat") && item("chooseProjectedSearchFormat")->isVisible());
    auto *accessibleFirst = QAccessible::queryAccessibleInterface(item("coordinateSearchFirst"));
    QVERIFY(accessibleFirst);
    QCOMPARE(accessibleFirst->text(QAccessible::Name), QStringLiteral("Coordinates"));
    QVERIFY(item("coordinateSearchFirst")->setProperty("text", QStringLiteral("-12.5")));
    tap("showCoordinateSearch");
    QTRY_VERIFY(item("coordinateSearchError") && item("coordinateSearchError")->isVisible());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("-12.5"));
    QVERIFY(item("coordinateSearchFirst")->setProperty("text", QStringLiteral("-12.5, 23.5")));
    QTRY_VERIFY(!item("coordinateSearchError")->isVisible());
    tap("chooseProjectedSearchFormat");
    auto *coordinateDialog = window->findChild<QObject *>(QStringLiteral("coordinateSearchDialog"));
    QVERIFY(coordinateDialog);
    auto *picker = coordinateDialog->findChild<QObject *>(QStringLiteral("projectedFormatsDialog"));
    QVERIFY(picker);
    QTRY_VERIFY(picker->property("opened").toBool());
    auto *pickerContent = picker->property("contentItem").value<QQuickItem *>();
    QVERIFY(pickerContent);
    const auto pickerItem = [pickerContent](const char *name) {
        return sceneItem(pickerContent, QString::fromLatin1(name));
    };
    QTRY_VERIFY(pickerItem("projectedFormatQuery") && pickerItem("projectedFormatQuery")->isVisible());
    QVERIFY(pickerItem("projectedFormatQuery")->setProperty("text", QStringLiteral("3857")));
    QTRY_VERIFY(pickerItem("projectedFormat-3857") && pickerItem("projectedFormat-3857")->isVisible());
    auto *result = pickerItem("projectedFormat-3857");
    revealControl(result);
    const auto point = sceneCenter(result);
    QVERIFY(!window->grabWindow().isNull());
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(!picker->property("opened").toBool());
    QTRY_COMPARE(coordinateDialog->property("formatId").toString(), QStringLiteral("epsg:3857"));
    QTRY_VERIFY(item("coordinateSearchNorthing") && item("coordinateSearchNorthing")->isVisible());
    QTRY_COMPARE(accessibleFirst->text(QAccessible::Name), QStringLiteral("Easting"));
    auto *accessibleNorthing = QAccessible::queryAccessibleInterface(item("coordinateSearchNorthing"));
    QVERIFY(accessibleNorthing);
    QCOMPARE(accessibleNorthing->text(QAccessible::Name), QStringLiteral("Northing"));
    QVERIFY(item("coordinateSearchFirst")->setProperty("text", QStringLiteral("bad")));
    QVERIFY(item("coordinateSearchNorthing")->setProperty("text", QStringLiteral("111 325,14")));
    tap("showCoordinateSearch");
    QTRY_VERIFY(item("coordinateSearchError")->isVisible());
    QVERIFY(item("coordinateSearchFirst")->setProperty("text", QStringLiteral("111 319,49")));
    saveScreenshot(window, QStringLiteral("phone-search-projected-coordinates.png"));
    tap("showCoordinateSearch");
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    const auto location = item("placePanel")->property("location").toPointF();
    QVERIFY(std::abs(location.x() - 1) < 1e-6);
    QVERIFY(std::abs(location.y() - 1) < 1e-6);
}

void MapViewTest::opensArabicDrawerSearchWithTouch()
{
    const QLocale previousLocale;
    const auto previousDirection = QGuiApplication::layoutDirection();
    const auto restore = qScopeGuard([previousLocale, previousDirection] {
        QLocale::setDefault(previousLocale);
        QGuiApplication::setLayoutDirection(previousDirection);
    });
    QLocale::setDefault(QLocale(QLocale::Arabic));
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    QCOMPARE(QLocale().textDirection(), Qt::RightToLeft);
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral("osmlin_ar"), QCoreApplication::applicationDirPath()));
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const auto removeTranslator = qScopeGuard([&translator] { QCoreApplication::removeTranslator(&translator); });
    const QString expected = QString::fromUtf8("بحث");
    QCOMPARE(QCoreApplication::translate("Main", "Search"), expected);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && !drawer->property("isMenu").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QCOMPARE(drawer->property("edge").toInt(), int(Qt::RightEdge));
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action);
    QCOMPARE(action->property("text").toString(), expected);
    auto *row = sceneItem(content, QStringLiteral("compactDrawerAction-searchAction"));
    auto *label = sceneItem(content, QStringLiteral("compactDrawerAction-searchAction-label"));
    QVERIFY(row && label);
    QTRY_VERIFY(row->isVisible() && row->isEnabled() && label->isVisible());
    QCOMPARE(row->property("text").toString(), expected);
    QCOMPARE(label->property("text").toString(), expected);
    QSignalSpy clicked(row, SIGNAL(clicked()));
    QSignalSpy triggered(action, SIGNAL(triggered(QObject*)));
    QVERIFY(clicked.isValid());
    QVERIFY(triggered.isValid());
    const auto point = sceneCenter(row);
    QVERIFY(QRect(QPoint(), window->size()).contains(point));
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_COMPARE(clicked.count(), 1);
    QTRY_COMPARE(triggered.count(), 1);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchPage"))
                && sceneItem(window->contentItem(), QStringLiteral("searchPage"))->isVisible());
}

void MapViewTest::switchesDrawerProfileInRtlWithTouch()
{
    const auto previousDirection = QGuiApplication::layoutDirection();
    const auto restore = qScopeGuard([previousDirection] {
        QGuiApplication::setLayoutDirection(previousDirection);
    });
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    QCOMPARE(QGuiApplication::layoutDirection(), Qt::RightToLeft);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && !drawer->property("isMenu").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *profileSwitch = sceneItem(content, QStringLiteral("drawerProfileSwitch"));
    QVERIFY(profileSwitch && profileSwitch->isVisible() && profileSwitch->isEnabled());
    QCOMPARE(drawer->property("edge").toInt(), int(Qt::RightEdge));
    auto *icon = sceneItem(content, QStringLiteral("drawerProfileIcon"));
    auto *backing = sceneItem(content, QStringLiteral("drawerProfileIconBacking"));
    auto *name = sceneItem(content, QStringLiteral("drawerProfileName"));
    QVERIFY(icon && backing && name && icon->isVisible() && backing->isVisible() && name->isVisible());
    QCOMPARE(icon->width(), 24.0);
    QCOMPARE(icon->height(), 24.0);
    QVERIFY(backing->width() > icon->width() && backing->height() > icon->height());
    QCOMPARE(backing->mapToScene(backing->boundingRect().center()),
             icon->mapToScene(icon->boundingRect().center()));
    QTRY_VERIFY(sceneCenter(icon).x() > sceneCenter(name).x());
    const auto point = sceneCenter(profileSwitch);
    QVERIFY(QRect(QPoint(), window->size()).contains(point));
    for (auto *ancestor = profileSwitch; ancestor; ancestor = ancestor->parentItem())
        if (ancestor->clip())
            QVERIFY(ancestor->contains(ancestor->mapFromScene(point)));
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(drawer->property("choosingProfile").toBool());
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(!drawer->property("choosingProfile").toBool());
    QVERIFY(drawer->property("opened").toBool());
    auto *configure = sceneItem(content, QStringLiteral("drawerConfigureProfile"));
    QVERIFY(configure && configure->isVisible() && configure->isEnabled());
    const auto configurePoint = sceneCenter(configure);
    QTest::touchEvent(window, touch).press(0, configurePoint, window);
    QTest::touchEvent(window, touch).release(0, configurePoint, window);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("profilesPage"))
                && sceneItem(window->contentItem(), QStringLiteral("profilesPage"))->isVisible());
}

void MapViewTest::opensProfilesAndLauncherActions()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto importProfile = [&](const QString &id, const QString &routing, const QJsonObject &prefs) {
        const auto path = directory.filePath(id + QStringLiteral(".osf"));
        const ProfileArchive::Profile source{id, id, QStringLiteral("car"), routing, prefs, {}, {}};
        return ProfileArchive::write(path, source) && profiles.importProfiles(QUrl::fromLocalFile(path)).isEmpty();
    };
    QVERIFY(importProfile(QStringLiteral("import_known"), QStringLiteral("car"), {{"derived_profile", "default"}}));
    QVERIFY(importProfile(QStringLiteral("import_derived"), QStringLiteral("car"), {{"derived_profile", "truck"}}));
    QVERIFY(importProfile(QStringLiteral("import_motorcycle"), QStringLiteral("car"), {{"derived_profile", "motorcycle"}}));
    QVERIFY(importProfile(QStringLiteral("import_wrong_derived"), QStringLiteral("bicycle"), {{"derived_profile", "truck"}}));
    QVERIFY(importProfile(QStringLiteral("import_future_derived"), QStringLiteral("car"), {{"derived_profile", "future"}}));
    QVERIFY(importProfile(QStringLiteral("import_case_derived"), QStringLiteral("CAR"), {{"derived_profile", "truck"}}));
    QVERIFY(importProfile(QStringLiteral("import_missing"), QStringLiteral("car"), {}));
    QVERIFY(importProfile(QStringLiteral("import_unknown"), QStringLiteral("future_router"), {{"derived_profile", "default"}}));
    profiles.setPluginProfiles(QStringLiteral("example.plugin"),
        {{QStringLiteral("plugin_derived"), QStringLiteral("Plugin derived"), QStringLiteral("car"),
          QStringLiteral("car"), {{"derived_profile", "truck"}}, {{"routingProfile", "car"}}, {}}});
    const auto subtitleIdentity = [](const ApplicationProfiles &model, const QString &id) {
        for (const auto &entry : model.profiles()) {
            const auto row = entry.toMap();
            if (row.value(QStringLiteral("id")).toString() == id)
                return row.value(QStringLiteral("subtitleRoutingProfile")).toString();
        }
        return QString();
    };
    QCOMPARE(subtitleIdentity(profiles, QStringLiteral("import_derived")), QStringLiteral("truck"));
    QCOMPARE(subtitleIdentity(profiles, QStringLiteral("plugin_derived")), QString());
    QCOMPARE(profiles.routingProfileFor(QStringLiteral("import_derived")), QStringLiteral("car"));
    {
        ApplicationProfiles restored(settings);
        QCOMPARE(subtitleIdentity(restored, QStringLiteral("import_derived")), QStringLiteral("truck"));
        QCOMPARE(restored.routingProfileFor(QStringLiteral("import_derived")), QStringLiteral("car"));
        QCOMPARE(subtitleIdentity(restored, QStringLiteral("plugin_derived")), QString());
    }
    const auto customCar = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Custom car"));
    QVERIFY(!customCar.isEmpty());
    const auto customTruck = profiles.createProfile(QStringLiteral("truck"), QStringLiteral("Custom truck"));
    QVERIFY(!customTruck.isEmpty());
    QVERIFY(profiles.setAvailable(QStringLiteral("boat"), true));
    QVERIFY(profiles.setAvailable(QStringLiteral("moped"), true));
    QVERIFY(profiles.setAvailable(QStringLiteral("train"), true));
    QVERIFY(profiles.setAvailable(QStringLiteral("ski"), true));
    QVERIFY(profiles.setAvailable(QStringLiteral("horse"), true));
    QVERIFY(profiles.setAvailable(QStringLiteral("truck"), true));
    QVERIFY(profiles.setAvailable(QStringLiteral("motorcycle"), true));
    QVERIFY(profiles.setAvailable(QStringLiteral("aircraft"), true));
    const QColor walkingColor(QStringLiteral("#e14030"));
    const QColor carColor(QStringLiteral("#2470d0"));
    QVERIFY(walkingColor != carColor);
    QVERIFY(profiles.updateProfileAppearance(QStringLiteral("pedestrian"),
                                             QStringLiteral("ic_action_pedestrian_dark"), walkingColor));
    QVERIFY(profiles.updateProfileAppearance(QStringLiteral("car"),
                                             QStringLiteral("ic_action_car_dark"), carColor));
    profiles.setActive(QStringLiteral("aircraft"));
    QCOMPARE(profiles.routingProfile(), QStringLiteral("aircraft"));
    profiles.setActive(QStringLiteral("truck"));
    QCOMPARE(profiles.routingProfile(), QStringLiteral("truck"));
    profiles.setActive(QStringLiteral("motorcycle"));
    QCOMPARE(profiles.routingProfile(), QStringLiteral("motorcycle"));
    profiles.setActive(QStringLiteral("boat"));
    QCOMPARE(profiles.routingProfile(), QStringLiteral("boat"));
    profiles.setActive(QStringLiteral("pedestrian"));
    // Older versions have one feature-group order and no layout-specific order.
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trip_recording_time"), true));
    settings.setValue(QStringLiteral("widgets/pedestrian/order"),
                      QStringList{QStringLiteral("battery"), QStringLiteral("future_widget"),
                                  QStringLiteral("plain_time")});
    const auto legacyOrder = profiles.widgetsForLayout(QStringLiteral("portrait"));
    QCOMPARE(legacyOrder, profiles.widgetsForLayout(QStringLiteral("landscape")));
    const auto legacyIndex = [&legacyOrder](const QString &id) {
        for (int i = 0; i < legacyOrder.size(); ++i)
            if (legacyOrder.at(i).toMap().value(QStringLiteral("id")).toString() == id)
                return i;
        return -1;
    };
    QVERIFY(legacyIndex(QStringLiteral("battery")) < legacyIndex(QStringLiteral("plain_time")));
    settings.remove(QStringLiteral("widgets/pedestrian/order"));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const QPointF home(24.159547, 56.92607);
    QVERIFY(favorites.add(QStringLiteral("home"), QStringLiteral("personal"), home));
    QVERIFY(!favorites.specialLocation(QStringLiteral("work")).isValid());
    QCOMPARE(favorites.specialLocation(QStringLiteral("home")).toPointF(), home);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QCOMPARE(map->routePlanner()->profile(), QStringLiteral("pedestrian"));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    const auto profileLabel = [&profiles] {
        for (const auto &entry : profiles.profiles()) {
            const auto profile = entry.toMap();
            if (profile.value(QStringLiteral("id")).toString() == profiles.active())
                return profile.value(QStringLiteral("label")).toString();
        }
        return QString();
    };
    QTRY_COMPARE(drawer->property("title").toString(), profileLabel());
    const auto profileIcon = [&profiles] {
        for (const auto &entry : profiles.profiles()) {
            const auto profile = entry.toMap();
            if (profile.value(QStringLiteral("id")).toString() == profiles.active())
                return profile.value(QStringLiteral("icon")).toString();
        }
        return QString();
    };
    const auto profileColor = [&profiles] {
        for (const auto &entry : profiles.profiles()) {
            const auto profile = entry.toMap();
            if (profile.value(QStringLiteral("id")).toString() == profiles.active())
                return profile.value(QStringLiteral("color")).value<QColor>();
        }
        return QColor();
    };
    QTRY_COMPARE(drawer->property("titleIcon").toString(), profileIcon());
    profiles.setActive(QStringLiteral("car"));
    QTRY_COMPARE(drawer->property("title").toString(), profileLabel());
    QTRY_COMPARE(drawer->property("titleIcon").toString(), profileIcon());
    profiles.setActive(QStringLiteral("pedestrian"));
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    auto *configureProfile = sceneItem(drawerContent, QStringLiteral("drawerConfigureProfile"));
    QVERIFY(configureProfile);
    QTRY_VERIFY(configureProfile->isVisible());
    auto *drawerName = sceneItem(drawerContent, QStringLiteral("drawerProfileName"));
    auto *drawerIcon = sceneItem(drawerContent, QStringLiteral("drawerProfileIcon"));
    auto *drawerIconBacking = sceneItem(drawerContent, QStringLiteral("drawerProfileIconBacking"));
    auto *drawerSubtitle = sceneItem(drawerContent, QStringLiteral("drawerHeaderProfileSubtitle"));
    QVERIFY(drawerName && drawerIcon && drawerIconBacking && drawerSubtitle);
    QTRY_VERIFY(drawerIconBacking->isVisible());
    QCOMPARE(drawerIcon->width(), 24.0);
    QVERIFY(drawerIconBacking->width() > drawerIcon->width());
    QCOMPARE(drawerIconBacking->property("radius").toReal(), drawerIconBacking->width() / 2);
    QCOMPARE(sceneCenter(drawerIconBacking), sceneCenter(drawerIcon));
    QCOMPARE(drawerIconBacking->mapToScene(drawerIconBacking->boundingRect().center()),
             drawerIcon->mapToScene(drawerIcon->boundingRect().center()));
    QTRY_COMPARE(drawerName->property("text").toString(), profileLabel());
    QTRY_COMPARE(drawerSubtitle->property("text").toString(), QStringLiteral("Type: On foot"));
    QVERIFY(drawerSubtitle->isVisible());
    QVERIFY(sceneCenter(drawerName).y() < sceneCenter(drawerSubtitle).y());
    QCOMPARE(drawerIcon->property("source").toString(), profileIcon());
    QVERIFY(drawerIcon->property("isMask").toBool());
    QCOMPARE(profileColor(), walkingColor);
    QCOMPARE(drawerIcon->property("color").value<QColor>(), profileColor());
    auto *headerTint = sceneItem(drawerContent, QStringLiteral("drawerHeaderTint"));
    QVERIFY(headerTint && headerTint->isVisible());
    QCOMPARE(headerTint->opacity(), 0.15);
    QCOMPARE(headerTint->property("color").value<QColor>(), walkingColor);
    QVERIFY(sceneCenter(drawerName).y() < sceneCenter(configureProfile).y());
    saveScreenshot(window, QStringLiteral("phone-drawer-profile-shortcut.png"));
    auto *drawerTouch = QTest::createTouchDevice();
    auto *switchProfile = sceneItem(drawerContent, QStringLiteral("drawerProfileSwitch"));
    QVERIFY(switchProfile && switchProfile->isVisible());
    auto *switchAccessible = QAccessible::queryAccessibleInterface(switchProfile);
    QVERIFY(switchAccessible);
    QCOMPARE(switchAccessible->text(QAccessible::Name), profileLabel());
    auto *chevron = sceneItem(drawerContent, QStringLiteral("drawerProfileChevron"));
    QVERIFY(chevron && chevron->isVisible());
    QVERIFY(chevron->property("isMask").toBool());
    QCOMPARE(chevron->property("source").toUrl(), QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/drawer-chevron.svg")));
    QVERIFY(QFile::exists(QStringLiteral(":/qt/qml/Osmlin/drawer-chevron.svg")));
    QCOMPARE(chevron->rotation(), 0.0);
    const auto switchPoint = sceneCenter(switchProfile);
    QTest::touchEvent(window, drawerTouch).press(0, switchPoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, switchPoint, window);
    QTRY_VERIFY(drawer->property("choosingProfile").toBool());
    QTRY_COMPARE(chevron->rotation(), 180.0);
    QTest::touchEvent(window, drawerTouch).press(0, switchPoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, switchPoint, window);
    QTRY_VERIFY(!drawer->property("choosingProfile").toBool());
    QTRY_COMPARE(chevron->rotation(), 0.0);
    QTest::touchEvent(window, drawerTouch).press(0, switchPoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, switchPoint, window);
    QTRY_VERIFY(drawer->property("choosingProfile").toBool());
    for (const auto &fixture : {qMakePair(QStringLiteral("import_known"), QStringLiteral("Type: Car")),
                                qMakePair(QStringLiteral("import_derived"), QStringLiteral("Type: Truck")),
                                qMakePair(QStringLiteral("import_motorcycle"), QStringLiteral("Type: Motorcycle")),
                                qMakePair(QStringLiteral("import_wrong_derived"), QStringLiteral("User profile")),
                                qMakePair(QStringLiteral("import_future_derived"), QStringLiteral("User profile")),
                                qMakePair(QStringLiteral("import_case_derived"), QStringLiteral("User profile")),
                                qMakePair(QStringLiteral("import_missing"), QStringLiteral("User profile")),
                                qMakePair(QStringLiteral("import_unknown"), QStringLiteral("User profile"))}) {
        auto *entry = sceneItem(drawerContent, QStringLiteral("drawerProfile-") + fixture.first);
        QVERIFY(entry);
        QCOMPARE(entry->property("profileSubtitle").toString(), fixture.second);
    }
    auto *customCarEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-") + customCar);
    auto *customTruckEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-") + customTruck);
    QVERIFY(customCarEntry && customTruckEntry);
    auto *diagManage = sceneItem(drawerContent, QStringLiteral("drawerManageProfiles"));
    QVERIFY(diagManage);
    auto *diagFlick = diagManage->parentItem();
    while (diagFlick && !diagFlick->property("contentY").isValid())
        diagFlick = diagFlick->parentItem();
    QVERIFY(diagFlick);
    QTest::qWait(1000);
    const auto beforeCenter = map->center();
    const auto beforeY = diagFlick->property("contentY").toReal();
    const QPoint start(130, 580), end(130, 200);
    auto sequence = QTest::touchEvent(window, drawerTouch);
    sequence.press(0, start, window).commit();
    for (int step = 1; step <= 12; ++step) {
        QTest::qWait(20);
        sequence.move(0, start + (end - start) * step / 12, window).commit();
    }
    sequence.release(0, end, window).commit();
    QTest::qWait(500);
    QTRY_VERIFY(diagFlick->property("contentY").toReal() > beforeY);
    QCOMPARE(map->center(), beforeCenter);
    for (int swipe = 0; swipe < 8; ++swipe) {
        const auto pos = diagFlick->mapFromScene(sceneCenter(diagManage));
        if (diagFlick->contains(pos))
            break;
        auto more = QTest::touchEvent(window, drawerTouch);
        more.press(0, start, window).commit();
        for (int step = 1; step <= 12; ++step) {
            QTest::qWait(20);
            more.move(0, start + (end - start) * step / 12, window).commit();
        }
        more.release(0, end, window).commit();
        QTest::qWait(500);
    }
    QTRY_VERIFY(!diagFlick->property("moving").toBool());
    QTRY_VERIFY(diagFlick->contains(diagFlick->mapFromScene(sceneCenter(diagManage))));
    saveScreenshot(window, QStringLiteral("phone-drawer-profile-list-bottom.png"));
    const auto scrolledManagePoint = sceneCenter(diagManage);
    QVERIFY(QRect(QPoint(), window->size()).contains(scrolledManagePoint));
    QTest::touchEvent(window, drawerTouch).press(0, scrolledManagePoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, scrolledManagePoint, window);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    auto *firstManagePage = sceneItem(window->contentItem(), QStringLiteral("profilesPage"));
    QTRY_VERIFY(firstManagePage && firstManagePage->isVisible());
    QVERIFY(QMetaObject::invokeMethod(firstManagePage, "closeRequested"));
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QTest::touchEvent(window, drawerTouch).press(0, switchPoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, switchPoint, window);
    QTRY_VERIFY(drawer->property("choosingProfile").toBool());
    QTest::qWait(500);
    diagFlick->setProperty("contentY", diagFlick->property("originY"));
    QTest::qWait(300);
    customCarEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-") + customCar);
    customTruckEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-") + customTruck);
    QVERIFY(customCarEntry && customTruckEntry);
    QCOMPARE(customCarEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Car"));
    QCOMPARE(customTruckEntry->property("profileSubtitle").toString(), QStringLiteral("User profile"));
    auto *carEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-car"));
    QTRY_VERIFY(carEntry && carEntry->isVisible());
    QTRY_VERIFY(diagFlick->contains(diagFlick->mapFromScene(sceneCenter(carEntry))));
    QTRY_COMPARE(carEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Car"));
    auto *defaultEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-default"));
    QVERIFY(defaultEntry);
    QCOMPARE(defaultEntry->property("profileSubtitle").toString(), QStringLiteral("OsmAnd profile"));
    auto *walkingEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-pedestrian"));
    QVERIFY(walkingEntry);
    QCOMPARE(walkingEntry->property("profileSubtitle").toString(), QStringLiteral("Type: On foot"));
    auto *boatEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-boat"));
    QVERIFY(boatEntry);
    QCOMPARE(boatEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Boat"));
    auto *mopedEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-moped"));
    auto *trainEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-train"));
    QVERIFY(mopedEntry && trainEntry);
    QCOMPARE(mopedEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Moped"));
    QCOMPARE(trainEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Train"));
    auto *skiEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-ski"));
    auto *horseEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-horse"));
    QVERIFY(skiEntry && horseEntry);
    QCOMPARE(skiEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Ski"));
    QCOMPARE(horseEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Horseback riding"));
    auto *truckEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-truck"));
    auto *motorcycleEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-motorcycle"));
    QVERIFY(truckEntry && motorcycleEntry);
    QCOMPARE(truckEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Truck"));
    QCOMPARE(motorcycleEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Motorcycle"));
    auto *aircraftEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-aircraft"));
    QVERIFY(aircraftEntry);
    QCOMPARE(aircraftEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Straight line"));
    QVERIFY(!carEntry->property("profileIconSource").toUrl().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-drawer-profile-switch.png"));
    const auto carPoint = sceneCenter(carEntry);
    QTest::touchEvent(window, drawerTouch).press(0, carPoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, carPoint, window);
    QTRY_COMPARE(profiles.active(), QStringLiteral("car"));
    QTRY_VERIFY(!drawer->property("choosingProfile").toBool());
    QVERIFY(drawer->property("opened").toBool());
    QTRY_COMPARE(drawerName->property("text").toString(), profileLabel());
    QTRY_COMPARE(switchAccessible->text(QAccessible::Name), profileLabel());
    QTRY_COMPARE(drawerIcon->property("source").toString(), profileIcon());
    QCOMPARE(profileColor(), carColor);
    QTRY_COMPARE(drawerIcon->property("color").value<QColor>(), profileColor());
    QTRY_COMPARE(headerTint->property("color").value<QColor>(), carColor);
    saveScreenshot(window, QStringLiteral("phone-drawer-profile-car-tint.png"));
    QTRY_COMPARE(drawerSubtitle->property("text").toString(), QStringLiteral("Type: Car"));
    profiles.setActive(QStringLiteral("import_derived"));
    QTRY_COMPARE(drawerSubtitle->property("text").toString(), QStringLiteral("Type: Truck"));
    QCOMPARE(profiles.routingProfile(), QStringLiteral("car"));
    saveScreenshot(window, QStringLiteral("phone-drawer-profile-derived-header.png"));
    profiles.setActive(QStringLiteral("import_missing"));
    QTRY_COMPARE(drawerSubtitle->property("text").toString(), QStringLiteral("User profile"));
    QVERIFY(drawerSubtitle->isVisible());
    saveScreenshot(window, QStringLiteral("phone-drawer-profile-fallback-header.png"));
    // Theme captures exercise only the drawer; the ordinary case continues
    // through the independent desktop and Configure map interactions below.
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_DRAWER_ONLY"))
        return;
    profiles.setActive(QStringLiteral("pedestrian"));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(!drawer->property("choosingProfile").toBool());
    const auto configurePoint = sceneCenter(configureProfile);
    QCOMPARE(layers->property("depth").toInt(), 1);
    QTest::touchEvent(window, drawerTouch).press(0, configurePoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, configurePoint, window);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    auto *profilePage = sceneItem(window->contentItem(), QStringLiteral("profilesPage"));
    QVERIFY(profilePage && profilePage->isVisible());
    QVERIFY(QMetaObject::invokeMethod(profilePage, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    QVERIFY(map->isVisible());
    window->resize(1200, 720);
    QTRY_VERIFY(drawer->property("isMenu").toBool());
    QVERIFY(!configureProfile->isVisible());
    QTRY_COMPARE(drawerIcon->width(), 40.0);
    QCOMPARE(drawerIcon->height(), 40.0);
    QVERIFY(!drawerIconBacking->isVisible());
    auto *iconField = drawerIcon->parentItem();
    QVERIFY(iconField);
    QCOMPARE(iconField->width(), 40.0);
    QCOMPARE(iconField->height(), 40.0);
    QCOMPARE(iconField->mapToScene(iconField->boundingRect().center()),
             drawerIcon->mapToScene(drawerIcon->boundingRect().center()));
    auto *desktopAction = window->findChild<QObject *>(QStringLiteral("desktopProfileAction"));
    QVERIFY(desktopAction);
    QQuickItem *menuHandle = nullptr;
    QTRY_VERIFY((menuHandle = desktopDrawerHandle(window, drawer)));
    const auto desktopHandlePoint = sceneCenter(menuHandle);
    QTest::touchEvent(window, drawerTouch).press(0, desktopHandlePoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, desktopHandlePoint, window);
    auto *toolbarMenu = menuHandle->property("menu").value<QObject *>();
    QVERIFY(toolbarMenu);
    QTRY_VERIFY(toolbarMenu->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("desktop-toolbar-menu.png"));
    QQuickItem *switchItem = nullptr;
    QTRY_VERIFY((switchItem = desktopDrawerAction(window, desktopAction)));
    const auto desktopSwitchPoint = sceneCenter(switchItem);
    QTest::touchEvent(window, drawerTouch).press(0, desktopSwitchPoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, desktopSwitchPoint, window);
    auto *desktopMenu = window->findChild<QObject *>(QStringLiteral("desktopProfileMenu"));
    QVERIFY(desktopMenu);
    QTRY_VERIFY(desktopMenu->property("opened").toBool());
    auto *desktopCar = sceneItem(window->contentItem(), QStringLiteral("desktopProfile-car"));
    QTRY_VERIFY(desktopCar && desktopCar->isVisible());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(desktopCar));
    QTRY_COMPARE(profiles.active(), QStringLiteral("car"));
    QTRY_VERIFY(!desktopMenu->property("opened").toBool());
    QVERIFY(desktopAction->property("text").toString().contains(profileLabel()));
    saveScreenshot(window, QStringLiteral("desktop-drawer-profile-selected.png"));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(menuHandle));
    QTRY_VERIFY(toolbarMenu->property("opened").toBool());
    QTRY_VERIFY((switchItem = desktopDrawerAction(window, desktopAction)));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(switchItem));
    QTRY_VERIFY(desktopMenu->property("opened").toBool());
    desktopCar = sceneItem(window->contentItem(), QStringLiteral("desktopProfile-car"));
    QTRY_VERIFY(desktopCar && desktopCar->isVisible());
    QVERIFY(desktopCar->property("checked").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!desktopMenu->property("opened").toBool());
    QCOMPARE(profiles.active(), QStringLiteral("car"));
    profiles.setActive(QStringLiteral("pedestrian"));
    window->resize(390, 720);
    QTRY_VERIFY(!drawer->property("isMenu").toBool());
    auto *compactSearch = sceneItem(window->contentItem(), QStringLiteral("compactAction-searchAction"));
    QTRY_VERIFY(compactSearch && compactSearch->isVisible());
    auto *searchIcon = compactSearch->property("contentItem").value<QQuickItem *>();
    QVERIFY(searchIcon);
    const auto originalPalette = map->palette();
    for (const auto &entry : {qMakePair(MapView::Day, QStringLiteral("drawer-search-light.svg")),
                              qMakePair(MapView::Night, QStringLiteral("drawer-search-dark.svg"))}) {
        map->setPalette(entry.first);
        const auto url = QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/") + entry.second);
        QTRY_COMPARE(searchIcon->property("source").toUrl(), url);
        QVERIFY(QFile::exists(QStringLiteral(":/qt/qml/Osmlin/") + entry.second));
    }
    map->setPalette(originalPalette);
    auto *compactConfigure = sceneItem(window->contentItem(), QStringLiteral("compactConfigureMap"));
    QVERIFY(compactConfigure && compactConfigure->isVisible());
    auto *compactTouch = QTest::createTouchDevice();
    const auto compactPoint = sceneCenter(compactConfigure);
    QTest::touchEvent(window, compactTouch).press(0, compactPoint, window);
    QTest::touchEvent(window, compactTouch).release(0, compactPoint, window);
    auto *compactConfigPage = sceneItem(window->contentItem(), QStringLiteral("configureMapPage"));
    QTRY_VERIFY(compactConfigPage && compactConfigPage->isVisible());
    waitForLayers(window);
    auto *configScroll = compactConfigPage->property("flickable").value<QQuickItem *>();
    QVERIFY(configScroll);
    QTest::qWait(300);
    saveScreenshot(window, QStringLiteral("phone-configure-map-initial.png"));
    const auto configStartY = configScroll->property("contentY").toReal();
    const auto configStart = configScroll->mapToScene(QPointF(configScroll->width() * 0.6,
                                                               configScroll->height() * 0.8)).toPoint();
    const auto configEnd = configScroll->mapToScene(QPointF(configScroll->width() * 0.6,
                                                             configScroll->height() * 0.3)).toPoint();
    const auto scrollConfiguration = [&](QPoint end) {
        QTest::touchEvent(window, compactTouch).press(0, configStart, window);
        QTest::qWait(50);
        QTest::touchEvent(window, compactTouch).move(0, (configStart + end) / 2, window);
        QTest::qWait(50);
        QTest::touchEvent(window, compactTouch).move(0, end, window);
        QTest::qWait(50);
        QTest::touchEvent(window, compactTouch).release(0, end, window);
        QTRY_VERIFY(!configScroll->property("moving").toBool());
    };
    scrollConfiguration(configEnd);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(configScroll->property("contentY").toReal() > configStartY + 30);
    saveScreenshot(window, QStringLiteral("phone-configure-map-touch-scrolled.png"));
    auto *poiLabels = sceneItem(window->contentItem(), QStringLiteral("showPoiLabels"));
    QTRY_VERIFY(poiLabels && poiLabels->isVisible());
    auto *poiIndicator = poiLabels->property("indicator").value<QQuickItem *>();
    QVERIFY(poiIndicator);
    const auto indicatorEnd = poiIndicator->mapToItem(configScroll, QPointF(poiIndicator->width(), 0));
    const auto indicatorStart = poiIndicator->mapToItem(configScroll, QPointF());
    if (QGuiApplication::layoutDirection() == Qt::RightToLeft)
        QVERIFY(indicatorStart.x() >= 16);
    else
        QVERIFY(indicatorEnd.x() <= configScroll->width() - 16);
    const bool labelsWereShown = map->showPoiLabels();
    const auto poiPoint = sceneCenter(poiIndicator);
    QTest::touchEvent(window, compactTouch).press(0, poiPoint, window);
    QTest::touchEvent(window, compactTouch).release(0, poiPoint, window);
    QTRY_COMPARE(map->showPoiLabels(), !labelsWereShown);
    map->setShowPoiLabels(labelsWereShown);
    const auto transportOption = QStringLiteral("transportStops");
    const auto transportIndicator = [&]() -> QQuickItem * {
        auto *row = sceneItem(window->contentItem(), transportOption);
        if (!row || !row->isVisible() || !row->isEnabled())
            return nullptr;
        auto *indicator = row->property("indicator").value<QQuickItem *>();
        if (!indicator || !configScroll->contains(indicator->mapToItem(
                              configScroll, indicator->boundingRect().center())))
            return nullptr;
        return indicator;
    };
    for (int attempt = 0; attempt < 4 && !transportIndicator(); ++attempt) {
        scrollConfiguration((configStart + configEnd) / 2);
        QVERIFY(!QTest::currentTestFailed());
    }
    QTRY_VERIFY(transportIndicator());
    const bool stopsWereShown = map->renderOptions().contains(transportOption);
    saveScreenshot(window, QStringLiteral("phone-configure-map-transport-stops-before.png"));
    const auto tapStops = [&] {
        const auto point = sceneCenter(transportIndicator());
        QTest::touchEvent(window, compactTouch).press(0, point, window);
        QTest::touchEvent(window, compactTouch).release(0, point, window);
    };
    tapStops();
    QTRY_COMPARE(map->renderOptions().contains(transportOption), !stopsWereShown);
    saveScreenshot(window, QStringLiteral("phone-configure-map-transport-stops-after.png"));
    QTRY_VERIFY(transportIndicator());
    tapStops();
    QTRY_COMPARE(map->renderOptions().contains(transportOption), stopsWereShown);
    for (int attempt = 0; attempt < 12 && !configScroll->property("atYEnd").toBool(); ++attempt) {
        scrollConfiguration(configEnd);
        QVERIFY(!QTest::currentTestFailed());
    }
    QVERIFY(configScroll->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-configure-map-bottom.png"));
    QVERIFY(QMetaObject::invokeMethod(compactConfigPage, "closeRequested"));
    waitForLayers(window);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.16, 56.93}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *compactRoute = sceneItem(window->contentItem(), QStringLiteral("compactAction-routeAction"));
    QVERIFY(compactRoute && compactRoute->isVisible() && compactRoute->isEnabled());
    QVERIFY(compactRoute->width() >= 48 && compactRoute->height() >= 48);
    auto *routeAccessible = QAccessible::queryAccessibleInterface(compactRoute);
    QVERIFY(routeAccessible);
    QCOMPARE(routeAccessible->text(QAccessible::Name), QStringLiteral("Directions"));
    const auto previousPalette = map->palette();
    for (const auto palette : {MapView::Day, MapView::Night}) {
        map->setPalette(palette);
        QTRY_COMPARE(map->nightColors(), palette == MapView::Night);
        QTRY_VERIFY(compactRoute->isVisible() && compactRoute->isEnabled());
        const auto routePoint = sceneCenter(compactRoute);
        QTest::touchEvent(window, compactTouch).press(0, routePoint, window);
        QTest::touchEvent(window, compactTouch).release(0, routePoint, window);
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routePanel"))->isVisible());
        QVERIFY(!sceneItem(window->contentItem(), QStringLiteral("compactMapActions"))->isVisible());
        map->routePlanner()->clear();
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("compactMapActions"))->isVisible());
    }
    map->setPalette(previousPalette);
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QTRY_VERIFY(configureProfile->isVisible());
    const auto secondPoint = sceneCenter(configureProfile);
    QTest::touchEvent(window, drawerTouch).press(0, secondPoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, secondPoint, window);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("profileStartupMobile") && item("profileStartupMobile")->isVisible());
    waitForLayers(window);
    window->grabWindow();
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(item("profileStartupMobile"));
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *startupSheet = window->findChild<QObject *>(QStringLiteral("profileStartupSheet"));
    QVERIFY(startupSheet);
    QTRY_VERIFY(startupSheet->property("opened").toBool());
    auto *choices = qvariant_cast<QQuickItem *>(startupSheet->property("contentItem"));
    auto *lastUsed = sceneItem(choices, QStringLiteral("profileStartupLastUsed"));
    QVERIFY(lastUsed);
    auto *startupCar = sceneItem(choices, QStringLiteral("profileStartupChoice-car"));
    QVERIFY(startupCar);
    QVERIFY(!lastUsed->property("checked").toBool());
    const auto oldStartup = profiles.startup();
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!startupSheet->property("opened").toBool());
    QCOMPARE(profiles.startup(), oldStartup);
    QVERIFY(!profiles.rememberLast());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(startupSheet->property("opened").toBool());
    startupCar = sceneItem(choices, QStringLiteral("profileStartupChoice-car"));
    QVERIFY(startupCar);
    const auto carPosition = sceneCenter(startupCar);
    QTest::touchEvent(window, touch).press(0, carPosition, window);
    QTest::touchEvent(window, touch).release(0, carPosition, window);
    QTRY_VERIFY(!startupSheet->property("opened").toBool());
    QCOMPARE(profiles.startup(), QStringLiteral("car"));
    QVERIFY(!profiles.rememberLast());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(startupSheet->property("opened").toBool());
    lastUsed = sceneItem(choices, QStringLiteral("profileStartupLastUsed"));
    QVERIFY(lastUsed);
    startupCar = sceneItem(choices, QStringLiteral("profileStartupChoice-car"));
    QVERIFY(startupCar->property("checked").toBool());
    const auto lastUsedPosition = sceneCenter(lastUsed);
    QTest::touchEvent(window, touch).press(0, lastUsedPosition, window);
    QTest::touchEvent(window, touch).release(0, lastUsedPosition, window);
    QTRY_VERIFY(profiles.rememberLast());
    QCOMPARE(profiles.startup(), QStringLiteral("car"));
    QTRY_VERIFY(!startupSheet->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-profiles.png"));

    const auto tap = [window, touch, &item](const char *name) {
        QTRY_VERIFY(item(name) && item(name)->isVisible());
        QVERIFY(!window->grabWindow().isNull());
        auto *control = item(name);
        QVERIFY(control && control->isVisible());
        const auto center = sceneCenter(control);
        QVERIFY(QRect(QPoint(), window->size()).contains(center));
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    tap("configureMapWidgets");
    waitForLayers(window);
    QTRY_VERIFY(item("editWidgetPanelOrder") && item("editWidgetPanelOrder")->isVisible());
    auto *pageViewport = qobject_cast<QQuickItem *>(
        item("widgetsPage")->property("flickable").value<QObject *>());
    QVERIFY(pageViewport);
    QVERIFY(pageViewport->contains(pageViewport->mapFromScene(sceneCenter(item("editWidgetPanelOrder")))));
    tap("editWidgetPanelOrder");
    QTRY_VERIFY(item("editWidgetPanelOrder")->property("checked").toBool());
    QTRY_VERIFY(item("panelMoveUp-battery") && item("panelMoveUp-battery")->isVisible());
    tap("widgetPanelTab-left");
    QTRY_VERIFY(item("widgetPanelTab-left")->property("checked").toBool());
    QTRY_VERIFY(!item("panelMoveUp-battery")->isVisible());
    tap("widgetPanelTab-right");
    QTRY_VERIFY(item("panelMoveUp-battery")->isVisible());
    auto *widgetScroll = qobject_cast<QQuickItem *>(
        item("widgetsPage")->property("flickable").value<QObject *>());
    QVERIFY(widgetScroll);
    auto *widgetContent = widgetScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(widgetContent);
    const auto origin = widgetScroll->property("originY").toReal();
    const auto overflow = qMax(0.0, widgetScroll->property("contentHeight").toReal() - widgetScroll->height());
    const auto targetY = item("panelMoveUp-battery")->mapToItem(widgetContent,
        QPointF(0, item("panelMoveUp-battery")->height() / 2)).y();
    QVERIFY(widgetScroll->setProperty("contentY",
        qBound(origin, targetY - widgetScroll->height() / 2, origin + overflow)));
    tap("panelMoveUp-battery");
    const auto panelIds = [](const ApplicationProfiles &source, const QString &layout) {
        QStringList ids;
        for (const auto &entry : source.widgetsForLayout(layout)) {
            const auto widget = entry.toMap();
            if (widget.value(QStringLiteral("placement")) == QLatin1String("right"))
                ids.append(widget.value(QStringLiteral("id")).toString());
        }
        return ids;
    };
    const auto portrait = panelIds(profiles, QStringLiteral("portrait"));
    QVERIFY(portrait.indexOf(QStringLiteral("battery")) < portrait.indexOf(QStringLiteral("plain_time")));
    saveScreenshot(window, QStringLiteral("phone-widget-panel-order.png"));
    const auto landscape = panelIds(profiles, QStringLiteral("landscape"));
    QVERIFY(landscape.indexOf(QStringLiteral("battery")) > landscape.indexOf(QStringLiteral("plain_time")));
    QVERIFY(!profiles.moveWidgetInPanel(QStringLiteral("battery"), -1, QStringLiteral("bad")));
    QVERIFY(!profiles.moveWidgetInPanel(QStringLiteral("missing"), -1, QStringLiteral("portrait")));
    settings.sync();
    QSettings reopenedSettings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles orderedReopened(reopenedSettings);
    orderedReopened.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(panelIds(orderedReopened, QStringLiteral("portrait")), portrait);
    QCOMPARE(panelIds(orderedReopened, QStringLiteral("landscape")), landscape);
    orderedReopened.setActive(QStringLiteral("car"));
    QCOMPARE(panelIds(orderedReopened, QStringLiteral("portrait")), landscape);
    orderedReopened.setActive(QStringLiteral("pedestrian"));
    QVERIFY(profiles.moveWidgetInPanel(QStringLiteral("battery"), -1, QStringLiteral("landscape")));
    QCOMPARE(panelIds(profiles, QStringLiteral("portrait")), portrait);
    QCOMPARE(panelIds(profiles, QStringLiteral("landscape")), portrait);
    QVERIFY(profiles.setWidgetPlacement(QStringLiteral("battery"), QStringLiteral("left")));
    QVERIFY(!profiles.moveWidgetInPanel(QStringLiteral("battery"), -1, QStringLiteral("portrait")));
    QVERIFY(profiles.setWidgetPlacement(QStringLiteral("battery"), QStringLiteral("right")));
    QVERIFY(widgetScroll->setProperty("contentY", origin));
    tap("editWidgetPanelOrder");
    QTRY_VERIFY(item("showWidget-trip_recording_time"));
    QTRY_VERIFY(item("showWidget-monitoring"));
    QVERIFY(!item("showWidget-trip_recording_time")->isEnabled());
    QVERIFY(item("showWidget-trip_recording_time")->property("checked").toBool());
    QVERIFY(!item("showWidget-monitoring")->isEnabled());
    QVERIFY(!item("showWidget-monitoring")->property("checked").toBool());
    for (const auto *name : {"showWidget-trip_recording_time", "showWidget-monitoring"}) {
        auto *control = item(name);
        const bool checked = control->property("checked").toBool();
        revealControl(control);
        QTRY_VERIFY(control->isVisible());
        const auto center = sceneCenter(control);
        QVERIFY(widgetScroll->contains(widgetScroll->mapFromScene(center)));
        QVERIFY(QRect(QPoint(), window->size()).contains(center));
        QVERIFY(!control->isEnabled());
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
        QTest::qWait(100);
        QCOMPARE(control->property("checked").toBool(), checked);
        QVERIFY(!control->isEnabled());
    }
    QVERIFY(widgetScroll->setProperty("contentY", origin));
    for (int swipe = 0; swipe < 15; ++swipe) {
        saveScreenshot(window, QStringLiteral("phone-disabled-widget-%1.png").arg(swipe, 2, 10, QLatin1Char('0')));
        const auto before = widgetScroll->property("contentY").toReal();
        const auto start = widgetScroll->mapToScene(QPointF(widgetScroll->width() * 0.7, widgetScroll->height() * 0.8)).toPoint();
        const auto end = widgetScroll->mapToScene(QPointF(widgetScroll->width() * 0.7, widgetScroll->height() * 0.25)).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, end, window);
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(500);
        if (qAbs(widgetScroll->property("contentY").toReal() - before) < 1)
            break;
    }
    saveScreenshot(window, QStringLiteral("phone-disabled-widget-bottom.png"));
    QVERIFY(widgetScroll->property("atYEnd").toBool());
    QVERIFY(widgetScroll->setProperty("contentY", origin));
    QTRY_VERIFY(item("showWidget-followingTurn") && item("showWidget-followingTurn")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(item("showWidget-streetName") && !item("showWidget-streetName")->property("checked").toBool());
    tap("showWidget-streetName");
    QTRY_VERIFY(item("showWidget-streetName")
                && item("showWidget-streetName")->property("checked").toBool());
    ApplicationProfiles streetReopened(settings);
    const auto streetNameEnabled = [](const ApplicationProfiles &source) {
        for (const auto &widget : source.widgets()) {
            const auto entry = widget.toMap();
            if (entry.value(QStringLiteral("id")) == QStringLiteral("streetName"))
                return entry.value(QStringLiteral("enabled")).toBool();
        }
        return false;
    };
    QVERIFY(streetNameEnabled(streetReopened));
    QVERIFY(!profiles.moveWidget(QStringLiteral("nextTurn"), -1));
    QVERIFY(!profiles.moveWidget(QStringLiteral("lanes"), 1));
    QVERIFY(!profiles.setWidgetVisible(QStringLiteral("unknown"), false));
    const auto orderKey = QStringLiteral("widgets/pedestrian/order");
    settings.setValue(orderKey, QStringList{QStringLiteral("nextTurn"),
        QStringLiteral("future_plugin_widget"), QStringLiteral("followingTurn")});
    waitForLayers(window);
    tap("showWidget-followingTurn");
    QTRY_VERIFY(item("showWidget-followingTurn")
                && !item("showWidget-followingTurn")->property("checked").toBool());
    tap("moveWidgetUp-followingTurn");
    QTRY_COMPARE(profiles.widgets().first().toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("followingTurn"));
    QCOMPARE(settings.value(orderKey).toStringList().at(1), QStringLiteral("future_plugin_widget"));
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.widgets(), profiles.widgets());
    reopened.setActive(QStringLiteral("car"));
    QVERIFY(!streetNameEnabled(reopened));
    QCOMPARE(reopened.widgets().first().toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("nextTurn"));
    saveScreenshot(window, QStringLiteral("phone-widgets.png"));
    auto *resetAction = window->findChild<QObject *>(QStringLiteral("resetMapWidgets"));
    auto *resetDialog = window->findChild<QObject *>(QStringLiteral("resetWidgetsConfirmation"));
    QVERIFY(resetAction && resetDialog);
    const auto editedWidgets = profiles.widgets();
    const auto carWidgets = reopened.widgets();
    QQuickItem *resetEntry = nullptr;
    const auto findReset = [&](auto &&self, QQuickItem *parent) -> QQuickItem * {
        if (parent->isVisible() && parent->isEnabled()
            && parent->property("text").toString() == resetAction->property("text").toString()
            && parent->width() > 0 && parent->height() > 0)
            return parent;
        for (auto *child : parent->childItems())
            if (auto *found = self(self, child))
                return found;
        return nullptr;
    };
    QTRY_VERIFY((resetEntry = findReset(findReset, window->contentItem())));
    const auto resetCenter = sceneCenter(resetEntry);
    QVERIFY(QRect(QPoint(), window->size()).contains(resetCenter));
    QTest::touchEvent(window, touch).press(0, resetCenter, window);
    QTest::touchEvent(window, touch).release(0, resetCenter, window);
    QTRY_VERIFY(resetDialog->property("visible").toBool());
    saveScreenshot(window, QStringLiteral("phone-widget-reset-confirmation.png"));
    tap("cancelWidgetReset");
    QTRY_VERIFY(!resetDialog->property("visible").toBool());
    QCOMPARE(profiles.widgets(), editedWidgets);
    ApplicationProfiles cancelledReopened(settings);
    cancelledReopened.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(cancelledReopened.widgets(), editedWidgets);

    QVERIFY(QMetaObject::invokeMethod(resetAction, "trigger"));
    QTRY_VERIFY(resetDialog->property("visible").toBool());
    profiles.setActive(QStringLiteral("car"));
    QTRY_VERIFY(!resetDialog->property("visible").toBool());
    QCOMPARE(profiles.widgets(), carWidgets);
    profiles.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(profiles.widgets(), editedWidgets);

    QVERIFY(QMetaObject::invokeMethod(resetAction, "trigger"));
    QTRY_VERIFY(resetDialog->property("visible").toBool());
    tap("confirmWidgetReset");
    QTRY_VERIFY(!resetDialog->property("visible").toBool());
    QTRY_VERIFY(!streetNameEnabled(profiles));
    QCOMPARE(profiles.widgets().first().toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("nextTurn"));
    ApplicationProfiles resetReopened(settings);
    resetReopened.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(resetReopened.widgets(), profiles.widgets());
    resetReopened.setActive(QStringLiteral("car"));
    QCOMPARE(resetReopened.widgets(), carWidgets);

    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    waitForLayers(window);

    auto *page = item("profilesPage");
    QVERIFY(page && QMetaObject::invokeMethod(page, "closeRequested"));
    waitForLayers(window);
    profiles.setActive(QStringLiteral("car"));
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, home, 16);
    QVERIFY(map->mapsLoading());
    const QVariant shortcut(QStringLiteral("navigate_to_home"));
    QVERIFY(QMetaObject::invokeMethod(window, "launchShortcut", Q_ARG(QVariant, shortcut)));
    QCOMPARE(window->property("pendingShortcut").toString(), shortcut.toString());
    QTRY_VERIFY(!map->mapsLoading());
    auto *planner = map->routePlanner();
    QCOMPARE(planner->state(), RoutePlanner::PickStart);
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QVERIFY(QLineF(planner->points().last(), home).length() < 0.001);
    QVERIFY(window->property("pendingShortcut").toString().isEmpty());
}

void MapViewTest::opensDashboardFromDrawerWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(dashboard && drawer && QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    const auto findDashboard = [dashboard](auto &&find, QQuickItem *parent) -> QQuickItem * {
        if (parent->property("tAction").value<QObject *>() == dashboard
            && parent->property("pressed").isValid() && parent->isVisible())
            return parent;
        for (auto *child : parent->childItems()) {
            if (auto *match = find(find, child))
                return match;
        }
        return nullptr;
    };
    QTRY_VERIFY(findDashboard(findDashboard, content));
    auto *entry = findDashboard(findDashboard, content);
    revealControl(entry);
    saveScreenshot(window, QStringLiteral("phone-drawer-dashboard-icon.png"));
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(entry);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("dashboardPage"))
                && sceneItem(window->contentItem(), QStringLiteral("dashboardPage"))->isVisible());
}

void MapViewTest::opensDashboardAndMyPlacesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    auto options = profiles.dashboardOptions();
    QCOMPARE(options.value(QStringLiteral("historyRows")).toInt(), 5);
    QVERIFY(options.value(QStringLiteral("favorites")).toBool());
    auto invalidOptions = options;
    invalidOptions.insert(QStringLiteral("historyRows"), 11);
    invalidOptions.insert(QStringLiteral("favorites"), false);
    QVERIFY(!profiles.setDashboardOptions(invalidOptions));
    QCOMPARE(profiles.dashboardOptions(), options);
    options.insert(QStringLiteral("historyRows"), 2);
    options.insert(QStringLiteral("favorites"), false);
    QVERIFY(profiles.setDashboardOptions(options));
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.dashboardOptions(), options);
    options.insert(QStringLiteral("historyRows"), 5);
    options.insert(QStringLiteral("favorites"), true);
    QVERIFY(profiles.setDashboardOptions(options));
    profiles.setMyPlacesTab(1);
    profiles.setMyPlacesTab(-1);
    QCOMPARE(profiles.myPlacesTab(), 1);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const QPointF location(24.159547, 56.92607);
    QVERIFY(favorites.add(QStringLiteral("Farther"), {}, QPointF(25, 57)));
    QVERIFY(favorites.add(QStringLiteral("Nearby"), {}, location));
    QCOMPARE(favorites.nearby(location, 1).first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Nearby"));
    QVERIFY(favorites.nearby(location, 0).isEmpty());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QVERIFY(history.record(QStringLiteral("Riga"), QStringLiteral("Latvia"), location));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QVERIFY(QMetaObject::invokeMethod(window, "launchShortcut",
                                     Q_ARG(QVariant, QVariant(QStringLiteral("my_places")))));
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
    waitForLayers(window);
    window->grabWindow();
    tap(item("myPlacesFavoritesTab"));
    QTRY_COMPARE(profiles.myPlacesTab(), 0);
    QTRY_VERIFY(item("favoriteEntry") && item("favoriteEntry")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-my-places.png"));
    QVERIFY(QMetaObject::invokeMethod(item("myPlacesPage"), "closeRequested"));
    waitForLayers(window);
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(dashboard && QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardHistoryEntry") && item("dashboardHistoryEntry")->isVisible());
    for (const auto &[name, expected] : {
             std::pair{"dashboardAllHistory", "Show all history"},
             std::pair{"dashboardAllFavorites", "Show all favorites"}}) {
        auto *control = item(name);
        QVERIFY(control);
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(expected));
    }
    waitForLayers(window);
    QTRY_VERIFY(item("useDashboard") && item("useDashboard")->isVisible());
    tap(item("useDashboard"));
    QTRY_COMPARE(profiles.dashboardEntry(), QStringLiteral("dashboard"));
    QTRY_VERIFY(!item("useDashboard") || !item("useDashboard")->isVisible());
    QCOMPARE(reopened.dashboardEntry(), QStringLiteral("dashboard"));
    QVERIFY(QMetaObject::invokeMethod(item("dashboardPage"), "closeRequested"));
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardPage") && item("dashboardPage")->isVisible());
    waitForLayers(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    const QPointF stop(24.165, 56.928);
    const QPointF destination(24.17, 56.93);
    QVERIFY(planner->beginThrough({location, stop, destination}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QTRY_VERIFY(item("dashboardDestination") && item("dashboardDestination")->isVisible());
    auto *destinationDirections = item("dashboardDestinationDirections");
    QVERIFY(destinationDirections);
    auto *directionsAccessible = QAccessible::queryAccessibleInterface(destinationDirections);
    QVERIFY(directionsAccessible);
    QCOMPARE(directionsAccessible->text(QAccessible::Name),
             QStringLiteral("Directions to Destination"));
    auto *collapsedActions = item("dashboardWaypointActions-1");
    QVERIFY(collapsedActions && collapsedActions->isVisible());
    auto *collapsedAccessible = QAccessible::queryAccessibleInterface(collapsedActions);
    QVERIFY(collapsedAccessible);
    QCOMPARE(collapsedAccessible->text(QAccessible::Name), QStringLiteral("Remove Destination"));
    QVERIFY(!item("dashboardWaypoint-0"));
    tap(item("dashboardShowWaypoints"));
    QTRY_VERIFY(item("dashboardWaypoint-0") && item("dashboardWaypoint-0")->isVisible());
    QTRY_VERIFY(sceneCenter(item("dashboardWaypoint-0")).y()
                < sceneCenter(item("dashboardDestination")).y());
    tap(item("dashboardWaypoint-0"));
    QTRY_COMPARE(item("placeName")->property("text").toString(), QStringLiteral("Stop 1"));
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardEditWaypoints") && item("dashboardEditWaypoints")->isVisible());
    waitForLayers(window);
    tap(item("dashboardEditWaypoints"));
    QTRY_VERIFY(item("routeStopsPage") && item("routeStopsPage")->isVisible());
    QCOMPARE(planner->stops(), QList<QPointF>{stop});
    auto *closeStops = item("routeStopsPage")->findChild<QObject *>(QStringLiteral("closeRouteStops"));
    QVERIFY(closeStops && QMetaObject::invokeMethod(closeStops, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(!item("routeStopsPage") || !item("routeStopsPage")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("dashboardShowWaypoints") && item("dashboardShowWaypoints")->isVisible());
    if (!item("dashboardWaypoint-0") || !item("dashboardWaypoint-0")->isVisible())
        tap(item("dashboardShowWaypoints"));
    QTRY_VERIFY(item("dashboardWaypoint-0") && item("dashboardWaypoint-0")->isVisible());
    QTRY_VERIFY(item("dashboardWaypointActions-1") && item("dashboardWaypointActions-1")->isVisible());
    auto *waypointAccessible = QAccessible::queryAccessibleInterface(item("dashboardWaypointActions-1"));
    QVERIFY(waypointAccessible);
    QCOMPARE(waypointAccessible->text(QAccessible::Name), QStringLiteral("Actions for Destination"));
    tap(item("dashboardWaypointActions-1"));
    QTRY_VERIFY(item("dashboardVisitBefore-1") && item("dashboardVisitBefore-1")->isVisible());
    tap(item("dashboardVisitBefore-1"));
    QTRY_COMPARE(planner->stops(), QList<QPointF>{destination});
    QTRY_COMPARE(planner->accessibilityDestination(), QGeoCoordinate(stop.y(), stop.x()));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    tap(item("dashboardWaypointActions-1"));
    QTRY_VERIFY(item("dashboardRemoveWaypoint-1") && item("dashboardRemoveWaypoint-1")->isVisible());
    tap(item("dashboardRemoveWaypoint-1"));
    auto *removal = window->findChild<QObject *>(QStringLiteral("dashboardWaypointRemoval"));
    QVERIFY(removal);
    QTRY_VERIFY(removal->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(removal, "reject"));
    QTRY_VERIFY(!removal->property("visible").toBool());
    QCOMPARE(planner->accessibilityDestination(), QGeoCoordinate(stop.y(), stop.x()));
    tap(item("dashboardWaypointActions-1"));
    QTRY_VERIFY(item("dashboardRemoveWaypoint-1") && item("dashboardRemoveWaypoint-1")->isVisible());
    tap(item("dashboardRemoveWaypoint-1"));
    QTRY_VERIFY(removal->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(removal, "accept"));
    QTRY_VERIFY(!removal->property("visible").toBool());
    QTRY_COMPARE(planner->accessibilityDestination(), QGeoCoordinate(destination.y(), destination.x()));
    QVERIFY(planner->stops().isEmpty());
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    QVERIFY(planner->guiding());
    QTRY_VERIFY(item("dashboardGuidance") && item("dashboardGuidance")->isVisible()
                && item("dashboardGuidance")->property("text").toString() == QStringLiteral("Pause"));
    QVERIFY(!window->grabWindow().isNull());
    tap(item("dashboardGuidance"));
    QTRY_VERIFY(planner->guidancePaused());
    tap(item("dashboardGuidance"));
    QTRY_VERIFY(planner->guiding() && !planner->guidancePaused());
    planner->clear();
    auto *optionsDialog = item("dashboardPage")->findChild<QObject *>(QStringLiteral("dashboardOptions"));
    QVERIFY(optionsDialog);
    QVERIFY(QMetaObject::invokeMethod(item("dashboardConfigure"), "clicked"));
    QTRY_VERIFY(optionsDialog->property("opened").toBool());
    item("dashboardHistoryEnabled")->setProperty("checked", false);
    QVERIFY(QMetaObject::invokeMethod(optionsDialog, "reject"));
    QTRY_VERIFY(!optionsDialog->property("visible").toBool());
    QVERIFY(profiles.dashboardOptions().value(QStringLiteral("history")).toBool());
    QVERIFY(QMetaObject::invokeMethod(item("dashboardConfigure"), "clicked"));
    QTRY_VERIFY(optionsDialog->property("opened").toBool());
    item("dashboardHistoryEnabled")->setProperty("checked", false);
    QVERIFY(QMetaObject::invokeMethod(optionsDialog, "accept"));
    QTRY_VERIFY(!item("dashboardHistory")->isVisible());
    QVERIFY(!profiles.dashboardOptions().value(QStringLiteral("history")).toBool());
    options.insert(QStringLiteral("history"), true);
    QVERIFY(profiles.setDashboardOptions(options));
    QTRY_VERIFY(item("dashboardHistoryEntry")->isVisible());
    tap(item("dashboardAllHistory"));
    QTRY_VERIFY(item("searchHistoryTab") && item("searchHistoryTab")->property("checked").toBool());
    QTRY_VERIFY(item("searchHistoryEntry") && item("searchHistoryEntry")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardHistoryEntry") && item("dashboardHistoryEntry")->isVisible());
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-dashboard.png"));
    tap(item("dashboardHistoryEntry"));
    QTRY_COMPARE(item("placeName")->property("text").toString(), QStringLiteral("Riga"));

    for (const auto *key : {"route", "waypoints", "history", "favorites"})
        options.insert(QString::fromLatin1(key), false);
    QVERIFY(profiles.setDashboardOptions(options));
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardPlugin-osmand.aistracker"));
    waitForLayers(window);
    auto *dashboardPage = item("dashboardPage");
    QCOMPARE(dashboardPage->property("featuredPlugins").toList().size(), 5);
    QVERIFY(!item("dashboardPlugin-skimaps.plugin"));
    auto *recording = item("dashboardPlugin-osmand.monitoring");
    QVERIFY(recording && recording->isVisible());
    QCOMPARE(recording->property("text").toString(), QStringLiteral("Trip recording · Enabled"));
    QVERIFY(!window->grabWindow().isNull());
    tap(recording);
    QTRY_VERIFY(item("pluginsPage") && item("pluginsPage")->isVisible());

    QQmlApplicationEngine restarted;
    const auto previousStart = QDateTime::fromString(QStringLiteral("2026-12-03T08:30:00Z"), Qt::ISODate);
    restarted.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                    {QStringLiteral("profiles"), QVariant::fromValue(&reopened)},
                                    {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                    {QStringLiteral("previousRunStarted"), previousStart},
                                    {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    restarted.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(restarted.rootObjects().size(), 1);
    auto *restartedWindow = qobject_cast<QQuickWindow *>(restarted.rootObjects().constFirst());
    QVERIFY(restartedWindow && QTest::qWaitForWindowActive(restartedWindow));
    const auto restartedItem = [restartedWindow](const char *name) {
        return sceneItem(restartedWindow->contentItem(), QString::fromLatin1(name));
    };
    const auto tapRestarted = [restartedWindow, touch](QQuickItem *control) {
        const auto position = sceneCenter(control);
        QTest::touchEvent(restartedWindow, touch).press(0, position, restartedWindow);
        QTest::touchEvent(restartedWindow, touch).release(0, position, restartedWindow);
    };
    QTRY_VERIFY(restartedItem("dashboardPage"));
    waitForLayers(restartedWindow);
    QTRY_VERIFY(restartedItem("dashboardRunDiagnostics") && restartedItem("dashboardRunDiagnostics")->isVisible());
    tapRestarted(restartedItem("dashboardRunDiagnostics"));
    auto *diagnostics = restartedWindow->findChild<QObject *>(QStringLiteral("dashboardRunDiagnosticsDialog"));
    QVERIFY(diagnostics);
    QTRY_VERIFY(diagnostics->property("opened").toBool());
    QTRY_VERIFY(restartedItem("dashboardRunDiagnosticsText"));
    QVERIFY(restartedItem("dashboardRunDiagnosticsText")->property("text").toString().contains(QStringLiteral("2026")));
    QVERIFY(QMetaObject::invokeMethod(diagnostics, "close"));
    QTRY_VERIFY(!diagnostics->property("visible").toBool());
    tapRestarted(restartedItem("dismissDashboardRunNotice"));
    QTRY_VERIFY(!restartedItem("dashboardRunDiagnostics") || !restartedItem("dashboardRunDiagnostics")->isVisible());

    QSettings menuSettings(directory.filePath(QStringLiteral("menu.ini")), QSettings::IniFormat);
    ApplicationProfiles menuProfiles(menuSettings);
    QQmlApplicationEngine menuEngine;
    menuEngine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                     {QStringLiteral("profiles"), QVariant::fromValue(&menuProfiles)}});
    menuEngine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(menuEngine.rootObjects().size(), 1);
    auto *menuWindow = qobject_cast<QQuickWindow *>(menuEngine.rootObjects().constFirst());
    QVERIFY(menuWindow && QTest::qWaitForWindowActive(menuWindow));
    auto *menuDashboard = menuWindow->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(menuDashboard && QMetaObject::invokeMethod(menuDashboard, "trigger"));
    waitForLayers(menuWindow);
    QQuickItem *useMenu = nullptr;
    QTRY_VERIFY((useMenu = sceneItem(menuWindow->contentItem(), QStringLiteral("useMainMenu")))
                && useMenu->isVisible());
    const auto position = sceneCenter(useMenu);
    QTest::touchEvent(menuWindow, touch).press(0, position, menuWindow);
    QTest::touchEvent(menuWindow, touch).release(0, position, menuWindow);
    QTRY_COMPARE(menuProfiles.dashboardEntry(), QStringLiteral("menu"));
    QTRY_VERIFY(!sceneItem(menuWindow->contentItem(), QStringLiteral("dashboardPage")));
    ApplicationProfiles reopenedMenu(menuSettings);
    QCOMPARE(reopenedMenu.dashboardEntry(), QStringLiteral("menu"));
}
