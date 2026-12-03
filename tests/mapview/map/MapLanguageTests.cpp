#include <OsmAndCore/Map/MapPresentationEnvironment.h>
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/ResolvedMapStyle.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"

#include "settings/ApplicationProfiles.h"
#include "map/MapLabelPreferences.h"
#include "map/MapSession.h"
#include "map/MapView.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::selectsMapLabelPreferences()
{
    using Preference = OsmAnd::MapPresentationEnvironment::LanguagePreference;
    constexpr int detail = MapLabelPreferences::DetailedMapZoom;
    const auto style = MapStyles::bundled()->getResolvedStyleByName(QStringLiteral("default"));
    QVERIFY(style);
    OsmAnd::MapPresentationEnvironment environment(style);
    MapLabelPreferences labels;
    labels.applyTo(environment, detail, QStringLiteral("de"));
    QCOMPARE(environment.getLanguagePreference(), Preference::NativeOnly);
    QVERIFY(environment.getLocaleLanguageId().isEmpty());
    labels.applyTo(environment, detail - 1, QStringLiteral("de"));
    QCOMPARE(environment.getLocaleLanguageId(), QStringLiteral("de"));
    labels.applyTo(environment, detail - 1, QString());
    QCOMPARE(environment.getLocaleLanguageId(), QStringLiteral("en"));
    labels.language = QStringLiteral("sr-latn");
    labels.applyTo(environment, detail, QStringLiteral("de"));
    QCOMPARE(environment.getLocaleLanguageId(), labels.language);
    QCOMPARE(environment.getLanguagePreference(), Preference::LocalizedOrNative);
    labels.showLocal = true;
    labels.applyTo(environment, detail, QStringLiteral("de"));
    QCOMPARE(environment.getLanguagePreference(), Preference::LocalizedAndNative);
    labels.transliterate = true;
    labels.applyTo(environment, detail, QStringLiteral("de"));
    QCOMPARE(environment.getLanguagePreference(), Preference::LocalizedOrTransliteratedAndNative);
    labels.showLocal = false;
    labels.applyTo(environment, detail, QStringLiteral("de"));
    QCOMPARE(environment.getLanguagePreference(), Preference::LocalizedOrTransliterated);
    labels.applyTo(environment, detail - 1, QStringLiteral("de"));
    QCOMPARE(environment.getLanguagePreference(), Preference::LocalizedOrNative);

    const auto choices = MapLabelPreferences::languages();
    QVERIFY(choices.size() > 80);
    QCOMPARE(choices[0].toMap().value(QStringLiteral("id")).toString(), QString());
    QCOMPARE(choices[1].toMap().value(QStringLiteral("id")).toString(), QStringLiteral("en"));
    QVERIFY(MapLabelPreferences::supports(QStringLiteral("zh-hant")));
    QVERIFY(!MapLabelPreferences::supports(QStringLiteral("en-US")));

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("labels.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    settings.setValue(QStringLiteral("map/appearance/default/labelLanguage"), QStringLiteral("en"));
    MapView map;
    MapSession session(map, settings, &profiles);
    QCOMPARE(map.mapLabelLanguage(), QStringLiteral("en"));
    QVERIFY(map.transliterateMapLabels());
    QVERIFY(!map.transliterationConfigured());
    QVERIFY(!map.setMapLabelPreferences(QStringLiteral("unknown"), true, true));
    QCOMPARE(map.mapLabelLanguage(), QStringLiteral("en"));
    QVERIFY(map.setMapLabelPreferences(QStringLiteral("fr"), false, true));
    QVERIFY(map.transliterationConfigured());
    profiles.setActive(QStringLiteral("pedestrian"));
    QVERIFY(map.mapLabelLanguage().isEmpty());
    QVERIFY(map.showLocalMapLabels());
    QVERIFY(map.setMapLabelPreferences(QStringLiteral("uk"), true, false));
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(map.mapLabelLanguage(), QStringLiteral("fr"));
    QVERIFY(map.transliterateMapLabels());
    QVERIFY(!map.showLocalMapLabels());
    MapView reopened;
    MapSession reopenedSession(reopened, settings, &profiles);
    QCOMPARE(reopened.mapLabelLanguage(), QStringLiteral("fr"));
    QVERIFY(reopened.transliterateMapLabels());
    QVERIFY(!reopened.showLocalMapLabels());
}

void MapViewTest::changesMapLanguageWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("labels.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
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
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), name);
        const auto point = sceneCenter(item(name));
        QVERIFY2(QRect(QPoint(), window->size()).contains(point), name);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("mapConfigurationList"));
    auto *list = item("mapConfigurationList");
    const QPoint start = list->mapToScene({list->width() * 0.6, list->height() - 70}).toPoint();
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::touchEvent(window, touch).move(0, start - QPoint(0, 100), window);
    QTest::touchEvent(window, touch).move(0, start - QPoint(0, 270), window);
    QTest::touchEvent(window, touch).release(0, start - QPoint(0, 270), window);
    QTRY_VERIFY(!list->property("moving").toBool());
    tap("mapLanguage");
    auto *dialog = window->findChild<QObject *>(QStringLiteral("mapLanguageDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    tap("mapLanguage-en");
    QTRY_VERIFY(item("transliterateMapLanguage")->property("checked").toBool());
    tap("showLocalMapLanguage");
    saveScreenshot(window, QStringLiteral("phone-map-language.png"));
    tap("cancelMapLanguage");
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(map->mapLabelLanguage().isEmpty());
    QVERIFY(!map->showLocalMapLabels());
    QVERIFY(!map->transliterationConfigured());

    tap("mapLanguage");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("mapLanguageFilter") && item("mapLanguageFilter")->hasActiveFocus());
    for (const auto key : {Qt::Key_U, Qt::Key_K, Qt::Key_R})
        QTest::keyClick(window, key);
    QCOMPARE(item("mapLanguageFilter")->property("text").toString(), QStringLiteral("ukr"));
    window->grabWindow();
    tap("mapLanguage-uk");
    QTRY_COMPARE(dialog->property("pendingLanguage").toString(), QStringLiteral("uk"));
    window->grabWindow();
    tap("showLocalMapLanguage");
    QTRY_VERIFY(dialog->property("pendingShowLocal").toBool());
    tap("applyMapLanguage");
    QTRY_COMPARE(map->mapLabelLanguage(), QStringLiteral("uk"));
    QVERIFY(!map->transliterateMapLabels());
    QVERIFY(map->showLocalMapLabels());
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
}
