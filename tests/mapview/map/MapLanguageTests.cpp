#include <OsmAndCore/Map/MapPresentationEnvironment.h>
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/ResolvedMapStyle.h>

#include "mapview/map/MapScenariosTest.h"
#include "MapChromeTest.h"
#include "MapComboTouch.h"
#include "mapview/TestSupport.h"

#include "settings/ApplicationProfiles.h"
#include "map/MapLabelPreferences.h"
#include "map/MapSession.h"
#include "map/MapView.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

using namespace MapViewTestSupport;

static void restoresMapLabelPreferenceSettings()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("labels.ini")), QSettings::IniFormat);
    bool configured = true;
    settings.setValue(QStringLiteral("map/appearance/default/labelLanguage"), QStringLiteral("en"));
    auto labels = MapLabelPreferences::load(settings, QStringLiteral("default"), configured);
    QCOMPARE(labels.language, QStringLiteral("en"));
    QVERIFY(labels.transliterate);
    QVERIFY(!labels.showLocal);
    QVERIFY(!configured);

    MapLabelPreferences{QStringLiteral("fr"), false, true}.save(settings, QStringLiteral("pedestrian"));
    settings.setValue(QStringLiteral("map/appearance/default/labelLanguage"), QStringLiteral("invalid"));
    labels = MapLabelPreferences::load(settings, QStringLiteral("default"), configured);
    QVERIFY(labels.language.isEmpty());
    QVERIFY(!labels.transliterate);
    QVERIFY(labels.showLocal);
    QVERIFY(configured);
    labels = MapLabelPreferences::load(settings, QStringLiteral("pedestrian"), configured);
    QCOMPARE(labels.language, QStringLiteral("fr"));
    QVERIFY(!labels.transliterate);
    QVERIFY(labels.showLocal);
}

static void verifyMapLanguageNames()
{
    const auto choices = MapLabelPreferences::languages();
    QCOMPARE(choices.size(), 93);
    QCOMPARE(choices[0].toMap().value(QStringLiteral("id")).toString(), QString());
    QCOMPARE(choices[1].toMap().value(QStringLiteral("id")).toString(), QStringLiteral("en"));
    QStringList names;
    for (const auto &choice : choices) {
        const auto row = choice.toMap();
        const auto id = row.value(QStringLiteral("id")).toString();
        const auto name = row.value(QStringLiteral("name")).toString();
        QVERIFY2(!name.isEmpty() && name != id, qPrintable(id));
        if (id == QStringLiteral("crh"))
            QCOMPARE(name, QStringLiteral("Crimean Tatar"));
        names.append(name);
    }
    QCOMPARE(names.last(), QStringLiteral("Western Frisian"));
    const auto crimean = names.indexOf(QStringLiteral("Crimean Tatar"));
    QVERIFY(crimean > 1 && crimean + 1 < names.size());
    QCOMPARE(names[crimean - 1], QStringLiteral("Chinese"));
    QCOMPARE(names[crimean + 1], QStringLiteral("Croatian"));
    QCOMPARE(MapLabelPreferences::languageName(QStringLiteral("crh")), QStringLiteral("Crimean Tatar"));
    QCOMPARE(MapLabelPreferences::languageName(QStringLiteral("sh")), QStringLiteral("Serbo-Croatian"));
    QCOMPARE(MapLabelPreferences::languageName(QStringLiteral("tl")), QStringLiteral("Tagalog"));

    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral("osmlin_fr"), QCoreApplication::applicationDirPath()));
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const auto remove = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
    const auto translated = MapLabelPreferences::languages();
    QStringList ids;
    for (const auto &choice : translated)
        ids.append(choice.toMap().value(QStringLiteral("id")).toString());
    QCOMPARE(ids.size(), 93);
    QCOMPARE(MapLabelPreferences::languageName(QStringLiteral("crh")), QStringLiteral("Tatar de Crimée"));
    QCOMPARE(ids[0], QString());
    QCOMPARE(ids[1], QStringLiteral("en"));
    QVERIFY(ids.indexOf(QStringLiteral("ta")) > 1);
    QVERIFY(ids.indexOf(QStringLiteral("crh")) > ids.indexOf(QStringLiteral("ta")));
    QVERIFY(ids.indexOf(QStringLiteral("crh")) < ids.indexOf(QStringLiteral("cs")));
}

