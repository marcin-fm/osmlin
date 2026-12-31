#include "ProfileArchiveGuiTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"

#include "settings/ApplicationProfiles.h"
#include "settings/AndroidProfilePreferences.h"
#include "fixtures/MapDownloadFixtures.h"
#include "location/MapLocation.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "routing/NavigationInfo.h"
#include "backup/ProfileArchive.h"
#include "routing/RoutePlanner.h"
#include "tracks/Tracks.h"
#include "tracks/recording/TrackRecorder.h"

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
            "save_global_track_interval":"30000",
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
    {
        QSettings existing(directory.filePath(QStringLiteral("existing-import.ini")), QSettings::IniFormat);
        const QJsonObject oldRaw{{"save_track_interval", "12000"}, {"save_global_track_interval", "30000"}};
        existing.setValue(QStringLiteral("profiles/androidPreferences/car"), QJsonDocument(oldRaw).toJson(QJsonDocument::Compact));
        existing.setValue(QStringLiteral("recording/options/car"), QVariantMap{{"interval", 12}});
        ApplicationProfiles upgraded(existing);
        QVERIFY(upgraded.importProfiles(QUrl::fromLocalFile(path)).isEmpty());
        QCOMPARE(existing.value(QStringLiteral("recording/options/car")).toMap().value("interval").toInt(), 12);
        QCOMPARE(existing.value(QStringLiteral("recording/options/car_1")).toMap().value("interval").toInt(), 30);
        QCOMPARE(AndroidProfilePreferences::exportPreferences(existing, QStringLiteral("car"))
                     .value("save_global_track_interval").toString(), QStringLiteral("30000"));
    }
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

void ProfileArchiveGuiTest::roundTripsViewAngleVisibility()
{
    const QList<QByteArray> values{"OFF", "RESTING", "NAVIGATION", "RESTING_NAVIGATION", ""};
    for (int i = 0; i < values.size(); ++i) {
        const QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto input = directory.filePath(QStringLiteral("input.osf"));
        const QByteArray prefs = values[i].isEmpty()
            ? QByteArray("{}")
            : QByteArray("{\"view_angle_visibility\":\"") + values[i] + "\"}";
        const QByteArray items = QByteArray("{\"version\":3,\"items\":[{\"type\":\"PROFILE\","
                                             "\"appMode\":{\"stringKey\":\"car\",\"routingProfile\":\"CAR\"},"
                                             "\"file\":\"/profile_car.json\"}]}");
        QVERIFY(MapDownloadFixtures::writeFile(input, MapDownloadFixtures::archiveBytes({
            {"input.osf/items.json", items}, {"input.osf/profile_car.json", prefs}
        })));
        QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        MapView map;
        const MapSession session(map, settings, &profiles);
        QVERIFY(profiles.importProfiles(QUrl::fromLocalFile(input)).isEmpty());
        profiles.setActive(QStringLiteral("car_1"));
        const int expected = values[i].isEmpty() ? 1 : i;
        QCOMPARE(map.viewAngleVisibility(), expected);
        const auto output = directory.filePath(QStringLiteral("output.osf"));
        QVERIFY(profiles.exportProfile(QUrl::fromLocalFile(output)).isEmpty());
        const auto archive = ProfileArchive::read(output);
        QVERIFY(archive && archive->size() == 1);
        const auto exported = archive->first().preferences.value("view_angle_visibility");
        if (values[i].isEmpty())
            QVERIFY(exported.isUndefined() || exported.toString() == QStringLiteral("RESTING"));
        else
            QCOMPARE(exported.toString(), QString::fromLatin1(values[i]));
        QVERIFY(profiles.importProfiles(QUrl::fromLocalFile(output)).isEmpty());
        profiles.setActive(QStringLiteral("car_1_1"));
        QCOMPARE(map.viewAngleVisibility(), expected);
    }
}

