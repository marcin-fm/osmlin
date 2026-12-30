#include "MapChromeTest.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QtTest>

#include <array>

namespace {
struct Scenario {
    const char *name;
    bool compact;
    int layerDepth;
    bool measuring;
    bool placeVisible;
    bool placeDetailsExpanded;
    bool routeVisible;
    qreal placePanelY;
    qreal routePanelY;
    qreal pageHeight;
    qreal zoomPanelHeight;
    bool compactActionsVisible;
    bool topActionsVisible;
    bool compassAvailable;
    qreal unobstructedBottom;
    qreal zoomPanelY;
};
}
Q_DECLARE_METATYPE(Scenario)

void MapChromeTest::layout_data()
{
    QTest::addColumn<Scenario>("scenario");
    const std::array scenarios{
        Scenario{"compact-clear-map", true, 1, false, false, false, false, 500, 400, 720, 120, true, true, true, 720, 592},
        Scenario{"layered-page", true, 2, false, false, false, false, 500, 400, 720, 120, false, false, false, 720, 592},
        Scenario{"measuring", true, 1, true, false, false, false, 500, 400, 720, 120, false, true, true, 450, 322},
        Scenario{"wide-measuring", false, 1, true, false, false, false, 500, 400, 720, 120, false, false, true, 720, 592},
        Scenario{"place-panel", true, 1, false, true, false, false, 520, 400, 720, 120, false, true, true, 520, 392},
        Scenario{"expanded-place-details", true, 1, false, true, true, false, 520, 400, 720, 120, false, false, false, 520, 392},
        Scenario{"route-panel", true, 1, false, false, false, true, 520, 360, 720, 120, false, false, true, 720, 592},
        Scenario{"place-over-route", true, 1, false, true, false, true, 520, 360, 720, 120, false, true, true, 520, 392},
        Scenario{"wide-layout", false, 1, false, false, false, false, 520, 360, 720, 120, false, false, true, 720, 592},
        Scenario{"zoom-panel-edge-floor", false, 1, false, false, false, true, 520, 20, 120, 120, false, false, true, 20, 8}
    };
    for (const auto &scenario : scenarios)
        QTest::newRow(scenario.name) << scenario;
}

void MapChromeTest::layout()
{
    QFETCH(Scenario, scenario);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
    import QtQuick
    import Osmlin
    MapChromeLayout {}
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/MapChromeLayoutTest.qml")));
    auto *layout = component.createWithInitialProperties({
        {QStringLiteral("compact"), scenario.compact},
        {QStringLiteral("layerDepth"), scenario.layerDepth},
        {QStringLiteral("measuring"), scenario.measuring},
        {QStringLiteral("placeVisible"), scenario.placeVisible},
        {QStringLiteral("placeDetailsExpanded"), scenario.placeDetailsExpanded},
        {QStringLiteral("routeActive"), scenario.routeVisible},
        {QStringLiteral("resumePending"), false},
        {QStringLiteral("pageWidth"), 800.0},
        {QStringLiteral("panelMaxWidth"), 400.0},
        {QStringLiteral("placePanelY"), scenario.placePanelY},
        {QStringLiteral("routePanelY"), scenario.routePanelY},
        {QStringLiteral("measurementPanelY"), 450.0},
        {QStringLiteral("pageHeight"), scenario.pageHeight},
        {QStringLiteral("zoomPanelHeight"), scenario.zoomPanelHeight},
        {QStringLiteral("edgeSpacing"), 8.0}
    });
    QVERIFY2(layout, qPrintable(QString::fromLatin1(scenario.name) + ": " + component.errorString()));
    QCOMPARE(layout->property("compactActionsVisible").toBool(), scenario.compactActionsVisible);
    QCOMPARE(layout->property("topActionsVisible").toBool(), scenario.topActionsVisible);
    QCOMPARE(layout->property("compassAvailable").toBool(), scenario.compassAvailable);
    QCOMPARE(layout->property("unobstructedBottom").toReal(), scenario.unobstructedBottom);
    QCOMPARE(layout->property("zoomPanelY").toReal(), scenario.zoomPanelY);
    QCOMPARE(layout->property("routeVisible").toBool(),
             scenario.routeVisible && !scenario.measuring && !scenario.placeVisible);
    const bool sidePanel = scenario.compact && scenario.routeVisible && !scenario.measuring
        && !scenario.placeVisible && scenario.pageHeight < 800.0;
    QCOMPARE(layout->property("panelWidth").toReal(),
             sidePanel ? 384.0 : scenario.compact ? 800.0 : 400.0);
    if (scenario.compact && scenario.routeVisible && !scenario.measuring && !scenario.placeVisible) {
        layout->setProperty("pageWidth", 400.0);
        QCOMPARE(layout->property("routeSidePanel").toBool(), false);
        QCOMPARE(layout->property("panelWidth").toReal(), 400.0);
        layout->setProperty("pageWidth", 900.0);
        layout->setProperty("pageHeight", 480.0);
        QCOMPARE(layout->property("routeSidePanel").toBool(), true);
        QCOMPARE(layout->property("panelWidth").toReal(), 400.0);
        QCOMPARE(layout->property("unobstructedBottom").toReal(), 480.0);
    }
    layout->setProperty("routeActive", false);
    layout->setProperty("resumePending", true);
    QCOMPARE(layout->property("routeVisible").toBool(), !scenario.measuring && !scenario.placeVisible);
    layout->setProperty("resumePending", false);
    QCOMPARE(layout->property("routeVisible").toBool(), false);
    delete layout;
}