void MapScenariosTest::selectsMapLabelPreferences()
{
    restoresMapLabelPreferenceSettings();
    if (QTest::currentTestFailed())
        return;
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

    QVERIFY(MapLabelPreferences::supports(QStringLiteral("zh-hant")));
    QVERIFY(!MapLabelPreferences::supports(QStringLiteral("en-US")));
    verifyMapLanguageNames();
}

void MapChromeTest::restoresMapLabelsAcrossProfilesAndSessions()
{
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
    QVERIFY(map.setMapLabelPreferences(QStringLiteral("uk"), true, true));
    QCOMPARE(map.mapLabelLanguage(), QStringLiteral("uk"));
    QVERIFY(map.transliterateMapLabels());
    QVERIFY(map.showLocalMapLabels());
    QVERIFY(map.setMapLabelPreferences(QString(), true, true));
    QVERIFY(map.mapLabelLanguage().isEmpty());
    QVERIFY(!map.transliterateMapLabels());
    QVERIFY(!map.showLocalMapLabels());
}

static bool swipeLanguageList(QQuickWindow *window, QPointingDevice *touch,
                              QQuickItem *list, qreal endFraction)
{
    const qreal previousY = list->property("contentY").toReal();
    const QPoint start = list->mapToScene({list->width() * 0.55, list->height() * 0.85}).toPoint();
    const QPoint end = list->mapToScene({list->width() * 0.55, list->height() * endFraction}).toPoint();
    auto sequence = QTest::touchEvent(window, touch);
    sequence.press(0, start, window).commit();
    for (int step = 1; step <= 12; ++step) {
        QTest::qWait(20);
        sequence.move(0, start + (end - start) * step / 12, window).commit();
    }
    QTest::qWait(100);
    sequence.release(0, end, window).commit();
    return QTest::qWaitFor([&] {
        return list->property("contentY").toReal() > previousY
            && !list->property("moving").toBool();
    });
}

static void verifyCrimeanTatarSearch(QQuickWindow *window, QQuickItem *filter, QQuickItem *list)
{
    for (const auto key : {Qt::Key_C, Qt::Key_R, Qt::Key_I, Qt::Key_M})
        QTest::keyClick(window, key);
    QCOMPARE(filter->property("text").toString(), QStringLiteral("crim"));
    QTRY_COMPARE(list->property("count").toInt(), 1);
    auto *choice = MapComboTouch::waitForControl(window, QStringLiteral("mapLanguage-crh"));
    QVERIFY(choice);
    QCOMPARE(choice->property("text").toString(), QStringLiteral("Crimean Tatar"));
    for (const auto key : {Qt::Key_Backspace, Qt::Key_Backspace, Qt::Key_H})
        QTest::keyClick(window, key);
    QCOMPARE(filter->property("text").toString(), QStringLiteral("crh"));
    QTRY_COMPARE(list->property("count").toInt(), 1);
}

static void verifyLanguageControls(QQuickWindow *window)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const QRectF viewport(QPointF(), QSizeF(window->size()));
    for (const auto *name : {"mapLanguageFilter", "cancelMapLanguage", "applyMapLanguage"}) {
        auto *control = item(name);
        QVERIFY2(control, name);
        QVERIFY2(viewport.contains(control->mapRectToScene(QRectF(0, 0, control->width(), control->height()))),
                 name);
    }
}

