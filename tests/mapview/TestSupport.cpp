#include "mapview/TestSupport.h"
#include "fixtures/WaypointGroup.h"
#include "mapview/CheckedTouch.h"
#include "mapview/FramePresentation.h"

#include <QDir>
#include <QGuiApplication>
#include <QPointer>
#include <QQuickWindow>
#include <QTimeZone>
#include <QtTest>

namespace MapViewTestSupport {

const QByteArray waypointGroupGpx = QByteArrayLiteral(
    "<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\">"
    "<wpt lat=\"56.93000002\" lon=\"24.15000003\"><name>Bridge</name><type>Walks</type></wpt>"
    "<wpt lat=\"56.94\" lon=\"24.16\"><name>Spring</name></wpt></gpx>");

QImage mapImage(QQuickWindow *window)
{
    const auto frame = window->grabWindow();
    return frame.copy(frame.width() / 4, frame.height() / 4,
                      frame.width() / 2, frame.height() / 2);
}

bool hasMapDetail(const QImage &image)
{
    if (image.isNull())
        return false;
    const auto firstPixel = image.pixel(0, 0);
    for (int y = 0; y < image.height(); y += 3)
        for (int x = 0; x < image.width(); x += 3)
            if (image.pixel(x, y) != firstPixel)
                return true;
    return false;
}

QImage changedMapImage(QQuickWindow *window, std::initializer_list<QImage> excluded)
{
    const auto image = mapImage(window);
    if (image.isNull())
        return {};
    for (const auto &excludedImage : excluded)
        if (excludedImage.isNull() || image.size() != excludedImage.size() || image == excludedImage)
            return {};
    return image;
}

bool showsRoute(const QImage &image)
{
    int routePixels = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const auto pixel = image.pixel(x, y);
            if (qBlue(pixel) > 160 && qGreen(pixel) > 70 && qGreen(pixel) < 160 &&
                qRed(pixel) < 70 && ++routePixels >= 30)
                return true;
        }
    }
    return false;
}

bool showsTrack(const QImage &image, QRgb color)
{
    int pixels = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const auto pixel = image.pixel(x, y);
            if (qAbs(qRed(pixel) - qRed(color)) < 10 && qAbs(qGreen(pixel) - qGreen(color)) < 10
                && qAbs(qBlue(pixel) - qBlue(color)) < 10 && ++pixels >= 30)
                return true;
        }
    }
    return false;
}

void saveScreenshot(QQuickWindow *window, const QString &name)
{
    const auto folder = qEnvironmentVariable("OSMLIN_TEST_SCREENSHOTS");
    if (!folder.isEmpty()) {
        QVERIFY(QDir().mkpath(folder));
        QVERIFY(window->grabWindow().save(QDir(folder).filePath(name)));
    }
}

QUrl testMap()
{
    const auto path = qEnvironmentVariable("OSMLIN_TEST_MAP", QStringLiteral(OSMLIN_TEST_MAP));
    return QUrl::fromLocalFile(path);
}

QQuickItem *sceneItem(QQuickItem *item, const QString &name)
{
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems())
        if (auto *result = sceneItem(child, name))
            return result;
    return nullptr;
}

namespace {
QQuickItem *visibleItemWithText(QQuickItem *item, const QString &text)
{
    if (!item || !item->isVisible())
        return nullptr;
    if (item->property("text").toString() == text)
        return item;
    for (auto *child : item->childItems())
        if (auto *found = visibleItemWithText(child, text))
            return found;
    return nullptr;
}
}

QQuickItem *visibleComboBoxPopupChoice(QQuickItem *combo, int index)
{
    if (!combo)
        return nullptr;
    auto *popup = combo->property("popup").value<QObject *>();
    auto *content = popup && popup->property("visible").toBool()
        ? popup->property("contentItem").value<QQuickItem *>() : nullptr;
    if (!content)
        return nullptr;
    QQuickItem *choice = nullptr;
    const auto find = [&](auto &&self, QQuickItem *item) -> void {
        const auto candidate = item->property("index");
        if (candidate.isValid() && candidate.toInt() == index
            && item->isVisible() && item->width() > 0 && item->height() > 0)
            choice = item;
        for (auto *child : item->childItems())
            self(self, child);
    };
    find(find, content);
    return choice;
}

QQuickItem *visibleItemWithText(QQuickWindow *window, const QString &text)
{
    return window ? visibleItemWithText(window->contentItem(), text) : nullptr;
}

QQuickItem *visibleItemWithTextInVisibleWindows(const QString &text)
{
    for (auto *topLevel : QGuiApplication::topLevelWindows())
        if (auto *window = qobject_cast<QQuickWindow *>(topLevel); window && window->isVisible())
            if (auto *found = visibleItemWithText(window, text))
                return found;
    return nullptr;
}

