#include "ProfileArchiveGuiTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"

#include "settings/ApplicationProfiles.h"
#include "fixtures/MapDownloadFixtures.h"
#include "location/MapLocation.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "routing/NavigationInfo.h"
#include "backup/ProfileArchive.h"
#include "routing/RoutePlanner.h"

#include <QQmlApplicationEngine>
#include <QQmlExpression>
#include <QJsonArray>
#include <QQuickWindow>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

namespace {
const QByteArray manifest = R"json({"version":3,"items":[
  {"type":"PROFILE","appMode":{"stringKey":"car","routingProfile":"CAR"},"file":"/profile_car.json",
   "prefs":{"default_speed_system":"METERS_PER_SECOND"}},
  {"type":"PROFILE","futureItem":{"nested":true},"appMode":"{\"stringKey\":\"winter_bike\",\"userProfileName\":\"Winter bike\",\"parent\":\"bicycle\",\"iconName\":\"ic_bicycle\",\"iconColor\":\"BLUE\",\"customIconColor\":-123,\"routeService\":\"OSMAND\",\"locIcon\":\"location\",\"navIcon\":\"navigation\",\"order\":5,\"version\":2,\"futureMode\":{\"x\":[1,2]}}",
"prefs":{"daynight_mode":"SENSOR","renderer":"Winter and ski","transparent_map_theme":"true","speech_rate":"unsupported-future-value","accessibility_autoannounce_period":"12345","save_track_interval":"1500","save_track_min_distance":"1.5","save_track_precision":"101"}}
]})json";

bool writeProfiles(const QString &path)
{
    using namespace MapDownloadFixtures;
    return writeFile(path, archiveBytes({
        {"reference.osf/items.json", manifest},
        {"reference.osf/profile_car.json", R"json({"default_metric_system":"MILES_AND_FEET",
         "default_speed_system":"MILES_PER_HOUR","altitude_metrics":"FEET","angular_measurement":"DEGREES360",
         "rotate_map":"2","daynight_mode":"NIGHT","location_radius_visibility":"NAVIGATION","text_scale":"1.25","map_density_n":"1.5",
          "renderer":"Topo","map_preferred_locale":"pl","private_access_car":"true",
          "accessibility_mode":"ON","direction_style":"CLOCKWISE","accessibility_smart_autoannounce":"false",
          "direction_haptic_feedback":"true","direction_audio_feedback":"true",
            "accessibility_autoannounce_period":"45000","save_track_interval":"12000",
            "save_track_min_distance":"5.0","save_track_precision":"25.0"})json"}
    }));
}

QStringList profileIds(const ApplicationProfiles &profiles)
{
    QStringList ids;
    for (const auto &entry : profiles.profiles())
        ids.append(entry.toMap().value(QStringLiteral("id")).toString());
    ids.sort();
    return ids;
}

void openProfileSettings(QQmlApplicationEngine &engine, ApplicationProfiles &profiles, QQuickWindow *&window)
{
    engine.setInitialProperties({{QStringLiteral("width"), 400}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    MapViewTestSupport::waitForLayers(window);
}

void openProfileImportPicker(QQuickWindow *window, const QString &path)
{
    using namespace MapViewTestSupport;
    auto *button = sceneItem(window->contentItem(), QStringLiteral("importApplicationProfiles"));
    QTRY_VERIFY(button && button->isVisible());
    auto *picker = window->findChild<QObject *>(QStringLiteral("profileBackupPicker"));
    QVERIFY(picker);
    constexpr int dontUseNativeDialog = 0x00000008;
    QVERIFY(picker->setProperty("options", dontUseNativeDialog));
    QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(QFileInfo(path).absolutePath())));
    auto *touch = QTest::createTouchDevice();
    const auto bounds = QRect(QPoint(), window->size());
    revealControl(button);
    QTRY_VERIFY(bounds.contains(sceneCenter(button)));
    window->grabWindow();
    const auto position = sceneCenter(button);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(picker->property("visible").toBool());
    QTRY_VERIFY(visibleItemWithTextInVisibleWindows(QFileInfo(path).fileName()));
    auto *entry = visibleItemWithTextInVisibleWindows(QFileInfo(path).fileName());
    auto *dialogWindow = entry->window();
    dialogWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(dialogWindow));
    QTest::mouseClick(dialogWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(entry));
    QTRY_COMPARE(picker->property("selectedFile").toUrl(), QUrl::fromLocalFile(path));
    auto *open = visibleItemWithText(dialogWindow, QStringLiteral("Open"));
    QVERIFY(open);
    QTRY_VERIFY(open->isEnabled());
    QTest::mouseClick(dialogWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(open));
    QTRY_VERIFY(!picker->property("visible").toBool());
    auto *choice = window->findChild<QObject *>(QStringLiteral("profileImportChoice"));
    QVERIFY(choice);
    QTRY_VERIFY(choice->property("opened").toBool());
}

void exerciseCancelProfileImportChoice(QObject *choice, QQuickWindow *window)
{
    const auto buttonProperty = choice->metaObject()->indexOfProperty("standardButtons");
    QVERIFY(buttonProperty >= 0);
    const auto flags = choice->metaObject()->property(buttonProperty).enumerator();
    bool found = false;
    const int cancelFlag = flags.keyToValue("Cancel", &found);
    QVERIFY(found);
    QCOMPARE(choice->property("standardButtons").toInt(), cancelFlag);
    QQmlExpression expression(QQmlEngine::contextForObject(choice), choice,
                              QStringLiteral("standardButton(standardButtons)"));
    auto *cancel = expression.evaluate().value<QQuickItem *>();
    QVERIFY2(cancel, qPrintable(expression.error().toString()));
    QTRY_VERIFY(cancel->isVisible() && cancel->isEnabled());
    QCOMPARE(expression.evaluate().value<QQuickItem *>(), cancel);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      MapViewTestSupport::sceneCenter(cancel));
    QTRY_VERIFY(!choice->property("visible").toBool());
}
}

