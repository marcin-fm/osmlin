#include "mapview/backup/ProfileArchiveGuiTest.h"
#include "mapview/TestSupport.h"

#include "settings/ApplicationProfiles.h"
#include "backup/ProfileArchive.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

static void createCommutingProfile(ApplicationProfiles &profiles, QSettings &settings, QString &id)
{
    profiles.setActive(QStringLiteral("bicycle"));
    profiles.setDistanceUnit(UnitFormatter::MilesYards);
    profiles.setSystemScreenTimeout(true);
    profiles.setScreenWakeInstructions(true);
    profiles.setScreenWakeSeconds(30);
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
    QVERIFY(profiles.systemScreenTimeout());
    QVERIFY(profiles.screenWakeInstructions());
    QCOMPARE(profiles.screenWakeSeconds(), 30);
    profiles.setSystemScreenTimeout(false);
    profiles.setScreenWakeInstructions(false);
    profiles.setScreenWakeSeconds(5);
    profiles.setActive(QStringLiteral("bicycle"));
    QVERIFY(profiles.systemScreenTimeout());
    QVERIFY(profiles.screenWakeInstructions());
    QCOMPARE(profiles.screenWakeSeconds(), 30);
    profiles.setActive(id);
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
    QVERIFY(!restored.systemScreenTimeout());
    QVERIFY(!restored.screenWakeInstructions());
    QCOMPARE(restored.screenWakeSeconds(), 5);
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
    QVERIFY(!reopened.contains(QStringLiteral("profiles/bicycle_1/screenWake/seconds")));
    QCOMPARE(reopened.value(QStringLiteral("profiles/lastUsed")).toString(), QStringLiteral("default"));
    restored.setActive(QStringLiteral("bicycle"));
    QCOMPARE(restored.distanceUnit(), UnitFormatter::MilesYards);
    QVERIFY(restored.systemScreenTimeout());
    QVERIFY(restored.screenWakeInstructions());
    QCOMPARE(restored.screenWakeSeconds(), 30);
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
    const QColor initialTint = appearance->property("tint").value<QColor>();
    auto *chooseColor = sceneItem(window->contentItem(), QStringLiteral("chooseProfileColor"));
    QTRY_VERIFY(chooseColor && chooseColor->isVisible());
    QVERIFY(tap(chooseColor));
    auto *colorDialog = window->findChild<QObject *>(QStringLiteral("compactColorDialog"));
    QTRY_VERIFY(colorDialog && colorDialog->property("opened").toBool());
    auto *red = sceneItem(window->contentItem(), QStringLiteral("compactColorRed"));
    QVERIFY(red);
    red->setProperty("value", initialTint.red() == 42 ? 43 : 42);
    QVERIFY(QMetaObject::invokeMethod(colorDialog, "reject"));
    QTRY_VERIFY(!colorDialog->property("visible").toBool());
    QCOMPARE(appearance->property("tint").value<QColor>(), initialTint);
    QVERIFY(tap(chooseColor));
    QTRY_VERIFY(colorDialog->property("opened").toBool());
    red->setProperty("value", initialTint.red() == 42 ? 43 : 42);
    QVERIFY(QMetaObject::invokeMethod(colorDialog, "accept"));
    QTRY_VERIFY(!colorDialog->property("visible").toBool());
    const QColor changedTint = appearance->property("tint").value<QColor>();
    QVERIFY(changedTint != initialTint);
    QCOMPARE(changedTint.alpha(), initialTint.alpha());
    auto *iconChoice = sceneItem(window->contentItem(), QStringLiteral("profileAppearanceIcon"));
    QTRY_VERIFY(iconChoice && iconChoice->isVisible());
    auto *radiusChoice = sceneItem(window->contentItem(), QStringLiteral("profileLocationRadiusVisibility"));
    QTRY_VERIFY(radiusChoice && radiusChoice->isVisible());
    auto *angleChoice = sceneItem(window->contentItem(), QStringLiteral("profileViewAngleVisibility"));
    QTRY_VERIFY(angleChoice && angleChoice->isVisible());
    QCOMPARE(appearance->property("viewAngleVisibility").toInt(), 1);
    QVERIFY(tap(angleChoice));
    QTest::keyClick(window, Qt::Key_Home);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(appearance->property("viewAngleVisibility").toInt(), 0);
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
    QCOMPARE(appearance->property("viewAngleVisibility").toInt(), 1);
    QTRY_COMPARE(iconChoice->property("currentValue").toString(), QStringLiteral("ic_action_bicycle_dark"));
    QCOMPARE(appearance->property("tint").value<QColor>(), initialTint);
    QVERIFY(tap(radiusChoice));
    QTest::keyClick(window, Qt::Key_Home);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(appearance->property("locationRadiusVisibility").toInt(), 1);
    QVERIFY(tap(angleChoice));
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(appearance->property("viewAngleVisibility").toInt(), 3);
    selectGlobe();
    QVERIFY(!QTest::currentTestFailed());
    QTRY_COMPARE(appearance->property("iconId").toString(), QStringLiteral("ic_world_globe_dark"));
    QVERIFY(tap(chooseColor));
    QTRY_VERIFY(colorDialog->property("opened").toBool());
    red->setProperty("value", initialTint.red() == 42 ? 43 : 42);
    QVERIFY(QMetaObject::invokeMethod(colorDialog, "accept"));
    auto *saveAppearance = sceneItem(window->contentItem(), QStringLiteral("saveProfileAppearance"));
    QTRY_VERIFY(saveAppearance && saveAppearance->isVisible());
    saveScreenshot(window, QStringLiteral("phone-profile-appearance-editor.png"));
    QVERIFY(tap(saveAppearance));
    QTRY_VERIFY(!appearance->property("visible").toBool());
    QTRY_VERIFY(activeIcon->property("source").toString().endsWith(QStringLiteral("/ic_world_globe_dark.svg")));
    QVERIFY(tap(editAppearance));
    QTRY_VERIFY(appearance->property("opened").toBool());
    QCOMPARE(appearance->property("locationRadiusVisibility").toInt(), 1);
    QCOMPARE(appearance->property("viewAngleVisibility").toInt(), 3);
    QCOMPARE(appearance->property("tint").value<QColor>(), changedTint);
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