QQuickItem *fileNameTextField(PickerWindows scope)
{
    for (auto *topLevel : QGuiApplication::topLevelWindows()) {
        if (auto *window = qobject_cast<QQuickWindow *>(topLevel);
            window && (scope == PickerWindows::All || window->isVisible())) {
            if (auto *item = sceneItem(window->contentItem(), QStringLiteral("fileNameTextField"));
                item && item->isVisible())
                return item;
        }
    }
    return nullptr;
}

QPoint sceneCenter(const QQuickItem *item)
{
    return item->mapToScene({item->width() / 2, item->height() / 2}).toPoint();
}

void revealControl(QQuickItem *item)
{
    for (auto *parent = item->parentItem(); parent; parent = parent->parentItem()) {
        const auto offset = parent->property("contentY");
        const auto contentHeight = parent->property("contentHeight");
        if (!offset.isValid() || !contentHeight.isValid() || parent->height() <= 0)
            continue;
        const auto center = item->mapToItem(parent, {item->width() / 2, item->height() / 2});
        if (center.y() >= 0 && center.y() < parent->height())
            continue;
        const auto origin = parent->property("originY").toReal();
        const auto end = origin + qMax(0.0, contentHeight.toReal() - parent->height());
        parent->setProperty("contentY",
                            qBound(origin, offset.toReal() + center.y() - parent->height() / 2, end));
    }
}

QQuickItem *drawerActionItem(QQuickItem *parent, QObject *action)
{
    if (!parent)
        return nullptr;
    if (parent->property("tAction").value<QObject *>() == action
        && parent->property("pressed").isValid() && parent->isVisible())
        return parent;
    for (auto *child : parent->childItems())
        if (auto *match = drawerActionItem(child, action))
            return match;
    return nullptr;
}

void tapDrawerAction(QQuickWindow *window, QObject *drawer, QObject *action,
                     QPointingDevice *touch, const QString &screenshot)
{
    QVERIFY(window && drawer && action && touch);
    const QPointer<QObject> guardedDrawer(drawer), guardedAction(action);
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(guardedDrawer && guardedDrawer->property("opened").toBool());
    const auto entry = [&]() -> QQuickItem * {
        if (!guardedDrawer || !guardedAction || !guardedDrawer->property("opened").toBool())
            return nullptr;
        return drawerActionItem(guardedDrawer->property("contentItem").value<QQuickItem *>(),
                                guardedAction);
    };
    QTRY_VERIFY(entry());
    auto *item = entry();
    QVERIFY(item);
    revealControl(item);
    saveScreenshot(window, screenshot);
    if (QTest::currentTestFailed()) return;
    item = entry();
    QVERIFY(item && item->isEnabled());
    const auto point = sceneCenter(item);
    QVERIFY(QRect(QPoint(), window->size()).contains(point));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
}

void openPlaceActions(QQuickWindow *window, QPointingDevice *touch)
{
    const auto opener = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("openPlaceActions"));
    };
    QPointer<QQuickItem> button = opener();
    QVERIFY(button);
    if (!button->isVisible())
        return;
    const auto ready = [&] {
        if (!waitForFramePresentation(window) || !button || button != opener())
            return false;
        const auto bounds = button->mapRectToScene(button->boundingRect());
        QPointF center;
        return waitForFramePresentation(window) && button && button == opener()
            && bounds == button->mapRectToScene(button->boundingRect())
            && CheckedTouch::centerVisibleThroughClips(button, center);
    };
    QVERIFY(QTest::qWaitFor(ready));
    QSignalSpy clicked(button.data(), SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    QTRY_COMPARE(clicked.count(), 1);
    auto *sheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    QVERIFY(sheet);
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(!window->grabWindow().isNull());
}

void tapPlaceAction(QQuickWindow *window, QPointingDevice *touch, const char *name)
{
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    auto *item = sceneItem(window->contentItem(), QString::fromLatin1(name));
    QVERIFY2(item && item->isVisible() && item->isEnabled(), name);
    revealControl(item);
    const auto center = sceneCenter(item);
    QVERIFY2(window->contentItem()->contains(center), name);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).release(0, center, window);
}

void waitForLayers(QQuickWindow *window)
{
    QVERIFY(window);
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QTRY_VERIFY(!layers->property("busy").toBool());
}

bool layersReady(QQuickWindow *window)
{
    waitForLayers(window);
    return !QTest::currentTestFailed();
}

void continueToRouteOptions(QQuickWindow *window, QPointingDevice *touch, const QString &sheetAction)
{
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    const auto visible = [&item](const QString &name) {
        const auto *control = item(name);
        return control && control->isVisible();
    };
    const auto pageName = QStringLiteral("routeOptionsPage");
    QTRY_VERIFY(visible(pageName) || visible(sheetAction));
    if (visible(sheetAction)) {
        auto *action = item(sheetAction);
        QVERIFY(!window->grabWindow().isNull());
        revealControl(action);
        QVERIFY(!window->grabWindow().isNull());
        const auto point = sceneCenter(action);
        QVERIFY(window->contentItem()->contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    }
    QTRY_VERIFY(visible(pageName));
    waitForLayers(window);
}

} // namespace MapViewTestSupport