void ProfileArchiveGuiTest::skipsExistingProfileAndRestoresMissingPreferences()
{
    const QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("reference.osf"));
    QVERIFY(writeProfiles(path));
    QSettings skipSettings(directory.filePath(QStringLiteral("skip.ini")), QSettings::IniFormat);
    ApplicationProfiles skipped(skipSettings);
    skipped.setActive(QStringLiteral("car"));
    skipped.setDistanceUnit(UnitFormatter::KilometersMeters);
    QVERIFY(skipped.importProfilesSkippingConflicts(QUrl::fromLocalFile(path)).isEmpty());
    QCOMPARE(skipped.distanceUnit(), UnitFormatter::KilometersMeters);
    QVERIFY(!skipSettings.contains(QStringLiteral("profiles/androidPreferences/car_1")));
    QVERIFY(skipSettings.contains(QStringLiteral("profiles/androidPreferences/winter_bike")));
    skipSettings.remove(QStringLiteral("map/appearance/winter_bike/palette"));
    skipSettings.setValue(QStringLiteral("recording/options/winter_bike"), QVariantMap{{"accuracy", 9}});
    skipSettings.sync();
    ApplicationProfiles reopened(skipSettings);
    QCOMPARE(skipSettings.value(QStringLiteral("map/appearance/winter_bike/palette")).toInt(), 4);
    QCOMPARE(skipSettings.value(QStringLiteral("recording/options/winter_bike")).toMap().value("accuracy").toInt(), 9);
}

void ProfileArchiveGuiTest::importsAndroidProfiles()
{
    const QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("reference.osf"));
    QVERIFY(writeProfiles(path));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        ApplicationProfiles profiles(settings);
        profiles.setActive(QStringLiteral("car"));
        profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
        QVERIFY(profiles.importProfiles(QUrl::fromLocalFile(path)).isEmpty());
        QCOMPARE(profiles.active(), QStringLiteral("car"));
        QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);

        MapView map;
        const MapSession session(map, settings, &profiles);
        MapLocation location(new MapViewTestSupport::TestPositionSource);
        NavigationInfo navigationInfo(location, profiles, settings);
        QCOMPARE(navigationInfo.mode(), NavigationInfo::System);
        QVERIFY(!navigationInfo.directionHaptics());
        profiles.setActive(QStringLiteral("car_1"));
        QCOMPARE(profiles.active(), QStringLiteral("car_1"));
        QCOMPARE(profiles.routingProfile(), QStringLiteral("car"));
        QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesFeet);
        QCOMPARE(profiles.speedUnit(), UnitFormatter::MetersPerSecond); // Inline overrides the file.
        QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
        QCOMPARE(profiles.angleUnit(), UnitFormatter::CompassDegrees);
        QCOMPARE(map.orientation(), MapView::CompassDirection);
        QCOMPARE(map.palette(), MapView::Night);
        QCOMPARE(map.locationRadiusVisibility(), 2);
        QCOMPARE(map.mapStyle(), QStringLiteral("topo"));
        QCOMPARE(map.mapMagnifier(), 150);
        QCOMPARE(map.mapTextScale(), 125);
        QCOMPARE(map.mapLabelLanguage(), QStringLiteral("pl"));
        QCOMPARE(navigationInfo.mode(), NavigationInfo::On);
        QVERIFY(navigationInfo.clockDirections());
        QVERIFY(!navigationInfo.smartAnnouncements());
        QVERIFY(navigationInfo.directionHaptics());
        QVERIFY(navigationInfo.directionAudio());
        QCOMPARE(navigationInfo.announcementSeconds(), 45);
        auto recording = settings.value(QStringLiteral("recording/options/car_1")).toMap();
        QCOMPARE(recording.value(QStringLiteral("interval")).toInt(), 12);
        QCOMPARE(recording.value(QStringLiteral("distance")).toInt(), 5);
        QCOMPARE(recording.value(QStringLiteral("accuracy")).toInt(), 25);
        recording.insert(QStringLiteral("interval"), 30);
        recording.insert(QStringLiteral("distance"), 7);
        recording.insert(QStringLiteral("accuracy"), 0);
        settings.setValue(QStringLiteral("recording/options/car_1"), recording);
        navigationInfo.setMode(NavigationInfo::Off);
        navigationInfo.setClockDirections(false);
        navigationInfo.setSmartAnnouncements(true);
        navigationInfo.setDirectionHaptics(false);
        navigationInfo.setDirectionAudio(false);
        navigationInfo.setAnnouncementSeconds(60);
        map.setLocationRadiusVisibility(1);

        const auto exported = directory.filePath(QStringLiteral("car.osf"));
        QVERIFY(profiles.exportProfile(QUrl::fromLocalFile(exported)).isEmpty());
        const auto roundTrip = ProfileArchive::read(exported);
        QVERIFY(roundTrip && roundTrip->size() == 1);
        const auto &car = roundTrip->first();
        QCOMPARE(car.id, QStringLiteral("car_1"));
        QCOMPARE(car.parent, QStringLiteral("car"));
        QCOMPARE(car.routingProfile, QStringLiteral("car"));
        QCOMPARE(car.preferences.value("default_metric_system").toString(), QStringLiteral("MILES_AND_FEET"));
        QCOMPARE(car.preferences.value("default_speed_system").toString(), QStringLiteral("METERS_PER_SECOND"));
        QCOMPARE(car.preferences.value("renderer").toString(), QStringLiteral("Topo"));
        QCOMPARE(car.preferences.value("rotate_map").toString(), QStringLiteral("2"));
        QCOMPARE(car.preferences.value("location_radius_visibility").toString(), QStringLiteral("RESTING"));
        QCOMPARE(car.preferences.value("private_access_car").toString(), QStringLiteral("true"));
        QCOMPARE(car.preferences.value("accessibility_mode").toString(), QStringLiteral("OFF"));
        QCOMPARE(car.preferences.value("direction_style").toString(), QStringLiteral("SIDEWISE"));
        QCOMPARE(car.preferences.value("accessibility_smart_autoannounce").toString(), QStringLiteral("true"));
        QCOMPARE(car.preferences.value("direction_haptic_feedback").toString(), QStringLiteral("false"));
        QCOMPARE(car.preferences.value("direction_audio_feedback").toString(), QStringLiteral("false"));
        QCOMPARE(car.preferences.value("accessibility_autoannounce_period").toString(), QStringLiteral("60000"));
        QCOMPARE(car.preferences.value("save_track_interval").toString(), QStringLiteral("30000"));
        QCOMPARE(car.preferences.value("save_track_min_distance").toString(), QStringLiteral("7"));
        QCOMPARE(car.preferences.value("save_track_precision").toString(), QStringLiteral("0"));
        QVERIFY(profiles.importProfiles(QUrl::fromLocalFile(exported)).isEmpty());
        profiles.setActive(QStringLiteral("car_1_1"));
        QCOMPARE(map.locationRadiusVisibility(), 1);
        QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesFeet);
        QCOMPARE(map.mapLabelLanguage(), QStringLiteral("pl"));
        QCOMPARE(navigationInfo.mode(), NavigationInfo::Off);
        QCOMPARE(navigationInfo.announcementSeconds(), 60);
        QCOMPARE(settings.value(QStringLiteral("recording/options/car_1_1")).toMap()
                     .value(QStringLiteral("interval")).toInt(), 30);
        QCOMPARE(settings.value(QStringLiteral("recording/options/car_1_1")).toMap()
                     .value(QStringLiteral("distance")).toInt(), 7);
        QCOMPARE(settings.value(QStringLiteral("recording/options/car_1_1")).toMap()
                     .value(QStringLiteral("accuracy")).toInt(), 0);

        profiles.setActive(QStringLiteral("winter_bike"));
        QCOMPARE(profiles.routingProfile(), QStringLiteral("bicycle"));
        QCOMPARE(map.palette(), MapView::LightSensor);
        QCOMPARE(map.mapStyle(), QStringLiteral("skimap"));
        QVERIFY(profiles.importProfiles(QUrl::fromLocalFile(path)).isEmpty());
        profiles.setStartup(QStringLiteral("winter_bike_1"));
    }

    QSettings reloadedSettings(settings.fileName(), QSettings::IniFormat);
    ApplicationProfiles reloaded(reloadedSettings);
    QCOMPARE(reloaded.active(), QStringLiteral("winter_bike_1"));
    QCOMPARE(reloaded.routingProfile(), QStringLiteral("bicycle"));
    const auto exported = directory.filePath(QStringLiteral("winter.osf"));
    QVERIFY(reloaded.exportProfile(QUrl::fromLocalFile(exported)).isEmpty());
    const auto roundTrip = ProfileArchive::read(exported);
    QVERIFY(roundTrip && roundTrip->size() == 1);
    QCOMPARE(roundTrip->first().preferences.value("transparent_map_theme").toString(), QStringLiteral("true"));
    QCOMPARE(roundTrip->first().preferences.value("speech_rate").toString(), QStringLiteral("unsupported-future-value"));
    QCOMPARE(roundTrip->first().preferences.value("accessibility_autoannounce_period").toString(), QStringLiteral("12345"));
    QCOMPARE(roundTrip->first().preferences.value("save_track_interval").toString(), QStringLiteral("1500"));
    QCOMPARE(roundTrip->first().preferences.value("save_track_min_distance").toString(), QStringLiteral("1.5"));
    QCOMPARE(roundTrip->first().preferences.value("save_track_precision").toString(), QStringLiteral("101"));
    QVERIFY(!reloadedSettings.contains(QStringLiteral("recording/options/winter_bike_1")));
    const auto &mode = roundTrip->first().modeMetadata;
    QCOMPARE(mode.value("iconName").toString(), QStringLiteral("ic_bicycle"));
    QCOMPARE(mode.value("iconColor").toString(), QStringLiteral("BLUE"));
    QCOMPARE(mode.value("customIconColor").toInt(), -123);
    QCOMPARE(mode.value("routeService").toString(), QStringLiteral("OSMAND"));
    QCOMPARE(mode.value("locIcon").toString(), QStringLiteral("location"));
    QCOMPARE(mode.value("navIcon").toString(), QStringLiteral("navigation"));
    QCOMPARE(mode.value("order").toInt(), 5);
    QCOMPARE(mode.value("version").toInt(), 2);
    QCOMPARE(mode.value("futureMode").toObject().value("x").toArray().size(), 2);
    QVERIFY(roundTrip->first().itemMetadata.value("futureItem").toObject().value("nested").toBool());
    QCOMPARE(mode.value("stringKey").toString(), QStringLiteral("winter_bike_1"));

    const auto appearanceIcon = QStringLiteral("ic_action_motorcycle_dark");
    const QColor appearanceTint(QStringLiteral("#eb445d"));
    QVERIFY(reloaded.updateProfileAppearance(QStringLiteral("winter_bike_1"), appearanceIcon, appearanceTint));
    const auto updatedExportPath = directory.filePath(QStringLiteral("winter-updated.osf"));
    QVERIFY(reloaded.exportProfile(QUrl::fromLocalFile(updatedExportPath)).isEmpty());
    const auto updatedExport = ProfileArchive::read(updatedExportPath);
    QVERIFY(updatedExport && updatedExport->size() == 1);
    const auto &updatedMode = updatedExport->first().modeMetadata;
    QCOMPARE(updatedMode.value("iconName").toString(), appearanceIcon);
    QCOMPARE(updatedMode.value("customIconColor").toInt(),
             static_cast<qint32>(appearanceTint.rgba()));
    QCOMPARE(updatedMode.value("futureMode"), mode.value("futureMode"));
    QCOMPARE(updatedMode.value("order"), mode.value("order"));
    QVERIFY(reloaded.setAvailable(QStringLiteral("winter_bike_1"), false));
    QCOMPARE(reloaded.active(), QStringLiteral("default"));
    QCOMPARE(reloaded.startup(), QStringLiteral("default"));
}

