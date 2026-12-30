#include "mapview/settings/scenarios/SettingsScenariosTest.h"
#include "ProfilesTestSupport.h"
#include "settings/ApplicationProfiles.h"
#include "mapview/MainWindow.h"

#include <QQmlComponent>
#include <QQmlApplicationEngine>
#include <QTemporaryDir>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QVariant>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {

QObject *createDashboardWorkflow(QQmlApplicationEngine &engine, bool firstRun, bool downloadsAvailable)
{
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/DashboardWorkflow.qml")));
    if (component.isError())
        qWarning() << component.errors();
    return component.createWithInitialProperties({
        {QStringLiteral("history"), QVariant::fromValue(static_cast<QObject *>(nullptr))},
        {QStringLiteral("favorites"), QVariant::fromValue(static_cast<QObject *>(nullptr))},
        {QStringLiteral("profiles"), QVariant::fromValue(static_cast<QObject *>(nullptr))},
        {QStringLiteral("planner"), QVariant::fromValue(static_cast<QObject *>(nullptr))},
        {QStringLiteral("plugins"), QVariant::fromValue(static_cast<QObject *>(nullptr))},
        {QStringLiteral("mapView"), QVariant::fromValue(static_cast<QObject *>(nullptr))},
        {QStringLiteral("searchPage"), QVariant::fromValue(static_cast<QObject *>(nullptr))},
        {QStringLiteral("directionsPage"), QVariant::fromValue(static_cast<QObject *>(nullptr))},
        {QStringLiteral("routeStopsPage"), QVariant::fromValue(static_cast<QObject *>(nullptr))},
        {QStringLiteral("pageDepth"), 1},
        {QStringLiteral("firstRun"), firstRun},
        {QStringLiteral("downloadsAvailable"), downloadsAvailable},
        {QStringLiteral("openDashboardOnStartup"), true},
        {QStringLiteral("dashboardEntry"), QStringLiteral("dashboard")},
        {QStringLiteral("isMenu"), false},
        {QStringLiteral("drawerIconSource"),
         QVariant::fromValue(engine.evaluate(QStringLiteral("(name) => ''")))},
    });
}

}

void SettingsScenariosTest::opensDashboardOnEligibleStartup()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setDashboardEntry(QStringLiteral("dashboard"));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    auto *dashboard = sceneItem(window->contentItem(), QStringLiteral("dashboardPage"));
    QVERIFY(dashboard);
    QVERIFY(dashboard->isVisible());
}

void SettingsScenariosTest::doesNotPushDashboardDuringFirstRunWithDownloads()
{
    QQmlApplicationEngine engine;
    auto *workflow = createDashboardWorkflow(engine, true, true);
    QVERIFY(workflow);
    QSignalSpy pushed(workflow, SIGNAL(pagePushRequested(QVariant)));
    QVERIFY(pushed.isValid());
    QVERIFY(QMetaObject::invokeMethod(workflow, "deferStartupDashboard"));
    QTest::qWait(50);
    QCOMPARE(pushed.count(), 0);
}

void SettingsScenariosTest::pushesDashboardWhenWorkflowStartupIsEligible()
{
    QQmlApplicationEngine engine;
    auto *workflow = createDashboardWorkflow(engine, false, false);
    QVERIFY(workflow);
    QSignalSpy pushed(workflow, SIGNAL(pagePushRequested(QVariant)));
    QVERIFY(pushed.isValid());
    QVERIFY(QMetaObject::invokeMethod(workflow, "deferStartupDashboard"));
    QTRY_COMPARE(pushed.count(), 1);
}
