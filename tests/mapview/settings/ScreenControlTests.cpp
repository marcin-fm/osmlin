#include "PreferencesTest.h"
#include "ProfilesTestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "settings/ApplicationProfiles.h"

#include <QQmlApplicationEngine>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

template<typename Find>
static void openWakeSettings(QQuickWindow *window, QPointingDevice *touch, const Find &item);

void PreferencesTest::switchLabelsAvoidIndicators_data()
{
    QTest::addColumn<bool>("rtl");
    QTest::newRow("english-ltr") << false;
    QTest::newRow("fallback-rtl") << true;
}

void PreferencesTest::switchLabelsAvoidIndicators()
{
    QFETCH(bool, rtl);
    const auto oldDirection = QGuiApplication::layoutDirection();
    const auto restore = qScopeGuard([oldDirection] { QGuiApplication::setLayoutDirection(oldDirection); });
    QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 360}, {QStringLiteral("height"), 580},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("settingsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("settingsLandingPage") && item("settingsLandingPage")->isVisible());
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    auto verifySeparation = [rtl](QQuickItem *row, const char *name) {
        QVERIFY(row);
        auto *content = row->findChild<QQuickItem *>(QString::fromLatin1(name));
        auto *indicator = row->property("indicator").value<QQuickItem *>();
        QVERIFY(content && indicator);
        QVERIFY(row->height() >= 44);
        const QRectF labelRect(content->mapToScene(QPointF(0, 0)), content->size());
        const QRectF switchRect(indicator->mapToScene(QPointF(0, 0)), indicator->size());
        QVERIFY2(!labelRect.intersects(switchRect), "switch overlaps its label");
        QVERIFY(rtl ? switchRect.right() <= labelRect.left() : labelRect.right() <= switchRect.left());
    };
    auto *profile = item("settingsEnableProfile-car");
    QTRY_VERIFY(profile);
    auto *edit = item("settingsEditProfile-car");
    QVERIFY(edit);
    auto *indicator = profile->property("indicator").value<QQuickItem *>();
    QVERIFY(indicator);
    QVERIFY(profile->height() >= 48);
    QVERIFY(edit->height() >= 48);
    const QRectF editRect(edit->mapToScene(QPointF(0, 0)), edit->size());
    const QRectF switchRect(profile->mapToScene(QPointF(0, 0)), profile->size());
    const QRectF indicatorRect(indicator->mapToScene(QPointF(0, 0)), indicator->size());
    QVERIFY(!editRect.intersects(switchRect));
    QVERIFY(!editRect.intersects(indicatorRect));
    QVERIFY(rtl ? switchRect.right() <= editRect.left() : editRect.right() <= switchRect.left());
    auto *selected = item("settingsSelectedProfile");
    QVERIFY(selected);
    QVERIFY(CheckedTouch::tapControl(window, touch, selected));
    QTRY_VERIFY(item("profilesPage") && item("profilesPage")->isVisible());
    openWakeSettings(window, touch, item);
    if (QTest::currentTestFailed())
        return;
    auto *timeout = item("screenControlSystemTimeout");
    auto *instructions = item("screenControlNavigationInstructions");
    verifySeparation(timeout, "preferenceSwitchText");
    verifySeparation(instructions, "preferenceSwitchText");
    QVERIFY(timeout->property("text").toString().contains(QStringLiteral("screen timeout")));
    const bool before = profiles.systemScreenTimeout();
    QVERIFY(CheckedTouch::tapControl(window, touch, timeout));
    QTRY_COMPARE(profiles.systemScreenTimeout(), !before);
}

template<typename Find>
static void openWakeSettings(QQuickWindow *window, QPointingDevice *touch, const Find &item)
{
    QTRY_VERIFY(item("openScreenControl") && item("openScreenControl")->isVisible());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *openScreenControl = item("openScreenControl");
    QVERIFY(openScreenControl);
    revealControl(openScreenControl);
    QVERIFY(CheckedTouch::tapControl(window, touch, openScreenControl));
    QTRY_VERIFY(item("screenControlPage") && item("screenControlPage")->isVisible());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    QVERIFY(!window->grabWindow().isNull());
}

template<typename Find>
static void selectLongestWakeTime(QQuickWindow *window, QPointingDevice *touch, const Find &item)
{
    auto *keepOn = item("screenControlKeepOn");
    QVERIFY(keepOn && keepOn->property("checked").toBool());
    auto *slider = item("screenControlDurationSlider");
    QVERIFY(slider);
    QTRY_COMPARE(slider->property("value").toInt(), 1);
    QVERIFY(CheckedTouch::tapControl(window, touch, keepOn));
    QTRY_VERIFY(slider->isVisible() && slider->isEnabled());
    QVERIFY(!keepOn->property("checked").toBool());
    const QPoint lastStep = slider->mapToScene(QPointF(slider->width() - 3, slider->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, lastStep, window);
    QTest::touchEvent(window, touch).release(0, lastStep, window);
    QTRY_COMPARE(slider->property("value").toInt(), 7);
}

void PreferencesTest::adjustsScreenControlWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("screen-control.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setSystemScreenTimeout(true);
    profiles.setScreenWakeSeconds(0);
    profiles.setScreenWakeInstructions(false);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 640},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    QVERIFY(triggerProfilesAction(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    openWakeSettings(window, touch, item);
    if (QTest::currentTestFailed())
        return;
    auto *wakeTime = item("screenControlWakeTime");
    QVERIFY(wakeTime && !wakeTime->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("screenControlSystemTimeout")));
    QTRY_VERIFY(wakeTime->isEnabled());
    QVERIFY(!profiles.systemScreenTimeout());
    auto *sheet = window->findChild<QObject *>(QStringLiteral("screenControlWakeTimeSheet"));
    QVERIFY(sheet);
    QVERIFY(CheckedTouch::tapControl(window, touch, wakeTime));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("screenControlKeepOn")));
    auto *cancelSlider = item("screenControlDurationSlider");
    QTRY_VERIFY(cancelSlider && cancelSlider->isVisible() && cancelSlider->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, cancelSlider));
    QTRY_COMPARE(cancelSlider->property("value").toInt(), 4);
    QCOMPARE(profiles.screenWakeSeconds(), 0);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("cancelScreenControlWakeTime")));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.screenWakeSeconds(), 0);

    QVERIFY(CheckedTouch::tapControl(window, touch, wakeTime));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(!window->grabWindow().isNull());
    selectLongestWakeTime(window, touch, item);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-screen-control-wake-time.png"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("applyScreenControlWakeTime")));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_COMPARE(profiles.screenWakeSeconds(), 60);
    auto *instructions = item("screenControlNavigationInstructions");
    QVERIFY(instructions);
    revealControl(instructions);
    QVERIFY(CheckedTouch::tapControl(window, touch, instructions));
    QTRY_VERIFY(profiles.screenWakeInstructions());
    saveScreenshot(window, QStringLiteral("phone-screen-control-settings.png"));
}