void ProfileArchiveGuiTest::preservesUnknownImportedProfileIconOnColorEdit()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto archive = directory.filePath(QStringLiteral("unknown-icon.osf"));
    const QByteArray profileManifest = R"json({"version":3,"items":[
      {"type":"PROFILE","file":"profile_winter_bike.json","appMode":{"stringKey":"winter_bike",
       "userProfileName":"Winter bike","parent":"bicycle","iconName":"ic_future_profile"}}
    ]})json";
    QVERIFY(writeFile(archive, archiveBytes({
        {"items.json", profileManifest},
        {"profile_winter_bike.json", "{}"}
    })));

    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.importProfiles(QUrl::fromLocalFile(archive)).isEmpty());
    profiles.setActive(QStringLiteral("winter_bike"));
    QCOMPARE(profiles.active(), QStringLiteral("winter_bike"));
    const auto imported = profiles.profiles();
    const auto profile = std::find_if(imported.cbegin(), imported.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("id")).toString() == QStringLiteral("winter_bike");
    });
    QVERIFY(profile != imported.cend());
    const auto observedIcon = profile->toMap().value(QStringLiteral("iconId")).toString();
    QCOMPARE(observedIcon, QStringLiteral("ic_action_bicycle_dark"));

    const QColor tint(QStringLiteral("#eb445d"));
    QVERIFY(profiles.updateProfileAppearance(QStringLiteral("winter_bike"), observedIcon, tint));
    const auto exportedPath = directory.filePath(QStringLiteral("updated.osf"));
    QVERIFY(profiles.exportProfile(QUrl::fromLocalFile(exportedPath)).isEmpty());
    const auto exported = ProfileArchive::read(exportedPath);
    QVERIFY(exported && exported->size() == 1);
    QCOMPARE(exported->first().modeMetadata.value(QStringLiteral("iconName")).toString(),
             QStringLiteral("ic_future_profile"));
    QCOMPARE(exported->first().modeMetadata.value(QStringLiteral("customIconColor")).toInt(),
             static_cast<qint32>(tint.rgba()));
}

