#include "PreferencesTest.h"
#include "ProfilesTestSupport.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>

using namespace MapViewTestSupport;

static void verifyDirectUnitSheetReopen();

namespace {
struct BritishUnitLocale {
    QLocale previous;
    BritishUnitLocale() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom)); }
    ~BritishUnitLocale() { QLocale::setDefault(previous); }
};
}

void PreferencesTest::fallsBackOnInvalidPedestrianUnits()
{
    BritishUnitLocale locale;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings invalidSettings(directory.filePath(QStringLiteral("invalid-units.ini")), QSettings::IniFormat);
    ApplicationProfiles invalidProfiles(invalidSettings);
    invalidProfiles.setActive(QStringLiteral("pedestrian"));
    for (const int invalid : {-1, 99}) {
        invalidSettings.setValue(QStringLiteral("units/pedestrian/distance"), invalid);
        QCOMPARE(invalidProfiles.distanceUnit(), UnitFormatter::MilesMeters);

        invalidSettings.setValue(QStringLiteral("units/pedestrian/distance"),
                                 int(UnitFormatter::KilometersMeters));
        invalidSettings.setValue(QStringLiteral("units/pedestrian/speed"), invalid);
        QCOMPARE(invalidProfiles.speedUnit(), UnitFormatter::MinutesPerKilometer);

        invalidSettings.setValue(QStringLiteral("units/pedestrian/distance"),
                                 int(invalid < 0 ? UnitFormatter::MilesFeet : UnitFormatter::KilometersMeters));
        invalidSettings.setValue(QStringLiteral("units/pedestrian/altitude"), invalid);
        QCOMPARE(invalidProfiles.altitudeUnit(), invalid < 0 ? UnitFormatter::Feet : UnitFormatter::Meters);
    }
    invalidSettings.setValue(QStringLiteral("units/pedestrian/angle"), 99);
    QCOMPARE(invalidProfiles.angleUnit(), UnitFormatter::SignedDegrees);
    QSignalSpy activeSpy(&invalidProfiles, &ApplicationProfiles::activeChanged);
    QSignalSpy unitsSpy(&invalidProfiles, &ApplicationProfiles::unitsChanged);
    QSignalSpy editedSpy(&invalidProfiles, &ApplicationProfiles::profileAngleUnitChanged);
    QVERIFY(!invalidSettings.contains(QStringLiteral("units/bicycle/angle")));
    QCOMPARE(invalidProfiles.angleUnitForProfile(QStringLiteral("bicycle")), int(UnitFormatter::SignedDegrees));
    QVERIFY(!invalidSettings.contains(QStringLiteral("units/bicycle/angle")));
    QVERIFY(invalidProfiles.setAngleUnitForProfile(QStringLiteral("bicycle"), UnitFormatter::Mils));
    QCOMPARE(invalidProfiles.angleUnitForProfile(QStringLiteral("bicycle")), int(UnitFormatter::Mils));
    QCOMPARE(activeSpy.size(), 0);
    QCOMPARE(unitsSpy.size(), 0);
    QCOMPARE(editedSpy.size(), 1);
    QVERIFY(!invalidProfiles.setAngleUnitForProfile(QStringLiteral("not-a-profile"), UnitFormatter::Mils));
    QVERIFY(!invalidProfiles.setAngleUnitForProfile(QStringLiteral("bicycle"), 99));
    QCOMPARE(invalidProfiles.angleUnit(), UnitFormatter::SignedDegrees);
    invalidProfiles.setAngleUnit(UnitFormatter::CompassDegrees);
    QCOMPARE(unitsSpy.size(), 1);
}

void PreferencesTest::derivesAltitudeFromDistanceUnits()
{
    BritishUnitLocale locale;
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
}

void PreferencesTest::formatsProfileUnits()
{
    BritishUnitLocale locale;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesMeters);
    QCOMPARE(profiles.speedUnit(), UnitFormatter::MilesPerHour);
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Meters);
    profiles.setActive(QStringLiteral("pedestrian"));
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
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    QSettings reopened(settings.fileName(), QSettings::IniFormat);
    ApplicationProfiles reloaded(reopened);
    QCOMPARE(reloaded.distanceUnit(), UnitFormatter::MilesFeet);
    QCOMPARE(reloaded.altitudeUnit(), UnitFormatter::Meters);
    QCOMPARE(reloaded.speedUnit(), UnitFormatter::MetersPerSecond);
    reloaded.setActive(QStringLiteral("car"));
    QCOMPARE(reloaded.distanceUnit(), UnitFormatter::MilesMeters);
    QCOMPARE(reloaded.speedUnit(), UnitFormatter::MilesPerHour);
}

