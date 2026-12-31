#include "PreferencesTest.h"
#include "ProfilesTestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/desktop/DesktopDrawer.h"
#include "backup/CloudBackup.h"
#include "backup/PlaceBackup.h"
#include "places/Favorites.h"
#include "settings/ApplicationProfiles.h"
#include "storage/StorageLocation.h"
#include "tracks/Tracks.h"

#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace MapViewTestSupport;

void PreferencesTest::globalSettingsWithoutProfiles()
{
    QQmlApplicationEngine engine;
    QSignalSpy warnings(&engine, &QQmlEngine::warnings);
    QVERIFY(warnings.isValid());
    QQmlComponent component(&engine);
    component.setData(R"(
import QtQuick
import QtQuick.Controls
import Osmlin
ApplicationWindow {
    width: 390
    height: 720
    visible: true
    GlobalPreferencesPage {
        objectName: "page"
        anchors.fill: parent
        profiles: null
        storageAvailable: true
    }
}
)", QUrl(QStringLiteral("qrc:/nullProfilesFixture.qml")));
    std::unique_ptr<QObject> window(component.create());
    QVERIFY2(window, qPrintable(component.errorString()));
    auto *page = window->findChild<QObject *>(QStringLiteral("page"));
    QVERIFY(page);
    auto *startup = page->findChild<QObject *>(QStringLiteral("globalSettingsStartupEditor"));
    auto *language = page->findChild<QObject *>(QStringLiteral("globalSettingsLanguage"));
    auto *storage = page->findChild<QObject *>(QStringLiteral("globalSettingsStorage"));
    auto *history = page->findChild<QObject *>(QStringLiteral("globalSettingsHistory"));
    auto *sheet = page->findChild<QObject *>(QStringLiteral("profileStartupSheet"));
    QVERIFY(startup && language && storage && history && sheet);
    QVERIFY(!startup->property("visible").toBool());
    QVERIFY(!sheet->property("visible").toBool());
    QVERIFY(language->property("visible").toBool());
    QVERIFY(storage->property("visible").toBool());
    QVERIFY(!history->property("visible").toBool());
    QSignalSpy languageRequested(page, SIGNAL(languageRequested()));
    QSignalSpy storageRequested(page, SIGNAL(storageRequested()));
    QSignalSpy historyRequested(page, SIGNAL(historyRequested()));
    QVERIFY(QMetaObject::invokeMethod(language, "clicked"));
    QVERIFY(QMetaObject::invokeMethod(storage, "clicked"));
    QCOMPARE(languageRequested.count(), 1);
    QCOMPARE(storageRequested.count(), 1);
    QVERIFY(page->setProperty("historyAvailable", true));
    QVERIFY(history->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(history, "clicked"));
    QCOMPARE(historyRequested.count(), 1);
    QVERIFY(page->setProperty("historyAvailable", false));
    QVERIFY(!history->property("visible").toBool());
    QTest::qWait(100);
    QCOMPARE(warnings.count(), 0);
}

void PreferencesTest::opensSettingsLanding_data()
{
    QTest::addColumn<bool>("compact");
    QTest::newRow("phone") << true;
    QTest::newRow("desktop") << false;
}

namespace {
template<typename Item, typename Activate>
void openSettingsFromDrawer(QQuickWindow *window, QObject *drawer, QPointingDevice *touch,
                            bool compact, const Item &item, const Activate &activate)
{
    auto *action = window->findChild<QObject *>(QStringLiteral("settingsAction"));
    QVERIFY(action);
    if (compact) {
        auto *menu = item("compactMapMenu");
        QVERIFY(menu && menu->isVisible());
        QVERIFY(activate(menu));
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
        QVERIFY(activate(row));
    } else {
        QQuickItem *menuHandle = nullptr;
        QTRY_VERIFY((menuHandle = desktopDrawerHandle(window, drawer)));
        QVERIFY(activate(menuHandle));
        auto *toolbarMenu = menuHandle->property("menu").value<QObject *>();
        QVERIFY(toolbarMenu);
        QTRY_VERIFY(toolbarMenu->property("opened").toBool());
        QQuickItem *settingsItem = nullptr;
        QTRY_VERIFY((settingsItem = desktopDrawerAction(window, action)));
        saveScreenshot(window, QStringLiteral("settings-desktop-menu.png"));
        QVERIFY(activate(settingsItem));
    }
}
}