void ProfileArchiveGuiTest::preservesConflictingProfileCopiesAfterReopen()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("car.osf"));
    const auto ini = directory.filePath(QStringLiteral("profiles.ini"));
    {
        QSettings settings(ini, QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        profiles.setStartup(QStringLiteral("car"));
        profiles.setActive(QStringLiteral("car"));
        profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
        for (const auto &unit : {QByteArray("MILES_AND_FEET"), QByteArray("MILES_AND_YARDS")}) {
            const auto manifest = QByteArray(R"({"version":3,"items":[{"type":"PROFILE","file":"car.json",
                "appMode":{"stringKey":"car"},"prefs":{"default_metric_system":")") + unit + R"("}}]})";
            QVERIFY(writeFile(path, archiveBytes({
                {"items.json", manifest},
                {"car.json", R"({"default_metric_system":"KILOMETERS_AND_METERS","future":{"nested":true}})"}
            })));
            QVERIFY(profiles.importProfiles(QUrl::fromLocalFile(path)).isEmpty());
        }
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    QSettings settings(ini, QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.active(), QStringLiteral("car"));
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    for (const auto &id : {QStringLiteral("car_1"), QStringLiteral("car_2")}) {
        profiles.setActive(id);
        QCOMPARE(profiles.active(), id);
        QCOMPARE(profiles.distanceUnit(), id == QStringLiteral("car_1") ? UnitFormatter::MilesFeet : UnitFormatter::MilesYards);
        const auto output = directory.filePath(id + QStringLiteral(".osf"));
        QVERIFY(profiles.exportProfile(QUrl::fromLocalFile(output)).isEmpty());
        const auto copy = ProfileArchive::read(output);
        QVERIFY(copy && copy->size() == 1);
        QCOMPARE(copy->first().id, id);
        QCOMPARE(copy->first().preferences.value("default_metric_system").toString(),
                 id == QStringLiteral("car_1") ? QStringLiteral("MILES_AND_FEET") : QStringLiteral("MILES_AND_YARDS"));
        QVERIFY(copy->first().preferences.value("future").toObject().value("nested").toBool());
    }
}

void ProfileArchiveGuiTest::restoresRetainedUnitsWithoutOverridingLocalChoices()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("profiles/default"), QStringLiteral("car"));
    settings.setValue(QStringLiteral("units/car/distance"), UnitFormatter::KilometersMeters);
    settings.setValue(QStringLiteral("units/car/angle"), UnitFormatter::SignedDegrees);
    settings.setValue(QStringLiteral("profiles/androidPreferences/car"),
                      R"({"default_metric_system":"MILES_AND_FEET","default_speed_system":"METERS_PER_SECOND","altitude_metrics":"FEET","angular_measurement":"DEGREES360"})");

    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.active(), QStringLiteral("car"));
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    QCOMPARE(profiles.speedUnit(), UnitFormatter::MetersPerSecond);
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    QCOMPARE(profiles.angleUnit(), UnitFormatter::SignedDegrees);
    QCOMPARE(settings.value(QStringLiteral("units/car/distance")).toInt(),
             int(UnitFormatter::KilometersMeters));
    QCOMPARE(settings.value(QStringLiteral("units/car/angle")).toInt(),
             int(UnitFormatter::SignedDegrees));
}

static void checkProfileFileResolution(const QString &path)
{
    using namespace MapDownloadFixtures;
    const QByteArray namedManifest = R"({"version":3,"items":[
        {"type":"PROFILE","name":"profile_car","appMode":{"stringKey":"car"},
         "prefs":{"default_speed_system":"METERS_PER_SECOND"}}]})";
    QVERIFY(writeFile(path, archiveBytes({
        {"items.json", namedManifest}, {"profile_car.json", R"({"default_speed_system":"MILES_PER_HOUR","default_metric_system":"MILES_AND_FEET"})"}
    })));
    const auto named = ProfileArchive::read(path);
    QVERIFY(named);
    QCOMPARE(named->first().preferences.value("default_speed_system").toString(), QStringLiteral("METERS_PER_SECOND"));
    QCOMPARE(named->first().preferences.value("default_metric_system").toString(), QStringLiteral("MILES_AND_FEET"));
    QVERIFY(writeFile(path, archiveBytes({{"items.json", namedManifest}})));
    QVERIFY(!ProfileArchive::read(path));
    QVERIFY(writeFile(path, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"PROFILE","name":"../escape","appMode":{"stringKey":"car"}}]})"},
        {"../escape.json", "{}"}
    })));
    QVERIFY(!ProfileArchive::read(path));
    QVERIFY(writeFile(path, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"PROFILE","name":"missing","file":"actual.json","appMode":{"stringKey":"car"}}]})"},
        {"actual.json", R"({"default_speed_system":"MILES_PER_HOUR"})"}
    })));
    const auto explicitFile = ProfileArchive::read(path);
    QVERIFY(explicitFile);
    QCOMPARE(explicitFile->first().preferences.value("default_speed_system").toString(), QStringLiteral("MILES_PER_HOUR"));
}