static void chooseDesktopDistance(QQuickWindow *window, QQuickItem *combo,
                                  ApplicationProfiles &profiles, QSettings &settings)
{
    revealControl(combo);
    saveScreenshot(window, QStringLiteral("desktop-profile-settings-scrolled.png"));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(combo));
    QTRY_VERIFY(profilePopupVisible(combo));
    saveScreenshot(window, QStringLiteral("desktop-profile-units-popup.png"));
    QTRY_VERIFY(window->activeFocusItem() == combo);
    for (int i = 0; i < 5; ++i)
        QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(combo->property("highlightedIndex").toInt(), 5);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(profiles.distanceUnit(), UnitFormatter::NauticalFeet);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    {
        QSettings reopened(settings.fileName(), QSettings::IniFormat);
        ApplicationProfiles restored(reopened);
        QCOMPARE(restored.distanceUnit(), UnitFormatter::NauticalFeet);
    }
    QTRY_COMPARE(combo->property("currentText").toString(), QStringLiteral("Nautical miles and feet"));
    auto *popup = combo->property("popup").value<QObject *>();
    QVERIFY(popup);
    QTRY_VERIFY(!popup->property("visible").toBool());
    // A click can open the first row under the pointer and highlight it by hover.
    QTest::mouseMove(window, QPoint(window->width() - 10, window->height() - 10));
    QTRY_VERIFY(window->activeFocusItem() == combo);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(popup->property("visible").toBool());
    QTRY_VERIFY(window->activeFocusItem() == combo);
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
    QTRY_VERIFY(visibleComboBoxPopupChoice(combo, 0));
    auto *choice = visibleComboBoxPopupChoice(combo, 0);
    QVERIFY(choice);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(choice));
    QTRY_COMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    QTRY_COMPARE(combo->property("currentText").toString(), QStringLiteral("Kilometers and meters"));
    QTRY_VERIFY(!popup->property("visible").toBool());
}

static void chooseDesktopAngle(QQuickWindow *window, QQuickItem *angle, ApplicationProfiles &profiles)
{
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
}

void PreferencesTest::changesUnitsOnDesktop()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("desktop-units.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 1280}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    QVERIFY(triggerProfilesAction(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("profileDistanceUnit") && item("profileDistanceUnit")->isVisible());
    auto *mobile = item("profileDistanceUnitMobile");
    QVERIFY(mobile && !mobile->isVisible());
    QVERIFY(layersReady(window));
    auto *page = item("profilesPage");
    QVERIFY(page);
    auto *scroll = qobject_cast<QQuickItem *>(page->property("flickable").value<QObject *>());
    QVERIFY(scroll);
    auto *remember = item("rememberApplicationProfile");
    auto *startup = item("startupApplicationProfile");
    QVERIFY(remember && startup);
    QVERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(remember))));
    QCOMPARE(startup->isEnabled(), !profiles.rememberLast());
    saveScreenshot(window, QStringLiteral("desktop-profile-settings-initial.png"));
    auto *combo = item("profileDistanceUnit");
    QVERIFY(combo);
    QCOMPARE(combo->property("currentText").toString(), QStringLiteral("Kilometers and meters"));
    chooseDesktopDistance(window, combo, profiles, settings);
    if (QTest::currentTestFailed())
        return;
    auto *angle = item("profileAngleUnit");
    QTRY_VERIFY(angle && angle->isVisible());
    QVERIFY(item("profileAngleUnitMobile") && !item("profileAngleUnitMobile")->isVisible());
    chooseDesktopAngle(window, angle, profiles);
    if (QTest::currentTestFailed())
        return;
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    {
        QSettings reopened(settings.fileName(), QSettings::IniFormat);
        ApplicationProfiles restored(reopened);
        QCOMPARE(restored.angleUnit(), UnitFormatter::Mils);
    }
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

void PreferencesTest::changesCompactUnitsWithKeyboard_data()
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

static bool focusUnitControl(QQuickWindow *window, QQuickItem *target, Qt::Key key)
{
    for (int i = 0; i < 20 && !target->hasActiveFocus(); ++i)
        QTest::keyClick(window, key);
    return target->hasActiveFocus();
}