void MapScenariosTest::changesMapLanguageWithTouch()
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
    const auto tap = MapComboTouch::makeTap(window, touch);
    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("mapConfigurationList"));
    auto *list = item("mapConfigurationList");
    const auto languageRowInViewport = [&] {
        const auto *row = item("mapLanguage");
        return row && row->isVisible()
            && list->contains(row->mapToItem(list, {row->width() / 2, row->height() / 2}));
    };
    for (int swipe = 0; swipe < 10 && !languageRowInViewport(); ++swipe)
        QVERIFY(swipeLanguageList(window, touch, list, 0.5));
    QVERIFY(languageRowInViewport());
    saveScreenshot(window, QStringLiteral("phone-map-language-configure-row.png"));
    QVERIFY(tap(QStringLiteral("mapLanguage")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("mapLanguageDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(item("transliterateMapLanguage") && !item("transliterateMapLanguage")->isVisible());
    auto *languageList = item("mapLanguageList");
    QVERIFY(languageList);
    verifyLanguageControls(window);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-map-language-initial.png"));
    const qreal originalY = languageList->property("contentY").toReal();
    for (int gesture = 0; gesture < 32 && !languageList->property("atYEnd").toBool(); ++gesture) {
        QVERIFY(swipeLanguageList(window, touch, languageList, 0.15));
        if (gesture == 0)
            saveScreenshot(window, QStringLiteral("phone-map-language-scrolled.png"));
    }
    QVERIFY(languageList->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-map-language-bottom.png"));
    languageList->setProperty("contentY", originalY);
    QTRY_VERIFY(item("mapLanguage-en") && item("mapLanguage-en")->isVisible());
    QVERIFY(tap(QStringLiteral("mapLanguage-en")));
    QTRY_VERIFY(item("transliterateMapLanguage")->isVisible());
    QTRY_VERIFY(item("transliterateMapLanguage")->property("checked").toBool());
    QVERIFY(tap(QStringLiteral("showLocalMapLanguage")));
    saveScreenshot(window, QStringLiteral("phone-map-language.png"));
    QVERIFY(tap(QStringLiteral("cancelMapLanguage")));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(map->mapLabelLanguage().isEmpty());
    QVERIFY(!map->showLocalMapLabels());
    QVERIFY(!map->transliterationConfigured());

    QVERIFY(tap(QStringLiteral("mapLanguage")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("mapLanguageFilter") && item("mapLanguageFilter")->hasActiveFocus());
    verifyCrimeanTatarSearch(window, item("mapLanguageFilter"), languageList);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tap(QStringLiteral("mapLanguage-crh")));
    QTRY_COMPARE(dialog->property("pendingLanguage").toString(), QStringLiteral("crh"));
    QVERIFY(tap(QStringLiteral("cancelMapLanguage")));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(map->mapLabelLanguage().isEmpty());

    QVERIFY(tap(QStringLiteral("mapLanguage")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("mapLanguageFilter") && item("mapLanguageFilter")->hasActiveFocus());
    for (const auto key : {Qt::Key_U, Qt::Key_K, Qt::Key_R})
        QTest::keyClick(window, key);
    QCOMPARE(item("mapLanguageFilter")->property("text").toString(), QStringLiteral("ukr"));
    window->grabWindow();
    QVERIFY(tap(QStringLiteral("mapLanguage-uk")));
    QTRY_COMPARE(dialog->property("pendingLanguage").toString(), QStringLiteral("uk"));
    window->grabWindow();
    QVERIFY(tap(QStringLiteral("showLocalMapLanguage")));
    QTRY_VERIFY(dialog->property("pendingShowLocal").toBool());
    QVERIFY(tap(QStringLiteral("applyMapLanguage")));
    QTRY_COMPARE(map->mapLabelLanguage(), QStringLiteral("uk"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(!map->transliterateMapLabels());
    QVERIFY(map->showLocalMapLabels());
    MapView reopened;
    MapSession reopenedSession(reopened, settings, &profiles);
    QCOMPARE(reopened.mapLabelLanguage(), QStringLiteral("uk"));
    QVERIFY(!reopened.transliterateMapLabels());
    QVERIFY(reopened.showLocalMapLabels());
    QVERIFY(tap(QStringLiteral("mapLanguage")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_COMPARE(dialog->property("pendingLanguage").toString(), QStringLiteral("uk"));
    QTRY_VERIFY(dialog->property("pendingShowLocal").toBool());
    QVERIFY(tap(QStringLiteral("mapLanguage-")));
    QTRY_VERIFY(!item("transliterateMapLanguage")->isVisible());
    QVERIFY(!item("showLocalMapLanguage")->isVisible());
    QVERIFY(tap(QStringLiteral("applyMapLanguage")));
    QTRY_VERIFY(map->mapLabelLanguage().isEmpty());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(!map->showLocalMapLabels());
    QVERIFY(!map->transliterateMapLabels());
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
}