static void rejectMalformedProfileFiles(const QString &path, const QUrl &url,
                                        ApplicationProfiles &profiles, QSettings &settings)
{
    using namespace MapDownloadFixtures;
    const auto original = profiles.profiles();
    checkProfileFileResolution(path);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(writeFile(path, archiveBytes({{"items.json", manifest}})));
    QVERIFY(!profiles.importProfiles(url).isEmpty());
    QVERIFY(writeFile(path, archiveBytes({{"items.json", manifest}, {"profile_car.json", "[]"}})));
    QVERIFY(!profiles.importProfiles(url).isEmpty());
    QVERIFY(writeFile(path, archiveBytes({
        {"items.json", manifest}, {"profile_car.json", "{}"}, {"profile_car.json", "{}"}
    })));
    QVERIFY(!profiles.importProfiles(url).isEmpty());
    QVERIFY(writeFile(path, archiveBytes({{"items.json", R"json({"version":3,"items":[
        {"type":"PROFILE","appMode":{"stringKey":"../other"},"prefs":{}}
    ]})json"}})));
    QVERIFY(!profiles.importProfiles(url).isEmpty());
    QVERIFY(writeFile(path, archiveBytes({{"items.json", R"json({"version":3,"items":[
        {"type":"FAVOURITES","file":"favorites.gpx"}
    ]})json"}})));
    QVERIFY(!profiles.importProfiles(url).isEmpty());
    QCOMPARE(profiles.profiles(), original);
    QVERIFY(!settings.contains(QStringLiteral("profiles/custom")));
    QVERIFY(!settings.contains(QStringLiteral("units/car_1/distance")));
}

void ProfileArchiveGuiTest::rejectsInvalidProfileArchives()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("broken.osf"));
    const auto url = QUrl::fromLocalFile(path);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    rejectMalformedProfileFiles(path, url, profiles, settings);
    if (QTest::currentTestFailed())
        return;
    // A later invalid item must not import an earlier valid profile.
    const auto existingId = profiles.createProfile(QStringLiteral("bicycle"), QStringLiteral("Existing"));
    QVERIFY(!existingId.isEmpty());
    profiles.setActive(existingId);
    profiles.setStartup(existingId);
    profiles.setDistanceUnit(UnitFormatter::MilesYards);
    const auto before = profiles.profiles();
    settings.sync();
    QVERIFY(writeFile(path, archiveBytes({{"items.json", R"json({"version":3,"items":[
        {"type":"PROFILE","appMode":{"stringKey":"touring"},"prefs":{"default_metric_system":"KILOMETERS_AND_METERS"}},
        {"type":"PROFILE","pluginId":7,"appMode":{"stringKey":"second"},"prefs":{}}
    ]})json"}})));
    QVERIFY(!profiles.importProfiles(url).isEmpty());
    QCOMPARE(profiles.profiles(), before);
    QCOMPARE(profiles.active(), existingId);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesYards);
    // A malformed preference container must not partially import its valid neighbor.
    QVERIFY(writeFile(path, archiveBytes({{"items.json", R"json({"version":3,"items":[
        {"type":"PROFILE","appMode":{"stringKey":"touring"},"prefs":{"default_metric_system":"KILOMETERS_AND_METERS"}},
        {"type":"PROFILE","appMode":{"stringKey":"second"},"prefs":["invalid"]}
    ]})json"}})));
    QVERIFY(!profiles.importProfiles(url).isEmpty());
    QCOMPARE(profiles.profiles(), before);
    QCOMPARE(profiles.active(), existingId);
    QCOMPARE(profiles.startup(), existingId);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesYards);
    settings.sync();
    QSettings reopenedSettings(settings.fileName(), QSettings::IniFormat);
    ApplicationProfiles reopened(reopenedSettings);
    QCOMPARE(reopened.profiles(), before);
    QCOMPARE(reopened.active(), existingId);
    QCOMPARE(reopened.startup(), existingId);
    QCOMPARE(reopened.distanceUnit(), UnitFormatter::MilesYards);
}

void ProfileArchiveGuiTest::reportsValidProfileImportSettingsFailure()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto archive = directory.filePath(QStringLiteral("valid.osf"));
    QVERIFY(writeProfiles(archive));

    QSettings successfulSettings(directory.filePath(QStringLiteral("successful.ini")), QSettings::IniFormat);
    ApplicationProfiles successful(successfulSettings);
    QSignalSpy successfulChanges(&successful, &ApplicationProfiles::availabilityChanged);
    QVERIFY(successful.importProfiles(QUrl::fromLocalFile(archive)).isEmpty());
    QCOMPARE(successfulChanges.count(), 1);
    QVERIFY(successful.profiles().size() > 13);
    successfulSettings.sync();
    QCOMPARE(successfulSettings.status(), QSettings::NoError);
    QSettings successfulReopenedSettings(successfulSettings.fileName(), QSettings::IniFormat);
    ApplicationProfiles successfulReopened(successfulReopenedSettings);
    QVERIFY(successfulReopened.profiles().size() > 13);

    if (!QFileInfo(QStringLiteral("/sys")).isDir())
        QSKIP("No read-only sysfs available.");
    QSettings failedSettings(QStringLiteral("/sys/osmlin-profile-import-test/settings.ini"), QSettings::IniFormat);
    ApplicationProfiles failed(failedSettings);
    const auto before = failed.profiles();
    QSignalSpy failedChanges(&failed, &ApplicationProfiles::availabilityChanged);
    const auto error = failed.importProfiles(QUrl::fromLocalFile(archive));
    QCOMPARE(failedSettings.status(), QSettings::AccessError);
    QVERIFY(!error.isEmpty());
    QCOMPARE(failedChanges.count(), 1);
    QVERIFY(failed.profiles().size() > before.size());

    QSettings failedReopenedSettings(failedSettings.fileName(), QSettings::IniFormat);
    ApplicationProfiles failedReopened(failedReopenedSettings);
    QCOMPARE(failedReopened.profiles(), failed.profiles());
}

void ProfileArchiveGuiTest::retriesProfileImportAfterSettingsRecovery()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto archive = directory.filePath(QStringLiteral("valid.osf"));
    QVERIFY(writeProfiles(archive));
    const auto blockedPath = directory.filePath(QStringLiteral("settings-parent"));
    QFile blocker(blockedPath);
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.write("not a directory");
    blocker.close();
    const auto settingsPath = blockedPath + QStringLiteral("/settings.ini");

    QSettings settings(settingsPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("unrelated/pending"), QStringLiteral("preserve me"));
    ApplicationProfiles profiles(settings);
    QSignalSpy changes(&profiles, &ApplicationProfiles::availabilityChanged);
    QVERIFY(!profiles.importProfiles(QUrl::fromLocalFile(archive)).isEmpty());
    QCOMPARE(changes.count(), 1);
    const auto afterFailure = profiles.profiles();
    QVERIFY(afterFailure.size() > 13);
    QVERIFY(settings.status() == QSettings::AccessError);

    // A successful explicit sync after fixing the path flushes the failed
    // attempt's pending keys; status on this instance remains sticky.
    QVERIFY(QFile::remove(blockedPath));
    QVERIFY(QDir().mkpath(QFileInfo(settingsPath).absolutePath()));
    settings.sync();
    QCOMPARE(settings.status(), QSettings::AccessError);
    QSettings flushed(settingsPath, QSettings::IniFormat);
    ApplicationProfiles flushedProfiles(flushed);
    QCOMPARE(flushedProfiles.profiles(), afterFailure);

    // Conflict-skipping retry with the repaired destination succeeds despite
    // the original instance retaining its stale AccessError.
    QVERIFY(profiles.importProfilesSkippingConflicts(QUrl::fromLocalFile(archive)).isEmpty());
    QCOMPARE(changes.count(), 2);
    QCOMPARE(profiles.profiles(), afterFailure);
    QSettings reopened(settingsPath, QSettings::IniFormat);
    QCOMPARE(reopened.value(QStringLiteral("unrelated/pending")).toString(), QStringLiteral("preserve me"));
    ApplicationProfiles persisted(reopened);
    QCOMPARE(persisted.profiles(), afterFailure);

    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--verify-profile-settings"), settingsPath});
    QVERIFY(child.waitForStarted());
    QVERIFY(child.waitForFinished());
    QCOMPARE(child.exitCode(), 0);
}

void ProfileArchiveGuiTest::suggestsActiveProfileExportFilename()
{
    using namespace MapViewTestSupport;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setActive(QStringLiteral("bicycle"));
    QVERIFY(profiles.createProfile(QStringLiteral("bicycle"), QStringLiteral("Weekday rides"))
                == QStringLiteral("bicycle_1"));
    profiles.setActive(QStringLiteral("bicycle_1"));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 400}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("profileBackupExport"));
    QVERIFY(dialog);
    constexpr int dontUseNativeDialog = 0x00000008;
    const auto expected = QUrl::fromLocalFile(directory.filePath(QStringLiteral("Weekday rides.osf")));
    QVERIFY(dialog->setProperty("options", dontUseNativeDialog));
    QVERIFY(dialog->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    QVERIFY(QMetaObject::invokeMethod(dialog, "openForActiveProfile"));
    QTRY_COMPARE(dialog->property("currentFile").toUrl(), expected);
    QVERIFY(dialog->setProperty("selectedFile", expected));
    QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    const auto exported = ProfileArchive::read(expected.toLocalFile());
    QVERIFY(exported && exported->size() == 1);
    QCOMPARE(exported->first().id, profiles.active());
    QCOMPARE(exported->first().name, QStringLiteral("Weekday rides"));
}

void ProfileArchiveGuiTest::opensProfileImportWithTouch()
{
    using namespace MapViewTestSupport;
    const QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("reference.osf"));
    QVERIFY(writeProfiles(path));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openProfileSettings(engine, profiles, window);
    QVERIFY(!QTest::currentTestFailed());
    openProfileImportPicker(window, path);
    QVERIFY(!QTest::currentTestFailed());
    auto *choice = window->findChild<QObject *>(QStringLiteral("profileImportChoice"));
    QVERIFY(choice);
    QTRY_VERIFY(choice->property("visible").toBool());
    auto *copy = sceneItem(window->contentItem(), QStringLiteral("copyConflictingProfiles"));
    QTRY_VERIFY(copy && copy->isVisible());
    QSignalSpy copies(choice, SIGNAL(copiesRequested()));
    QSignalSpy skips(choice, SIGNAL(skipExistingRequested()));
    QSignalSpy rejected(choice, SIGNAL(rejected()));
    QVERIFY(skips.isValid() && rejected.isValid());
    QVERIFY(copies.isValid());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(copy));
    QTRY_VERIFY(!choice->property("visible").toBool());
    QCOMPARE(copies.count(), 1);
    QCOMPARE(skips.count(), 0);
    QCOMPARE(rejected.count(), 0);
    QVERIFY(profileIds(profiles).contains(QStringLiteral("car_1")));
    profiles.setActive(QStringLiteral("winter_bike"));
    QCOMPARE(profiles.active(), QStringLiteral("winter_bike"));
    auto *icon = sceneItem(window->contentItem(), QStringLiteral("activeProfileIcon"));
    QVERIFY(icon);
    QTRY_COMPARE(icon->property("source").toUrl(),
                 QUrl(QStringLiteral("qrc:/profile-icons/ic_action_bicycle_dark.svg")));
    QCOMPARE(icon->property("color").value<QColor>(), QColor::fromRgba(0xffffff85));
    QVERIFY(icon->property("isMask").toBool());
    QVERIFY(QFile::exists(QStringLiteral(":/profile-icons/ic_action_bicycle_dark.svg")));
    QVERIFY(window->findChild<MapView *>());
    QTRY_COMPARE(window->findChild<MapView *>()->routePlanner()->profile(), QStringLiteral("bicycle"));
    saveScreenshot(window, QStringLiteral("phone-imported-profiles.png"));
}