static bool unitControlFullyVisible(QQuickWindow *window, QQuickItem *control)
{
    const auto bounds = control->mapRectToScene(control->boundingRect());
    if (!QRectF(QPointF(), QSizeF(window->size())).adjusted(-1, -1, 1, 1).contains(bounds))
        return false;
    for (auto *parent = control->parentItem(); parent; parent = parent->parentItem()) {
        if (parent->clip() &&
            !parent->mapRectToScene(parent->boundingRect()).adjusted(-1, -1, 1, 1).contains(bounds))
            return false;
    }
    return true;
}

void PreferencesTest::revealsCompactUnitKeyboardFocus_data()
{
    QTest::addColumn<bool>("speed");
    QTest::newRow("length") << false;
    QTest::newRow("speed") << true;
}

void PreferencesTest::revealsCompactUnitKeyboardFocus()
{
    QFETCH(bool, speed);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("focus.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadPhoneProfilesWindow(engine, profiles);
    QVERIFY(window);
    QVERIFY(triggerProfilesAction(window));
    QVERIFY(layersReady(window));
    const auto item = [window](const QString &name) {
        return sceneItem(window->contentItem(), name);
    };
    auto *button = item(speed ? QStringLiteral("profileSpeedUnitMobile")
                              : QStringLiteral("profileDistanceUnitMobile"));
    QVERIFY(button);
    revealControl(button);
    button->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    auto *sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
    QVERIFY(sheet);
    QTRY_VERIFY(sheet->property("visible").toBool());
    window->resize(580, 272);
    QTest::qWait(300);
    const QString targetName = speed
        ? QStringLiteral("profileSpeedChoice-%1").arg(int(UnitFormatter::Knots))
        : QStringLiteral("profileDistanceChoice-%1").arg(int(UnitFormatter::NauticalFeet));
    auto *choice = item(targetName);
    QVERIFY(choice);
    QVERIFY2(focusUnitControl(window, choice, Qt::Key_Tab), "Tab did not reach the last choice");
    QVERIFY2(unitControlFullyVisible(window, choice), "Keyboard-focused choice is clipped");
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(choice->property("checked").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!sheet->property("visible").toBool());
}

static void verifyAltitudeProfilePersistence(ApplicationProfiles &profiles, QSettings &settings)
{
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

static void verifySpeedProfilePersistence(ApplicationProfiles &profiles, QSettings &settings)
{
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

static void verifyAngleProfilePersistence(ApplicationProfiles &profiles, QSettings &settings)
{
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

void PreferencesTest::changesCompactUnitsWithKeyboard()
{
    QFETCH(bool, rtl);
    QFETCH(bool, angle);
    QFETCH(bool, speed);
    QFETCH(bool, altitude);
    if (!rtl && !angle && !speed && !altitude) {
        verifyDirectUnitSheetReopen();
        QVERIFY(!QTest::currentTestFailed());
    }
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
    auto *window = loadPhoneProfilesWindow(engine, profiles);
    QVERIFY(window);
    QVERIFY(triggerProfilesAction(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("profileAngleUnitMobile") && item("profileAngleUnitMobile")->isVisible());
    QVERIFY(layersReady(window));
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
    QVERIFY2(focusUnitControl(window, choice, Qt::Key_Tab), "Tab did not reach the unit choice");
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(choice->property("checked").toBool());
    QCOMPARE(value(), original);
    auto *cancel = item("cancelProfileDistance");
    QVERIFY(cancel);
    QVERIFY2(focusUnitControl(window, cancel, Qt::Key_Tab), "Tab did not reach Cancel");
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(value(), original);

    button->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(sheet->property("visible").toBool());
    choice = item(qPrintable(choiceName));
    QTRY_VERIFY(choice && choice->isVisible());
    QVERIFY(!choice->property("checked").toBool());
    QVERIFY2(focusUnitControl(window, choice, Qt::Key_Backtab), "Backtab did not reach the unit choice");
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(choice->property("checked").toBool());
    QCOMPARE(value(), original);
    auto *apply = item("applyProfileDistance");
    QVERIFY(apply);
    QVERIFY2(focusUnitControl(window, apply, Qt::Key_Tab), "Tab did not reach Apply");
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
        verifyAltitudeProfilePersistence(profiles, settings);
        if (QTest::currentTestFailed())
            return;
    }
    if (speed) {
        verifySpeedProfilePersistence(profiles, settings);
        if (QTest::currentTestFailed())
            return;
    }
    if (angle) {
        verifyAngleProfilePersistence(profiles, settings);
        if (QTest::currentTestFailed())
            return;
    }
}

static void verifyDirectUnitSheetReopen()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    profiles.setSpeedUnit(UnitFormatter::KilometersPerHour);
    QQmlApplicationEngine engine;
    auto *window = loadPhoneProfilesWindow(engine, profiles);
    QVERIFY(window);
    QVERIFY(triggerProfilesAction(window));
    auto *sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
    QVERIFY(sheet);
    const auto hasHeading = [window](const QString &text) {
        const auto search = [&text](const auto &self, QQuickItem *item) -> bool {
            if (item->isVisible() && item->property("text").toString() == text)
                return true;
            for (auto *child : item->childItems())
                if (self(self, child))
                    return true;
            return false;
        };
        return search(search, window->contentItem());
    };
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("visible").toBool());
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::KilometersMeters));
    QTRY_VERIFY(hasHeading(QStringLiteral("Length")));
    QVERIFY(sheet->setProperty("selectedUnit", int(UnitFormatter::MilesFeet)));
    QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    profiles.setDistanceUnit(UnitFormatter::NauticalFeet);
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("visible").toBool());
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::NauticalFeet));
    QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
    QTRY_VERIFY(!sheet->property("visible").toBool());

    auto *speed = sceneItem(window->contentItem(), QStringLiteral("profileSpeedUnitMobile"));
    QVERIFY(speed);
    revealControl(speed);
    speed->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(sheet->property("visible").toBool());
    QTRY_VERIFY(hasHeading(QStringLiteral("Speed")));
    QVERIFY(sheet->setProperty("selectedUnit", int(UnitFormatter::Knots)));
    QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    profiles.setSpeedUnit(UnitFormatter::MilesPerHour);
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("visible").toBool());
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::MilesPerHour));
    QTRY_VERIFY(hasHeading(QStringLiteral("Speed")));
}