void ProfileArchiveGuiTest::importsAndroidProfiles()
{
    const QTemporaryDir directory;
    // Unknown or legacy navigation intervals are never treated as manual.
    {
        QSettings isolated(directory.filePath(QStringLiteral("intervals.ini")), QSettings::IniFormat);
        const QString id = QStringLiteral("synthetic");
        const QString optionsKey = QStringLiteral("recording/options/") + id;
        const QString rawKey = QStringLiteral("profiles/androidPreferences/") + id;
        const QJsonObject raw{{"save_track_interval", "12000"},
                              {"save_global_track_interval", "1500"},
                              {"future", "untouched"}};
        isolated.setValue(optionsKey, QVariantMap{{"interval", 17}, {"distance", 4}});
        isolated.setValue(rawKey, QJsonDocument(raw).toJson(QJsonDocument::Compact));
        AndroidProfilePreferences::restore(isolated, id, raw);
        auto exported = AndroidProfilePreferences::exportPreferences(isolated, id);
        QCOMPARE(exported.value("save_track_interval"), raw.value("save_track_interval"));
        QCOMPARE(exported.value("save_global_track_interval"), raw.value("save_global_track_interval"));
        auto options = isolated.value(optionsKey).toMap();
        options.insert(QStringLiteral("distance"), 9);
        isolated.setValue(optionsKey, options);
        isolated.sync();
        QSettings reopened(isolated.fileName(), QSettings::IniFormat);
        AndroidProfilePreferences::restore(reopened, id, raw, true);
        exported = AndroidProfilePreferences::exportPreferences(reopened, id);
        QCOMPARE(exported.value("save_global_track_interval"), raw.value("save_global_track_interval"));
        {
            ApplicationProfiles localProfiles(reopened);
            // Use the active default profile for the real recorder edit path.
            const auto active = localProfiles.active();
            const auto activeOptionsKey = QStringLiteral("recording/options/") + active;
            const auto activeRawKey = QStringLiteral("profiles/androidPreferences/") + active;
            reopened.setValue(activeOptionsKey, reopened.value(optionsKey));
            reopened.setValue(activeRawKey, reopened.value(rawKey));
            Tracks tracks(directory.filePath(QStringLiteral("synthetic-tracks")));
            MapLocation location(new MapViewTestSupport::TestPositionSource);
            TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("synthetic.sqlite")),
                                   &reopened, &localProfiles);
            QVERIFY(recorder.setOptions(17, 7, 50, 0)); // Unrelated edit preserves the raw interval.
            QCOMPARE(AndroidProfilePreferences::exportPreferences(reopened, active).value("save_global_track_interval"),
                     raw.value("save_global_track_interval"));
            QVERIFY(recorder.setOptions(45, 7, 50, 0));
            QCOMPARE(AndroidProfilePreferences::exportPreferences(reopened, active).value("save_global_track_interval").toString(),
                     QStringLiteral("45000"));
            QVERIFY(recorder.setOptions(17, 7, 50, 0));
            reopened.sync();
            QSettings afterRestart(reopened.fileName(), QSettings::IniFormat);
            AndroidProfilePreferences::restore(afterRestart, active, raw, true);
            exported = AndroidProfilePreferences::exportPreferences(afterRestart, active);
            QCOMPARE(exported.value("save_global_track_interval").toString(), QStringLiteral("17000"));
            const QJsonObject replacement{{"save_global_track_interval", "2500"}};
            afterRestart.setValue(activeRawKey, QJsonDocument(replacement).toJson(QJsonDocument::Compact));
            AndroidProfilePreferences::restore(afterRestart, active, replacement);
            QCOMPARE(AndroidProfilePreferences::exportPreferences(afterRestart, active).value("save_global_track_interval"),
                     replacement.value("save_global_track_interval"));
        }
        QCOMPARE(exported.value("save_track_interval"), raw.value("save_track_interval"));
        QCOMPARE(exported.value("future").toString(), QStringLiteral("untouched"));
        QSettings reimport(directory.filePath(QStringLiteral("intervals-reimport.ini")), QSettings::IniFormat);
        AndroidProfilePreferences::restore(reimport, id, exported);
        QCOMPARE(reimport.value(optionsKey).toMap().value("interval").toInt(), 17);
        QSettings legacy(directory.filePath(QStringLiteral("legacy.ini")), QSettings::IniFormat);
        const QJsonObject legacyRaw{{"save_track_interval", "12000"}, {"unknown", "keep"}};
        legacy.setValue(rawKey, QJsonDocument(legacyRaw).toJson(QJsonDocument::Compact));
        AndroidProfilePreferences::restore(legacy, id, legacyRaw);
        QVERIFY(!legacy.value(optionsKey).toMap().contains(QStringLiteral("interval")));
        QCOMPARE(AndroidProfilePreferences::exportPreferences(legacy, id).value("save_track_interval"),
                 legacyRaw.value("save_track_interval"));
        QSettings manualOnly(directory.filePath(QStringLiteral("manual.ini")), QSettings::IniFormat);
        const QJsonObject manualRaw{{"save_global_track_interval", "30000"}};
        manualOnly.setValue(rawKey, QJsonDocument(manualRaw).toJson(QJsonDocument::Compact));
        AndroidProfilePreferences::restore(manualOnly, id, manualRaw);
        QCOMPARE(manualOnly.value(optionsKey).toMap().value("interval").toInt(), 30);
        const auto manualExport = AndroidProfilePreferences::exportPreferences(manualOnly, id);
        QCOMPARE(manualExport.value("save_global_track_interval"), manualRaw.value("save_global_track_interval"));
        QVERIFY(manualExport.value("save_track_interval").isUndefined());
        QSettings neither(directory.filePath(QStringLiteral("neither.ini")), QSettings::IniFormat);
        AndroidProfilePreferences::restore(neither, id, {});
        QVERIFY(!neither.contains(optionsKey));
        QVERIFY(AndroidProfilePreferences::exportPreferences(neither, id).value("save_global_track_interval").isUndefined());
        for (const int existing : {12, 45}) {
            const auto file = directory.filePath(QStringLiteral("upgrade-%1.ini").arg(existing));
            QSettings upgrade(file, QSettings::IniFormat);
            const QJsonObject oldRaw{{"save_track_interval", "12000"},
                                     {"save_global_track_interval", "30000"},
                                     {"unknown", "keep"}};
            upgrade.setValue(rawKey, QJsonDocument(oldRaw).toJson(QJsonDocument::Compact));
            upgrade.setValue(optionsKey, QVariantMap{{"interval", existing}, {"distance", 7}});
            AndroidProfilePreferences::restore(upgrade, id, oldRaw, true);
            QCOMPARE(upgrade.value(optionsKey).toMap().value("interval").toInt(), existing);
            QCOMPARE(AndroidProfilePreferences::exportPreferences(upgrade, id).value("save_global_track_interval"),
                     oldRaw.value("save_global_track_interval"));
            upgrade.sync();
            QSettings restarted(file, QSettings::IniFormat);
            AndroidProfilePreferences::restore(restarted, id, oldRaw, true);
            const auto preserved = AndroidProfilePreferences::exportPreferences(restarted, id);
            QCOMPARE(preserved.value("save_track_interval"), oldRaw.value("save_track_interval"));
            QCOMPARE(preserved.value("save_global_track_interval"), oldRaw.value("save_global_track_interval"));
            QCOMPARE(preserved.value("unknown"), oldRaw.value("unknown"));
            const auto active = QStringLiteral("car");
            const auto activeOptionsKey = QStringLiteral("recording/options/") + active;
            const auto activeRawKey = QStringLiteral("profiles/androidPreferences/") + active;
            restarted.setValue(activeOptionsKey, restarted.value(optionsKey));
            restarted.setValue(activeRawKey, restarted.value(rawKey));
            ApplicationProfiles upgradeProfiles(restarted);
            upgradeProfiles.setActive(active);
            QCOMPARE(upgradeProfiles.active(), active);
            Tracks upgradeTracks(directory.filePath(QStringLiteral("upgrade-tracks-%1").arg(existing)));
            MapLocation upgradeLocation(new MapViewTestSupport::TestPositionSource);
            TrackRecorder upgradeRecorder(upgradeTracks, upgradeLocation,
                                          directory.filePath(QStringLiteral("upgrade-%1.sqlite").arg(existing)),
                                          &restarted, &upgradeProfiles);
            QVERIFY(upgradeRecorder.setOptions(60, 7, 50, 0));
            QCOMPARE(AndroidProfilePreferences::exportPreferences(restarted, active)
                         .value("save_global_track_interval").toString(), QStringLiteral("60000"));
            AndroidProfilePreferences::restore(restarted, id, oldRaw);
            QCOMPARE(restarted.value(optionsKey).toMap().value("interval").toInt(), 30);
            QCOMPARE(restarted.value(optionsKey).toMap().value("distance").toInt(), 7);
        }
        for (const bool fresh : {true, false}) {
            const auto file = directory.filePath(QStringLiteral("supported-%1.ini").arg(fresh));
            QSettings supported(file, QSettings::IniFormat);
            const QJsonObject supportedRaw{{"save_track_interval", "12000"}, {"save_global_track_interval", "30000"}};
            const auto profile = QStringLiteral("car");
            const auto key = QStringLiteral("recording/options/") + profile;
            supported.setValue(QStringLiteral("profiles/androidPreferences/") + profile,
                               QJsonDocument(supportedRaw).toJson(QJsonDocument::Compact));
            if (!fresh)
                supported.setValue(key, QVariantMap{{"interval", 30}});
            AndroidProfilePreferences::restore(supported, profile, supportedRaw, !fresh);
            {
                ApplicationProfiles profiles(supported);
                profiles.setActive(profile);
                Tracks tracks(directory.filePath(QStringLiteral("supported-tracks-%1").arg(fresh)));
                MapLocation location(new MapViewTestSupport::TestPositionSource);
                TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("supported-%1.sqlite").arg(fresh)),
                                       &supported, &profiles);
                QCOMPARE(recorder.interval(), 30);
                QVERIFY(recorder.setOptions(45, recorder.minimumDistance(), recorder.maximumAccuracy(), recorder.minimumSpeed()));
            }
            supported.sync();
            QSettings restarted(file, QSettings::IniFormat);
            ApplicationProfiles reopened(restarted);
            const auto result = AndroidProfilePreferences::exportPreferences(restarted, profile);
            QCOMPARE(result.value("save_track_interval").toString(), QStringLiteral("12000"));
            QCOMPARE(result.value("save_global_track_interval").toString(), QStringLiteral("45000"));
        }
    }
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
        QCOMPARE(recording.value(QStringLiteral("interval")).toInt(), 30);
        QCOMPARE(recording.value(QStringLiteral("distance")).toInt(), 5);
        QCOMPARE(recording.value(QStringLiteral("accuracy")).toInt(), 25);
        recording.insert(QStringLiteral("interval"), 45);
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
        QCOMPARE(car.preferences.value("save_track_interval").toString(), QStringLiteral("12000"));
        QCOMPARE(car.preferences.value("save_global_track_interval").toString(), QStringLiteral("45000"));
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
                     .value(QStringLiteral("interval")).toInt(), 45);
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