void ProfileArchiveGuiTest::resolvesMixedProfileImportChoice_data()
{
    QTest::addColumn<bool>("skip");
    QTest::newRow("cancel") << false;
    QTest::newRow("skip") << true;
}

void ProfileArchiveGuiTest::resolvesMixedProfileImportChoice()
{
    using namespace MapViewTestSupport;
    QFETCH(bool, skip);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("reference.osf"));
    QVERIFY(writeProfiles(path));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setActive(QStringLiteral("car"));
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    QCOMPARE(profiles.active(), QStringLiteral("car"));
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    const auto before = profileIds(profiles);
    QVERIFY(before.contains(QStringLiteral("car")));
    QVERIFY(!before.contains(QStringLiteral("winter_bike")));
    QVERIFY(!before.contains(QStringLiteral("car_1")));
    QVERIFY(!settings.contains(QStringLiteral("profiles/androidPreferences/winter_bike")));
    QVERIFY(!settings.contains(QStringLiteral("profiles/androidPreferences/car_1")));

    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openProfileSettings(engine, profiles, window);
    QVERIFY(!QTest::currentTestFailed());
    auto *choice = window->findChild<QObject *>(QStringLiteral("profileImportChoice"));
    QVERIFY(choice);
    QSignalSpy copies(choice, SIGNAL(copiesRequested()));
    QSignalSpy skips(choice, SIGNAL(skipExistingRequested()));
    QSignalSpy rejected(choice, SIGNAL(rejected()));
    QVERIFY(copies.isValid() && skips.isValid() && rejected.isValid());

    openProfileImportPicker(window, path);
    QVERIFY(!QTest::currentTestFailed());
    if (skip) {
        auto *button = sceneItem(window->contentItem(), QStringLiteral("skipConflictingProfiles"));
        QTRY_VERIFY(button && button->isVisible() && button->isEnabled());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(button));
        QTRY_VERIFY(!choice->property("visible").toBool());
    } else {
        exerciseCancelProfileImportChoice(choice, window);
        QVERIFY(!QTest::currentTestFailed());
    }
    QCOMPARE(copies.count(), 0);
    QCOMPARE(skips.count(), skip ? 1 : 0);
    QCOMPARE(rejected.count(), skip ? 0 : 1);
    QCOMPARE(profiles.active(), QStringLiteral("car"));
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    const auto after = profileIds(profiles);
    if (skip) {
        auto expected = before;
        expected.append(QStringLiteral("winter_bike"));
        std::sort(expected.begin(), expected.end());
        QCOMPARE(after, expected);
        QVERIFY(!after.contains(QStringLiteral("car_1")));
    } else {
        QCOMPARE(after, before);
    }
    QVERIFY(!settings.contains(QStringLiteral("profiles/androidPreferences/car_1")));
    QCOMPARE(settings.contains(QStringLiteral("profiles/androidPreferences/winter_bike")), skip);
}