namespace {
void openDistanceSheetFromGutter(QQuickWindow *window, QPointingDevice *touch,
                                 QObject *&sheet)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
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
    auto *profileScroll = item("profileDistanceUnitMobile")->parentItem();
    while (profileScroll && !profileScroll->property("contentY").isValid())
        profileScroll = profileScroll->parentItem();
    QVERIFY(profileScroll && profileScroll->property("moving").isValid());
    // Let the Flickable settle before deriving the row's touch coordinates.
    QTRY_VERIFY(!profileScroll->property("moving").toBool());
    saveScreenshot(window, QStringLiteral("phone-profile-settings-scrolled.png"));
    auto *truck = item("enableProfile-truck");
    QVERIFY(truck);
    revealControl(truck);
    QTRY_VERIFY([&] {
        auto *row = item("enableProfile-truck");
        auto *indicator = row ? row->property("indicator").value<QQuickItem *>() : nullptr;
        return row && row->isVisible() && row->isEnabled()
            && indicator && indicator->isVisible() && indicator->isEnabled()
            && !profileScroll->property("moving").toBool()
            && profileScroll->contains(indicator->mapToItem(profileScroll, indicator->boundingRect().center()))
            && window->contentItem()->contains(sceneCenter(indicator));
    }());
    QTRY_VERIFY(item("enableProfile-truck")
                && !item("enableProfile-truck")->property("checked").toBool());
    const auto tapTruckIndicator = [&] {
        auto *row = item("enableProfile-truck");
        if (!row || !row->isVisible())
            return false;
        auto *indicator = row->property("indicator").value<QQuickItem *>();
        return CheckedTouch::tapControl(window, touch, indicator);
    };
    QVERIFY(tapTruckIndicator());
    QTRY_VERIFY(item("enableProfile-truck") && item("enableProfile-truck")->property("checked").toBool());
    QTest::qWait(1000);
    truck = item("enableProfile-truck");
    QVERIFY(truck);
    revealControl(truck);
    QTest::qWait(500);
    QVERIFY(tapTruckIndicator());
    QTRY_VERIFY(item("enableProfile-truck") && !item("enableProfile-truck")->property("checked").toBool());
    sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
    QVERIFY(sheet);
    auto *distanceRow = item("profileDistanceUnitMobile");
    QVERIFY(distanceRow);
    revealControl(distanceRow);
    QCOMPARE(item("profileDistanceUnitMobile")->property("text").toString(), QStringLiteral("Kilometers and meters"));
    saveScreenshot(window, QStringLiteral("phone-profile-length-row.png"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("profileDistanceUnitMobile")));
    QTRY_VERIFY(sheet->property("visible").toBool());
}
}