void PreferencesTest::opensSettingsLanding()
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
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), compact ? 390 : 1280},
                                           {QStringLiteral("height"), compact ? 720 : 800},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                                           {QStringLiteral("placeBackup"), QVariant::fromValue(&localBackup)},
                                           {QStringLiteral("cloudBackup"), QVariant::fromValue(&cloud)}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QCOMPARE(drawer->property("isMenu").toBool(), !compact);
    auto *touch = QTest::createTouchDevice();
    const auto activate = [&](const QQuickItem *control) {
        if (!control || !control->isVisible() || !control->isEnabled()
            || control->width() <= 0 || control->height() <= 0
            || control->window() != window)
            return false;
        const auto point = sceneCenter(control);
        if (compact) {
            QTest::touchEvent(window, touch).press(0, point, window);
            QTest::touchEvent(window, touch).release(0, point, window);
        } else {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
        }
        return true;
    };
    openSettingsFromDrawer(window, drawer, touch, compact, item, activate);
    if (QTest::currentTestFailed())
        return;

    QTRY_VERIFY(item("settingsLandingPage") && item("settingsLandingPage")->isVisible());
    QVERIFY(profileLayersReady(window));
    saveScreenshot(window, compact ? QStringLiteral("settings-landing-phone.png")
                                   : QStringLiteral("settings-landing-desktop.png"));
    auto *selectedProfile = item("settingsSelectedProfile");
    QVERIFY(selectedProfile && item("settingsEnableProfile-car") && item("settingsGlobal")
            && item("settingsLocalBackup") && item("settingsCloud"));
    QCOMPARE(selectedProfile->property("text").toString(), QStringLiteral("Cycling"));
    QVERIFY(activate(selectedProfile));
    QTRY_VERIFY(item("profilesPage") && item("profilesPage")->isVisible());
    QCOMPARE(item("profilesPage")->property("title").toString(), QStringLiteral("Configure profile"));
    QVERIFY(!item("createApplicationProfile")->isVisible());
    QVERIFY(!item("enableProfile-car")->isVisible());
    QVERIFY(profileLayersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    QVERIFY(profileLayersReady(window));
    QTRY_VERIFY(item("settingsLandingPage") && item("settingsLandingPage")->isVisible());
    auto *profile = item("settingsEnableProfile-car");
    QVERIFY(profile);
    QCOMPARE(profiles.active(), QStringLiteral("bicycle"));

    // Editing an inactive profile must not activate it or change active units.
    QSignalSpy activeChanges(&profiles, &ApplicationProfiles::activeChanged);
    QSignalSpy unitChanges(&profiles, &ApplicationProfiles::unitsChanged);
    const auto activeAngle = profiles.angleUnit();
    const auto previousCarAngle = profiles.angleUnitForProfile(QStringLiteral("car"));
    auto *editCar = item("settingsEditProfile-car");
    QVERIFY(editCar);
    // Reach the inactive profile through normal keyboard traversal, not forced focus.
    for (int i = 0; i < 100 && window->activeFocusItem() != editCar; ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QCOMPARE(window->activeFocusItem(), editCar);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(item("profileTargetHub") && item("profileTargetHub")->isVisible());
    auto *generalEntry = item("profileTargetGeneralEntry");
    QVERIFY(generalEntry && generalEntry->isEnabled());
    QVERIFY(profileLayersReady(window));
    for (int i = 0; i < 100 && window->activeFocusItem() != generalEntry; ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QCOMPARE(window->activeFocusItem(), generalEntry);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(item("profileTargetGeneral") && item("profileTargetGeneral")->isVisible());
    auto *angleRow = item("profileTargetAngle");
    QVERIFY(angleRow && angleRow->isEnabled());
    QVERIFY(profileLayersReady(window));
    for (int i = 0; i < 100 && window->activeFocusItem() != angleRow; ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QCOMPARE(window->activeFocusItem(), angleRow);
    QTest::keyClick(window, Qt::Key_Space);
    auto *angleSheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
    QVERIFY(angleSheet);
    QTRY_VERIFY(angleSheet->property("opened").toBool());
    angleSheet->setProperty("selectedUnit", int(UnitFormatter::Mils));
    QVERIFY(QMetaObject::invokeMethod(angleSheet, "close"));
    QTRY_VERIFY(!angleSheet->property("visible").toBool());
    QCOMPARE(profiles.angleUnitForProfile(QStringLiteral("car")), previousCarAngle);
    QVERIFY(QMetaObject::invokeMethod(angleRow, "clicked"));
    QTRY_VERIFY(angleSheet->property("opened").toBool());
    angleSheet->setProperty("selectedUnit", int(UnitFormatter::Mils));
    QVERIFY(QMetaObject::invokeMethod(angleSheet, "unitApplied",
                                      Q_ARG(QString, QStringLiteral("Angle")),
                                      Q_ARG(int, int(UnitFormatter::Mils))));
    QCOMPARE(profiles.angleUnitForProfile(QStringLiteral("car")), int(UnitFormatter::Mils));
    QTRY_COMPARE(angleRow->property("currentUnit").toInt(), int(UnitFormatter::Mils));
    QCOMPARE(angleRow->property("text").toString(), QStringLiteral("Mils"));
    QVERIFY(QMetaObject::invokeMethod(angleSheet, "close"));
    QTRY_VERIFY(!angleSheet->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(angleRow, "clicked"));
    QTRY_VERIFY(angleSheet->property("opened").toBool());
    QCOMPARE(angleSheet->property("selectedUnit").toInt(), int(UnitFormatter::Mils));
    QVERIFY(QMetaObject::invokeMethod(angleSheet, "unitApplied",
                                      Q_ARG(QString, QStringLiteral("Angle")),
                                      Q_ARG(int, angleSheet->property("selectedUnit").toInt())));
    QCOMPARE(profiles.angleUnitForProfile(QStringLiteral("car")), int(UnitFormatter::Mils));
    QVERIFY(QMetaObject::invokeMethod(angleSheet, "close"));
    QTRY_VERIFY(!angleSheet->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(angleRow, "clicked"));
    QTRY_VERIFY(angleSheet->property("opened").toBool());
    angleSheet->setProperty("selectedUnit", int(UnitFormatter::CompassDegrees));
    QVERIFY(QMetaObject::invokeMethod(angleSheet, "close"));
    QTRY_VERIFY(!angleSheet->property("visible").toBool());
    QCOMPARE(profiles.angleUnitForProfile(QStringLiteral("car")), int(UnitFormatter::Mils));
    settings.sync();
    {
        QSettings reopenedSettings(settings.fileName(), QSettings::IniFormat);
        ApplicationProfiles reopened(reopenedSettings);
        QCOMPARE(reopened.angleUnitForProfile(QStringLiteral("car")), int(UnitFormatter::Mils));
    }
    QCOMPARE(profiles.active(), QStringLiteral("bicycle"));
    QCOMPARE(profiles.angleUnit(), activeAngle);
    QCOMPARE(activeChanges.count(), 0);
    QCOMPARE(unitChanges.count(), 0);
    // Availability changes invalidate an open editor and its pending choice.
    profiles.setAvailable(QStringLiteral("car"), false);
    QTRY_VERIFY(!angleSheet->property("visible").toBool());
    QVERIFY(!angleRow->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(angleSheet, "unitApplied",
                                      Q_ARG(QString, QStringLiteral("Angle")),
                                      Q_ARG(int, int(UnitFormatter::SignedDegrees))));
    QCOMPARE(profiles.angleUnitForProfile(QStringLiteral("car")), int(UnitFormatter::Mils));
    QVERIFY(QMetaObject::invokeMethod(item("profileTargetGeneral"), "closeRequested"));
    QVERIFY(profileLayersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("profileTargetHub"), "closeRequested"));
    QVERIFY(profileLayersReady(window));
    profiles.setAvailable(QStringLiteral("car"), true);

    QVERIFY(activate(item("settingsCloud")));
    QTRY_VERIFY(item("cloudBackupPage") && item("cloudBackupPage")->isVisible());
    QVERIFY(profileLayersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("cloudBackupPage"), "closeRequested"));
    QVERIFY(profileLayersReady(window));

    QVERIFY(activate(item("settingsGlobal")));
    QTRY_VERIFY(item("globalPreferencesPage") && item("globalPreferencesPage")->isVisible());
    QVERIFY(profileLayersReady(window));
    saveScreenshot(window, compact ? QStringLiteral("settings-global-phone.png")
                                   : QStringLiteral("settings-global-desktop.png"));
    QVERIFY(item("globalSettingsStorage")
            && item("globalSettingsLanguage"));
    QVERIFY(item("globalSettingsScope"));
    profiles.setStartup(QStringLiteral("bicycle"));
    profiles.setRememberLast(false);
    QVERIFY(activate(item("globalSettingsStartupEditor")));
    auto *startupSheet = window->findChild<QObject *>(QStringLiteral("profileStartupSheet"));
    QVERIFY(startupSheet);
    QTRY_VERIFY(startupSheet->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!startupSheet->property("opened").toBool());
    QCOMPARE(profiles.active(), QStringLiteral("bicycle"));
    QCOMPARE(profiles.startup(), QStringLiteral("bicycle"));
    QVERIFY(!profiles.rememberLast());
    QVERIFY(activate(item("globalSettingsStartupEditor")));
    QTRY_VERIFY(startupSheet->property("opened").toBool());
    auto *choices = qvariant_cast<QQuickItem *>(startupSheet->property("contentItem"));
    QVERIFY(choices);
    auto *car = sceneItem(choices, QStringLiteral("profileStartupChoice-car"));
    QVERIFY(activate(car));
    QTRY_VERIFY(!startupSheet->property("opened").toBool());
    QCOMPARE(profiles.startup(), QStringLiteral("car"));
    QVERIFY(!profiles.rememberLast());
    QCOMPARE(profiles.active(), QStringLiteral("bicycle"));
    QVERIFY(activate(item("globalSettingsStartupEditor")));
    QTRY_VERIFY(startupSheet->property("opened").toBool());
    car = sceneItem(choices, QStringLiteral("profileStartupChoice-car"));
    QVERIFY(car && car->property("checked").toBool());
    QVERIFY(activate(sceneItem(choices, QStringLiteral("profileStartupLastUsed"))));
    QTRY_VERIFY(!startupSheet->property("opened").toBool());
    QVERIFY(profiles.rememberLast());
    QCOMPARE(profiles.startup(), QStringLiteral("car"));
    QVERIFY(activate(item("globalSettingsStartupEditor")));
    QTRY_VERIFY(startupSheet->property("opened").toBool());
    QVERIFY(activate(sceneItem(choices, QStringLiteral("profileStartupChoice-car"))));
    QTRY_VERIFY(!startupSheet->property("opened").toBool());
    settings.sync();
    {
        QSettings reopenedSettings(settings.fileName(), QSettings::IniFormat);
        ApplicationProfiles reopened(reopenedSettings);
        QCOMPARE(reopened.startup(), QStringLiteral("car"));
        QVERIFY(!reopened.rememberLast());
    }
    QVERIFY(activate(item("globalSettingsLanguage")));
    auto *language = window->findChild<QObject *>(QStringLiteral("displayLanguageDialog"));
    QVERIFY(language);
    QTRY_VERIFY(language->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(language, "close"));
    QTRY_VERIFY(!language->property("visible").toBool());
    QVERIFY(activate(item("globalSettingsStorage")));
    QTRY_VERIFY(item("storageLocationPage") && item("storageLocationPage")->isVisible());
    QVERIFY(profileLayersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("storageLocationPage"), "closeRequested"));
    QVERIFY(profileLayersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("globalPreferencesPage"), "closeRequested"));
    QVERIFY(profileLayersReady(window));

    QVERIFY(activate(item("settingsLocalBackup")));
    auto *backup = window->findChild<QObject *>(QStringLiteral("placeBackupDialog"));
    QVERIFY(backup);
    QTRY_VERIFY(backup->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(backup, "close"));
    QTRY_VERIFY(!backup->property("visible").toBool());
}
