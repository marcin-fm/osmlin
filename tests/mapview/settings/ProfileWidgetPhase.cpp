#include "ProfilesTestSupport.h"
#include "mapview/CheckedTouch.h"

#include <QQuickItem>
#include <QSettings>

namespace MapViewTestSupport {

namespace {
template<typename Item>
void verifyLayoutPicker(QQuickWindow *window, QPointingDevice *touch, QQuickItem *widgetScroll,
                        qreal origin, const Item &item)
{
    const auto originalSize = window->size();
    QQuickItem *layoutChoice = item("widgetLayoutChoice");
    QVERIFY(layoutChoice);
    auto *layoutPopup = layoutChoice->property("popup").value<QObject *>();
    QVERIFY(layoutPopup);
    const auto rightTabVisible = [&item](bool visible) {
        auto *tab = item("widgetPanelTab-right");
        return tab && tab->isVisible() == visible;
    };
    QVERIFY(rightTabVisible(true));
    const auto originalScroll = widgetScroll->property("contentY");
    QVERIFY(widgetScroll->setProperty("contentY", origin));
    QTRY_COMPARE(layoutChoice->property("currentValue").toString(), QStringLiteral("portrait"));
    window->resize(1200, 720);
    QTRY_VERIFY(rightTabVisible(false));
    const auto pickerReady = [window, widgetScroll, layoutChoice, layoutPopup] {
        QPointF center;
        return !layoutPopup->property("visible").toBool()
            && CheckedTouch::centerVisibleThroughClips(layoutChoice, center)
            && widgetScroll->contains(widgetScroll->mapFromScene(center))
            && window->contentItem()->contains(center);
    };
    const auto panelRowOrderIs = [&item](const char *first, const char *second) {
        auto *firstRow = item(first);
        auto *secondRow = item(second);
        return firstRow && secondRow && firstRow->isVisible() && secondRow->isVisible()
            && sceneCenter(firstRow).y() < sceneCenter(secondRow).y();
    };
    QTRY_VERIFY(panelRowOrderIs("panelMoveUp-battery", "panelMoveUp-plain_time"));
    QTRY_VERIFY(pickerReady());
    QVERIFY(CheckedTouch::tapControl(window, touch, layoutChoice));
    QTRY_VERIFY(layoutPopup->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Enter);
    QTRY_COMPARE(layoutChoice->property("currentValue").toString(), QStringLiteral("landscape"));
    QTRY_VERIFY(panelRowOrderIs("panelMoveUp-plain_time", "panelMoveUp-battery"));
    QTRY_VERIFY(pickerReady());
    QVERIFY(CheckedTouch::tapControl(window, touch, layoutChoice));
    QTRY_VERIFY(layoutPopup->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Up);
    QTest::keyClick(window, Qt::Key_Enter);
    QTRY_COMPARE(layoutChoice->property("currentValue").toString(), QStringLiteral("portrait"));
    QTRY_VERIFY(panelRowOrderIs("panelMoveUp-battery", "panelMoveUp-plain_time"));
    window->resize(originalSize);
    QTRY_VERIFY(rightTabVisible(true));
    QVERIFY(widgetScroll->setProperty("contentY", originalScroll));
    QTRY_VERIFY(panelRowOrderIs("panelMoveUp-battery", "panelMoveUp-plain_time"));
}
}

void editAndResetProfileWidgets(QQuickWindow *window, QPointingDevice *touch,
                                ApplicationProfiles &profiles, QSettings &settings)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [window, touch, &item](const char *name) {
        if (!QTest::qWaitFor([&] { return item(name) && item(name)->isVisible(); }, 5000))
            return false;
        if (window->grabWindow().isNull())
            return false;
        return CheckedTouch::tapControl(window, touch, item(name));
    };
    QVERIFY(tap("configureMapWidgets"));
    QVERIFY(profileLayersReady(window));
    QTRY_VERIFY(item("editWidgetPanelOrder") && item("editWidgetPanelOrder")->isVisible());
    QVERIFY(item("widgetsPage"));
    auto *pageViewport = qobject_cast<QQuickItem *>(
        item("widgetsPage")->property("flickable").value<QObject *>());
    QVERIFY(pageViewport);
    QVERIFY(pageViewport->contains(pageViewport->mapFromScene(sceneCenter(item("editWidgetPanelOrder")))));
    QVERIFY(tap("editWidgetPanelOrder"));
    QTRY_VERIFY(item("editWidgetPanelOrder")->property("checked").toBool());
    QTRY_VERIFY(item("widgetPanelTab-right") && item("widgetPanelTab-right")->property("checked").toBool());
    QTRY_COMPARE(item("widgetLayoutChoice")->property("currentValue").toString(), QStringLiteral("portrait"));
    QTRY_VERIFY(item("panelMoveUp-battery") && item("panelMoveUp-battery")->isVisible());
    QVERIFY(tap("widgetPanelTab-left"));
    QTRY_VERIFY(item("widgetPanelTab-left")->property("checked").toBool());
    QTRY_VERIFY(!item("panelMoveUp-battery")->isVisible());
    QVERIFY(tap("widgetPanelTab-right"));
    QTRY_VERIFY(item("panelMoveUp-battery")->isVisible());
    QVERIFY(item("widgetsPage"));
    auto *widgetScroll = qobject_cast<QQuickItem *>(
        item("widgetsPage")->property("flickable").value<QObject *>());
    QVERIFY(widgetScroll);
    auto *widgetContent = widgetScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(widgetContent);
    const auto origin = widgetScroll->property("originY").toReal();
    const auto overflow = qMax(0.0, widgetScroll->property("contentHeight").toReal() - widgetScroll->height());
    const auto targetY = item("panelMoveUp-battery")->mapToItem(widgetContent,
        QPointF(0, item("panelMoveUp-battery")->height() / 2)).y();
    QVERIFY(widgetScroll->setProperty("contentY",
        qBound(origin, targetY - widgetScroll->height() / 2, origin + overflow)));
    QVERIFY(tap("panelMoveUp-battery"));
    const auto panelIds = [](const ApplicationProfiles &source, const QString &layout) {
        QStringList ids;
        for (const auto &entry : source.widgetsForLayout(layout)) {
            const auto widget = entry.toMap();
            if (widget.value(QStringLiteral("placement")) == QLatin1String("right"))
                ids.append(widget.value(QStringLiteral("id")).toString());
        }
        return ids;
    };
    const auto portrait = panelIds(profiles, QStringLiteral("portrait"));
    QVERIFY(widgetPrecedes(portrait, QStringLiteral("battery"), QStringLiteral("plain_time")));
    saveScreenshot(window, QStringLiteral("phone-widget-panel-order.png"));
    const auto landscape = panelIds(profiles, QStringLiteral("landscape"));
    QVERIFY(widgetPrecedes(landscape, QStringLiteral("plain_time"), QStringLiteral("battery")));
    verifyLayoutPicker(window, touch, widgetScroll, origin, item);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!profiles.moveWidgetInPanel(QStringLiteral("battery"), -1, QStringLiteral("bad")));
    QVERIFY(!profiles.moveWidgetInPanel(QStringLiteral("missing"), -1, QStringLiteral("portrait")));
    settings.sync();
    QSettings reopenedSettings(settings.fileName(), QSettings::IniFormat);
    ApplicationProfiles orderedReopened(reopenedSettings);
    orderedReopened.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(panelIds(orderedReopened, QStringLiteral("portrait")), portrait);
    QCOMPARE(panelIds(orderedReopened, QStringLiteral("landscape")), landscape);
    orderedReopened.setActive(QStringLiteral("car"));
    QCOMPARE(panelIds(orderedReopened, QStringLiteral("portrait")), landscape);
    orderedReopened.setActive(QStringLiteral("pedestrian"));
    const auto landscapeKey = QStringLiteral("widgets/pedestrian/panelOrder/landscape");
    const auto pluginId = QStringLiteral("future_plugin_widget");
    settings.setValue(landscapeKey, QStringList{pluginId});
    QCOMPARE(panelIds(profiles, QStringLiteral("landscape")), landscape);
    QVERIFY(profiles.moveWidgetInPanel(QStringLiteral("battery"), -1, QStringLiteral("landscape")));
    QCOMPARE(settings.value(landscapeKey).toStringList().value(0), pluginId);
    QCOMPARE(panelIds(profiles, QStringLiteral("portrait")), portrait);
    QCOMPARE(panelIds(profiles, QStringLiteral("landscape")), portrait);
    QVERIFY(profiles.setWidgetPlacement(QStringLiteral("battery"), QStringLiteral("left")));
    QVERIFY(!profiles.moveWidgetInPanel(QStringLiteral("battery"), -1, QStringLiteral("portrait")));
    QVERIFY(profiles.setWidgetPlacement(QStringLiteral("battery"), QStringLiteral("right")));
    QVERIFY(widgetScroll->setProperty("contentY", origin));
    QVERIFY(tap("editWidgetPanelOrder"));
    QTRY_VERIFY(item("showWidget-trip_recording_time"));
    QTRY_VERIFY(item("showWidget-monitoring"));
    QVERIFY(!item("showWidget-trip_recording_time")->isEnabled());
    QVERIFY(item("showWidget-trip_recording_time")->property("checked").toBool());
    QVERIFY(!item("showWidget-monitoring")->isEnabled());
    QVERIFY(!item("showWidget-monitoring")->property("checked").toBool());
    for (const auto *name : {"showWidget-trip_recording_time", "showWidget-monitoring"}) {
        auto *control = item(name);
        const bool checked = control->property("checked").toBool();
        revealControl(control);
        QTRY_VERIFY(control->isVisible());
        const auto center = sceneCenter(control);
        QVERIFY(widgetScroll->contains(widgetScroll->mapFromScene(center)));
        QVERIFY(QRect(QPoint(), window->size()).contains(center));
        QVERIFY(!control->isEnabled());
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
        QTest::qWait(100);
        QCOMPARE(control->property("checked").toBool(), checked);
        QVERIFY(!control->isEnabled());
    }
    QVERIFY(widgetScroll->setProperty("contentY", origin));
    QTRY_VERIFY(widgetScroll->property("atYBeginning").toBool()
                && !widgetScroll->property("atYEnd").toBool());
    for (int swipe = 0; swipe < 15 && !widgetScroll->property("atYEnd").toBool(); ++swipe) {
        saveScreenshot(window, QStringLiteral("phone-disabled-widget-%1.png").arg(swipe, 2, 10, QLatin1Char('0')));
        const auto before = widgetScroll->property("contentY").toReal();
        const auto start = widgetScroll->mapToScene(QPointF(widgetScroll->width() * 0.7, widgetScroll->height() * 0.8)).toPoint();
        const auto end = widgetScroll->mapToScene(QPointF(widgetScroll->width() * 0.7, widgetScroll->height() * 0.25)).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, end, window);
        QTest::touchEvent(window, touch).release(0, end, window);
        QTRY_VERIFY(widgetScroll->property("contentY").toReal() > before
                    && widgetScroll->property("moving") == QVariant(false));
    }
    saveScreenshot(window, QStringLiteral("phone-disabled-widget-bottom.png"));
    QVERIFY(widgetScroll->property("atYEnd").toBool());
    QVERIFY(widgetScroll->setProperty("contentY", origin));
    QTRY_VERIFY(item("showWidget-followingTurn") && item("showWidget-followingTurn")->isVisible());
    QVERIFY(profileLayersReady(window));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(item("showWidget-streetName") && !item("showWidget-streetName")->property("checked").toBool());
    QVERIFY(tap("showWidget-streetName"));
    QTRY_VERIFY(item("showWidget-streetName")
                && item("showWidget-streetName")->property("checked").toBool());
    ApplicationProfiles streetReopened(settings);
    const auto streetNameEnabled = [](const ApplicationProfiles &source) {
        for (const auto &widget : source.widgets()) {
            const auto entry = widget.toMap();
            if (entry.value(QStringLiteral("id")) == QStringLiteral("streetName"))
                return entry.value(QStringLiteral("enabled")).toBool();
        }
        return false;
    };
    QVERIFY(streetNameEnabled(streetReopened));
    QVERIFY(!profiles.moveWidget(QStringLiteral("nextTurn"), -1));
    QVERIFY(!profiles.moveWidget(QStringLiteral("lanes"), 1));
    QVERIFY(!profiles.setWidgetVisible(QStringLiteral("unknown"), false));
    const auto orderKey = QStringLiteral("widgets/pedestrian/order");
    settings.setValue(orderKey, QStringList{QStringLiteral("nextTurn"),
        QStringLiteral("future_plugin_widget"), QStringLiteral("followingTurn")});
    QVERIFY(profileLayersReady(window));
    QVERIFY(tap("showWidget-followingTurn"));
    QTRY_VERIFY(item("showWidget-followingTurn")
                && !item("showWidget-followingTurn")->property("checked").toBool());
    QVERIFY(tap("moveWidgetUp-followingTurn"));
    QTRY_COMPARE(profiles.widgets().first().toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("followingTurn"));
    QCOMPARE(settings.value(orderKey).toStringList().at(1), QStringLiteral("future_plugin_widget"));
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.widgets(), profiles.widgets());
    reopened.setActive(QStringLiteral("car"));
    QVERIFY(!streetNameEnabled(reopened));
    QCOMPARE(reopened.widgets().first().toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("nextTurn"));
    saveScreenshot(window, QStringLiteral("phone-widgets.png"));
    auto *resetAction = window->findChild<QObject *>(QStringLiteral("resetMapWidgets"));
    auto *resetDialog = window->findChild<QObject *>(QStringLiteral("resetWidgetsConfirmation"));
    QVERIFY(resetAction && resetDialog);
    const auto editedWidgets = profiles.widgets();
    const auto carWidgets = reopened.widgets();
    QQuickItem *resetEntry = nullptr;
    const auto findReset = [&](auto &&self, QQuickItem *parent) -> QQuickItem * {
        if (parent->isVisible() && parent->isEnabled()
            && parent->property("text").toString() == resetAction->property("text").toString()
            && parent->width() > 0 && parent->height() > 0)
            return parent;
        for (auto *child : parent->childItems())
            if (auto *found = self(self, child))
                return found;
        return nullptr;
    };
    QTRY_VERIFY((resetEntry = findReset(findReset, window->contentItem())));
    const auto resetCenter = sceneCenter(resetEntry);
    QVERIFY(QRect(QPoint(), window->size()).contains(resetCenter));
    const auto portraitKey = QStringLiteral("widgets/pedestrian/panelOrder/portrait");
    const auto portraitOrder = settings.value(portraitKey).toStringList();
    const auto landscapeOrder = settings.value(landscapeKey).toStringList();
    QVERIFY(!portraitOrder.isEmpty());
    QVERIFY(!landscapeOrder.isEmpty());
    QTest::touchEvent(window, touch).press(0, resetCenter, window);
    QTest::touchEvent(window, touch).release(0, resetCenter, window);
    QTRY_VERIFY(resetDialog->property("visible").toBool());
    saveScreenshot(window, QStringLiteral("phone-widget-reset-confirmation.png"));
    QVERIFY(tap("cancelWidgetReset"));
    QTRY_VERIFY(!resetDialog->property("visible").toBool());
    QCOMPARE(settings.value(portraitKey).toStringList(), portraitOrder);
    QCOMPARE(settings.value(landscapeKey).toStringList(), landscapeOrder);
    QCOMPARE(profiles.widgets(), editedWidgets);
    ApplicationProfiles cancelledReopened(settings);
    cancelledReopened.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(cancelledReopened.widgets(), editedWidgets);

    QVERIFY(QMetaObject::invokeMethod(resetAction, "trigger"));
    QTRY_VERIFY(resetDialog->property("visible").toBool());
    profiles.setActive(QStringLiteral("car"));
    QTRY_VERIFY(!resetDialog->property("visible").toBool());
    QCOMPARE(profiles.widgets(), carWidgets);
    profiles.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(profiles.widgets(), editedWidgets);

    QVERIFY(QMetaObject::invokeMethod(resetAction, "trigger"));
    QTRY_VERIFY(resetDialog->property("visible").toBool());
    QCOMPARE(settings.value(portraitKey).toStringList(), portraitOrder);
    QCOMPARE(settings.value(landscapeKey).toStringList(), landscapeOrder);
    QVERIFY(tap("confirmWidgetReset"));
    QTRY_VERIFY(!resetDialog->property("visible").toBool());
    QVERIFY(!settings.contains(portraitKey));
    QVERIFY(!settings.contains(landscapeKey));
    QTRY_VERIFY(!streetNameEnabled(profiles));
    QCOMPARE(profiles.widgets().first().toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("nextTurn"));
    ApplicationProfiles resetReopened(settings);
    resetReopened.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(resetReopened.widgets(), profiles.widgets());
    resetReopened.setActive(QStringLiteral("car"));
    QCOMPARE(resetReopened.widgets(), carWidgets);

    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    QVERIFY(profileLayersReady(window));

}

} // namespace MapViewTestSupport