void PreferencesTest::changesUnitsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    profiles.setAngleUnit(UnitFormatter::SignedDegrees);
    QQmlApplicationEngine engine;
    const bool portrait = qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TOUCH");
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), portrait ? 480 : 390},
                                           {QStringLiteral("height"), portrait ? 853 : 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    if (portrait) {
        window->showFullScreen();
        QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
        QTRY_COMPARE(window->grabWindow().size(), QSize(720, 1280));
        QCOMPARE(window->devicePixelRatio(), 1.5);
    }
    QVERIFY(triggerProfilesAction(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("profileDistanceUnitMobile") && item("profileDistanceUnitMobile")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(!window->grabWindow().isNull());
    auto *touch = QTest::createTouchDevice();
    QObject *sheet = nullptr;
    openDistanceSheetFromGutter(window, touch, sheet);
    if (QTest::currentTestFailed())
        return;
    const auto distanceChoiceName = QStringLiteral("profileDistanceChoice-%1").arg(int(UnitFormatter::NauticalFeet));
    QQuickItem *choice = nullptr;
    QVERIFY2(prepareChoice(window, sheet, distanceChoiceName, choice), "Distance choice did not become touchable");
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
    QVERIFY2(prepareChoice(window, sheet, distanceChoiceName, choice), "Wrapped distance choice is clipped");
    saveScreenshot(window, QStringLiteral("phone-profile-units-sheet-wrapped.png"));
    QVERIFY2(waitForVisibleChoice(window, sheet, distanceChoiceName, choice),
             "Wrapped distance choice did not remain touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, choice));
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::NauticalFeet));
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("cancelProfileDistance")));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("profileDistanceUnitMobile")));
    QTRY_VERIFY(sheet->property("visible").toBool());
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::KilometersMeters));
    QVERIFY2(prepareChoice(window, sheet, distanceChoiceName, choice), "Reopened distance choice did not become touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, choice));
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::NauticalFeet));
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("applyProfileDistance")));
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
    altitudeRow = item("profileAltitudeUnitMobile");
    QVERIFY2(QTest::qWaitFor([&] { return controlInViewport(window, altitudeRow); }), "Altitude row did not remain touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, altitudeRow));
    QTRY_VERIFY(sheet->property("opened").toBool());
    const auto metersName = QStringLiteral("profileAltitudeChoice-%1").arg(int(UnitFormatter::Meters));
    QQuickItem *meters = nullptr;
    QVERIFY2(prepareChoice(window, sheet, metersName, meters), "Altitude choice did not become touchable");
    auto *accessibleChoice = QAccessible::queryAccessibleInterface(meters);
    QVERIFY(accessibleChoice);
    QCOMPARE(accessibleChoice->role(), QAccessible::RadioButton);
    QCOMPARE(accessibleChoice->text(QAccessible::Name), QStringLiteral("Meters"));
    // The reused sheet can open before its new delegates have filled the layout.
    QVERIFY(CheckedTouch::tapControl(window, touch, meters));
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Meters));
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("cancelProfileDistance")));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    altitudeRow->forceActiveFocus();
    QVERIFY(CheckedTouch::tapControl(window, touch, altitudeRow));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY2(prepareChoice(window, sheet, metersName, meters), "Reopened altitude choice did not become touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, meters));
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Meters));
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    meters->forceActiveFocus();
    QTRY_VERIFY(meters->hasActiveFocus());
    QVERIFY(!altitudeRow->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    QTRY_VERIFY(altitudeRow->hasActiveFocus());
    QVERIFY(CheckedTouch::tapControl(window, touch, altitudeRow));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Feet));
    QVERIFY2(prepareChoice(window, sheet, metersName, meters), "Reopened altitude choice did not become touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, meters));
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Meters));
    QCOMPARE(profiles.altitudeUnit(), UnitFormatter::Feet);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("applyProfileDistance")));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_COMPARE(profiles.altitudeUnit(), UnitFormatter::Meters);
    QCOMPARE(altitudeRow->property("text").toString(), QStringLiteral("Meters"));
    QTRY_COMPARE(altitudeAccessible->text(QAccessible::Name), QStringLiteral("Altitude: Meters"));
    QCOMPARE(settings.value(QStringLiteral("units/default/altitude"), -1).toInt(),
             int(UnitFormatter::Meters));
    speedRow = item("profileSpeedUnitMobile");
    QVERIFY(speedRow);
    revealControl(speedRow);
    QVERIFY2(QTest::qWaitFor([&] { return controlInViewport(window, speedRow); }), "Speed row did not become touchable");
    saveScreenshot(window, QStringLiteral("phone-profile-speed-row.png"));
    speedRow = item("profileSpeedUnitMobile");
    QVERIFY2(QTest::qWaitFor([&] { return controlInViewport(window, speedRow); }), "Speed row did not remain touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, speedRow));
    QTRY_VERIFY(sheet->property("visible").toBool());
    const auto kmhName = QStringLiteral("profileSpeedChoice-%1").arg(int(UnitFormatter::KilometersPerHour));
    QQuickItem *kmh = nullptr;
    QVERIFY2(prepareChoice(window, sheet, kmhName, kmh), "Speed choice did not become touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, kmh));
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::KilometersPerHour));
    QCOMPARE(profiles.speedUnit(), UnitFormatter::Knots);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("cancelProfileDistance")));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.speedUnit(), UnitFormatter::Knots);
    QCOMPARE(speedRow->property("text").toString(), QStringLiteral("Knots"));
    QVERIFY(CheckedTouch::tapControl(window, touch, speedRow));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Knots));
    QVERIFY2(prepareChoice(window, sheet, kmhName, kmh), "Reopened speed choice did not become touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, kmh));
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::KilometersPerHour));
    QCOMPARE(profiles.speedUnit(), UnitFormatter::Knots);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("applyProfileDistance")));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_COMPARE(profiles.speedUnit(), UnitFormatter::KilometersPerHour);
    auto *speedAccessible = QAccessible::queryAccessibleInterface(speedRow);
    QVERIFY(speedAccessible);
    QTRY_COMPARE(speedAccessible->text(QAccessible::Name), QStringLiteral("Speed: Kilometers per hour"));
    saveScreenshot(window, QStringLiteral("phone-profile-units.png"));

    const auto originalAngle = profiles.angleUnit();
    angleRow = item("profileAngleUnitMobile");
    QVERIFY(angleRow);
    revealControl(angleRow);
    auto *angleAccessible = QAccessible::queryAccessibleInterface(angleRow);
    QVERIFY(angleAccessible);
    QCOMPARE(angleAccessible->text(QAccessible::Name), QStringLiteral("Angular unit: Degrees"));
    saveScreenshot(window, QStringLiteral("phone-profile-angle-row.png"));
    angleRow = item("profileAngleUnitMobile");
    QVERIFY2(QTest::qWaitFor([&] { return controlInViewport(window, angleRow); }), "Angle row did not remain touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, angleRow));
    QTRY_VERIFY(sheet->property("visible").toBool());
    const auto milsName = QStringLiteral("profileAngleChoice-%1").arg(int(UnitFormatter::Mils));
    QQuickItem *mils = nullptr;
    QVERIFY2(prepareChoice(window, sheet, milsName, mils), "Angle choice did not become touchable");
    saveScreenshot(window, QStringLiteral("phone-profile-angle-sheet.png"));
    QVERIFY2(waitForVisibleChoice(window, sheet, milsName, mils),
             "Mils choice did not remain touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, mils));
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Mils));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("cancelProfileDistance")));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.angleUnit(), originalAngle);

    QVERIFY(CheckedTouch::tapControl(window, touch, angleRow));
    QTRY_VERIFY(sheet->property("visible").toBool());
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(originalAngle));
    QVERIFY2(prepareChoice(window, sheet, milsName, mils), "Reopened angle choice did not become touchable");
    QVERIFY(CheckedTouch::tapControl(window, touch, mils));
    QTRY_COMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Mils));
    QCOMPARE(profiles.angleUnit(), originalAngle);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("applyProfileDistance")));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_COMPARE(profiles.angleUnit(), UnitFormatter::Mils);
    QCOMPARE(angleRow->property("text").toString(), QStringLiteral("Mils"));
    angleAccessible = QAccessible::queryAccessibleInterface(angleRow);
    QVERIFY(angleAccessible);
    QTRY_COMPARE(angleAccessible->text(QAccessible::Name), QStringLiteral("Angular unit: Mils"));
    saveScreenshot(window, QStringLiteral("phone-profile-angle-applied.png"));
}