static void createCommutingProfile(ApplicationProfiles &profiles, QSettings &settings, QString &id)
{
    profiles.setActive(QStringLiteral("bicycle"));
    profiles.setDistanceUnit(UnitFormatter::MilesYards);
    settings.setValue(QStringLiteral("map/appearance/bicycle/style"), QStringLiteral("topo"));
    settings.setValue(QStringLiteral("recording/live/bicycle"), QVariantMap{{"enabled", true}});
    QVERIFY(profiles.createProfile(QStringLiteral("unknown"), QStringLiteral("Test")).isEmpty());
    id = profiles.createProfile(QStringLiteral("bicycle"), QStringLiteral(" Commuting "));
    QCOMPARE(id, QStringLiteral("bicycle_1"));
    QVERIFY(profiles.createProfile(QStringLiteral("bicycle"), QStringLiteral("commuting")).isEmpty());
    QVERIFY(!profiles.renameProfile(QStringLiteral("bicycle"), QStringLiteral("Other")));
    QVERIFY(!profiles.removeProfile(QStringLiteral("bicycle")));
    profiles.setActive(id);
    QCOMPARE(profiles.routingProfile(), QStringLiteral("bicycle"));
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesYards);
    QCOMPARE(settings.value(QStringLiteral("map/appearance/bicycle_1/style")).toString(), QStringLiteral("topo"));
    QVERIFY(!settings.contains(QStringLiteral("recording/live/bicycle_1")));
}

void ProfileArchiveGuiTest::managesCustomApplicationProfiles()
{
    const QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("settings.ini"));
    QSettings settings(path, QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QString id;
    createCommutingProfile(profiles, settings, id);
    if (QTest::currentTestFailed())
        return;
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    profiles.setStartup(id);
    profiles.setRememberLast(true);
    QVERIFY(profiles.renameProfile(id, QStringLiteral("Weekday commute")));
    const auto icon = QStringLiteral("ic_action_motorcycle_dark");
    const QColor tint(QStringLiteral("#eb445d"));
    QVERIFY(!profiles.updateProfileAppearance(id, QStringLiteral("../untrusted"), tint));
    QVERIFY(!profiles.updateProfileAppearance(id, icon, QColor()));
    QVERIFY(!profiles.updateProfileAppearance(QStringLiteral("unknown"), icon, tint));
    QVERIFY(profiles.updateProfileAppearance(id, icon, tint));
    const auto archive = directory.filePath(QStringLiteral("commute.osf"));
    QVERIFY(profiles.exportProfile(QUrl::fromLocalFile(archive)).isEmpty());
    const auto exported = ProfileArchive::read(archive);
    QVERIFY(exported);
    QCOMPARE(exported->size(), 1);
    QCOMPARE(exported->first().modeMetadata.value(QStringLiteral("iconName")).toString(), icon);
    QCOMPARE(exported->first().modeMetadata.value(QStringLiteral("customIconColor")).toInt(),
             static_cast<qint32>(tint.rgba()));
    settings.sync();

    QSettings reopened(path, QSettings::IniFormat);
    ApplicationProfiles restored(reopened);
    QCOMPARE(restored.active(), id);
    QCOMPARE(restored.startup(), id);
    const auto modes = restored.profiles();
    const auto mode = std::find_if(modes.cbegin(), modes.cend(), [&id](const QVariant &entry) {
        const auto mode = entry.toMap();
        return mode.value("id") == id && mode.value("label") == QStringLiteral("Weekday commute");
    });
    QVERIFY(mode != modes.cend());
    QCOMPARE(mode->toMap().value(QStringLiteral("iconId")).toString(), icon);
    QCOMPARE(mode->toMap().value(QStringLiteral("color")).value<QColor>(), tint);
    QVERIFY(restored.removeProfile(id));
    QCOMPARE(restored.active(), QStringLiteral("default"));
    QCOMPARE(restored.startup(), QStringLiteral("default"));
    QVERIFY(!reopened.contains(QStringLiteral("map/appearance/bicycle_1/style")));
    QCOMPARE(reopened.value(QStringLiteral("profiles/lastUsed")).toString(), QStringLiteral("default"));
    restored.setActive(QStringLiteral("bicycle"));
    QCOMPARE(restored.distanceUnit(), UnitFormatter::MilesYards);
    QVERIFY(!restored.removeProfile(id));
}

void ProfileArchiveGuiTest::editsApplicationProfilesWithTouch()
{
    using namespace MapViewTestSupport;
    const QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setActive(QStringLiteral("bicycle"));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 400}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);

    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        if (window->grabWindow().isNull())
            return false;
        const auto position = sceneCenter(item);
        if (!QRect(QPoint(), window->size()).contains(position))
            return false;
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        return true;
    };
    auto *create = sceneItem(window->contentItem(), QStringLiteral("createApplicationProfile"));
    QTRY_VERIFY(create && create->isVisible());
    window->grabWindow();
    QVERIFY(tap(create));

    auto *editor = window->findChild<QObject *>(QStringLiteral("editApplicationProfileDialog"));
    QVERIFY(editor);
    QTRY_VERIFY(editor->property("opened").toBool());
    auto *name = sceneItem(window->contentItem(), QStringLiteral("applicationProfileName"));
    auto *save = sceneItem(window->contentItem(), QStringLiteral("saveApplicationProfile"));
    QTRY_VERIFY(name && name->hasActiveFocus() && save && save->isVisible());
    auto *source = sceneItem(window->contentItem(), QStringLiteral("newApplicationProfileSource"));
    QVERIFY(source);
    QCOMPARE(source->property("currentValue").toString(), QStringLiteral("bicycle"));
    const auto profilesList = profiles.profiles();
    const auto bicycle = std::find_if(profilesList.cbegin(), profilesList.cend(), [](const auto &entry) {
        return entry.toMap().value(QStringLiteral("id")).toString() == QStringLiteral("bicycle");
    });
    QVERIFY(bicycle != profilesList.cend());
    name->setProperty("text", bicycle->toMap().value(QStringLiteral("label")).toString());
    QTRY_VERIFY(save->isEnabled());
    QVERIFY(tap(save));
    QTRY_VERIFY(editor->property("invalidName").toBool());
    name->setProperty("text", QStringLiteral("Weekday rides"));
    QVERIFY(tap(save));
    QTRY_COMPARE(profiles.active(), QStringLiteral("bicycle_1"));
    QTRY_VERIFY(!editor->property("visible").toBool());

    auto *rename = sceneItem(window->contentItem(), QStringLiteral("renameApplicationProfile"));
    QTRY_VERIFY(rename && rename->isVisible());
    window->grabWindow();
    QVERIFY(tap(rename));
    QTRY_VERIFY(editor->property("opened").toBool());
    QCOMPARE(name->property("text").toString(), QStringLiteral("Weekday rides"));
    name->setProperty("text", QStringLiteral("Weekend rides"));
    QVERIFY(tap(save));
    QTRY_VERIFY(!editor->property("visible").toBool());

    auto *editAppearance = sceneItem(window->contentItem(), QStringLiteral("editProfileAppearance"));
    QTRY_VERIFY(editAppearance && editAppearance->isVisible());
    QVERIFY(tap(editAppearance));
    auto *appearance = window->findChild<QObject *>(QStringLiteral("profileAppearanceDialog"));
    QVERIFY(appearance);
    QTRY_VERIFY(appearance->property("opened").toBool());
    auto *iconChoice = sceneItem(window->contentItem(), QStringLiteral("profileAppearanceIcon"));
    QTRY_VERIFY(iconChoice && iconChoice->isVisible());
    auto *radiusChoice = sceneItem(window->contentItem(), QStringLiteral("profileLocationRadiusVisibility"));
    QTRY_VERIFY(radiusChoice && radiusChoice->isVisible());
    QCOMPARE(appearance->property("locationRadiusVisibility").toInt(), 3);
    QVERIFY(tap(radiusChoice));
    QTest::keyClick(window, Qt::Key_Home);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(appearance->property("locationRadiusVisibility").toInt(), 0);
    auto *iconPopup = iconChoice->property("popup").value<QObject *>();
    QVERIFY(iconPopup);
    const auto selectGlobe = [&] {
        QVERIFY(tap(iconChoice));
        QTRY_VERIFY(iconPopup->property("opened").toBool());
        auto *choices = iconPopup->property("contentItem").value<QQuickItem *>();
        QVERIFY(choices);
        auto *globe = sceneItem(choices, QStringLiteral("profileAppearanceIcon-ic_world_globe_dark"));
        QTRY_VERIFY(globe && globe->isVisible());
        QVERIFY(tap(globe));
        QTRY_VERIFY(!iconPopup->property("visible").toBool());
    };
    selectGlobe();
    QVERIFY(!QTest::currentTestFailed());
    QTRY_COMPARE(appearance->property("iconId").toString(), QStringLiteral("ic_world_globe_dark"));
    auto *cancelAppearance = sceneItem(window->contentItem(), QStringLiteral("cancelProfileAppearance"));
    QTRY_VERIFY(cancelAppearance && cancelAppearance->isVisible());
    QVERIFY(tap(cancelAppearance));
    QTRY_VERIFY(!appearance->property("visible").toBool());
    auto *activeIcon = sceneItem(window->contentItem(), QStringLiteral("activeProfileIcon"));
    QVERIFY(activeIcon);
    QVERIFY(activeIcon->property("source").toString().endsWith(QStringLiteral("/ic_action_bicycle_dark.svg")));

    QVERIFY(tap(editAppearance));
    QTRY_VERIFY(appearance->property("opened").toBool());
    QCOMPARE(appearance->property("locationRadiusVisibility").toInt(), 3);
    QTRY_COMPARE(iconChoice->property("currentValue").toString(), QStringLiteral("ic_action_bicycle_dark"));
    QVERIFY(tap(radiusChoice));
    QTest::keyClick(window, Qt::Key_Home);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(appearance->property("locationRadiusVisibility").toInt(), 1);
    selectGlobe();
    QVERIFY(!QTest::currentTestFailed());
    QTRY_COMPARE(appearance->property("iconId").toString(), QStringLiteral("ic_world_globe_dark"));
    auto *saveAppearance = sceneItem(window->contentItem(), QStringLiteral("saveProfileAppearance"));
    QTRY_VERIFY(saveAppearance && saveAppearance->isVisible());
    saveScreenshot(window, QStringLiteral("phone-profile-appearance-editor.png"));
    QVERIFY(tap(saveAppearance));
    QTRY_VERIFY(!appearance->property("visible").toBool());
    QTRY_VERIFY(activeIcon->property("source").toString().endsWith(QStringLiteral("/ic_world_globe_dark.svg")));
    QVERIFY(tap(editAppearance));
    QTRY_VERIFY(appearance->property("opened").toBool());
    QCOMPARE(appearance->property("locationRadiusVisibility").toInt(), 1);
    QTRY_COMPARE(iconChoice->property("currentValue").toString(), QStringLiteral("ic_world_globe_dark"));
    QVERIFY(tap(cancelAppearance));
    QTRY_VERIFY(!appearance->property("visible").toBool());

    auto *remove = sceneItem(window->contentItem(), QStringLiteral("removeApplicationProfile"));
    QTRY_VERIFY(remove && remove->isVisible());
    window->grabWindow();
    QVERIFY(tap(remove));
    auto *confirm = window->findChild<QObject *>(QStringLiteral("confirmApplicationProfileRemoval"));
    QVERIFY(confirm);
    QTRY_VERIFY(confirm->property("visible").toBool());
    auto *removeButton = sceneItem(window->contentItem(), QStringLiteral("deleteApplicationProfile"));
    QTRY_VERIFY(removeButton && removeButton->isVisible());
    QCOMPARE(confirm->property("profileName").toString(), QStringLiteral("Weekend rides"));
    saveScreenshot(window, QStringLiteral("phone-delete-profile.png"));
    QVERIFY(tap(removeButton));
    QTRY_COMPARE(profiles.active(), QStringLiteral("default"));
    QTRY_VERIFY(!confirm->property("visible").toBool());
}
