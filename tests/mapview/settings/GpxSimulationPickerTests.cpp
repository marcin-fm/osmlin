#include "MapActionTest.h"
#include "mapview/FramePresentation.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/settings/ProfilesTestSupport.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "plugins/BundledPlugins.h"
#include "settings/ApplicationProfiles.h"
#include "mapview/location/TestPositionSource.h"

#include <QFile>
#include <QMatrix4x4>
#include <QPointer>
#include <QQuickItem>
#include <memory>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
// The button fills its parent. A layout pass can immediately undo setX().
class PendingLayoutOffset final : public QQuickTransform
{
public:
    explicit PendingLayoutOffset(qreal width) : m_width(width) {}
    void applyTo(QMatrix4x4 *matrix) const override { matrix->translate(-m_width, 0); }

private:
    const qreal m_width;
};

void writeSimulationTrack(const QString &path)
{
    QFile track(path);
    QVERIFY(track.open(QIODevice::WriteOnly));
    QVERIFY(track.write(R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"><time>2020-01-01T00:00:00Z</time></trkpt><trkpt lat="0.001" lon="0"><time>2020-01-01T00:01:00Z</time></trkpt></trkseg></trk></gpx>)") > 0);
    track.close();
}

bool touchTargetReady(QQuickWindow *window, QQuickItem *target)
{
    QPointF center;
    return target && CheckedTouch::centerVisibleThroughClips(target, center)
        && QRectF(QPointF(), QSizeF(window->size())).contains(center);
}

struct SimulationPickerUi {
    QSettings settings;
    ApplicationProfiles profiles{settings};
    BundledPlugins plugins{settings, &profiles};
    TestPositionSource *positionSource = new TestPositionSource;
    MapLocation location{positionSource};
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    QPointer<MapView> map;
    QPointingDevice *touch = nullptr;

    explicit SimulationPickerUi(const QString &path) : settings(path, QSettings::IniFormat) {}

    void open()
    {
        QVERIFY(profiles.addQuickAction(QStringLiteral("location.simulation")));
        profiles.setQuickActionsEnabled(true);
        QVERIFY(plugins.setEnabled(QStringLiteral("osmand.development"), true));
        window = loadMainWindow(engine, {
            {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
            {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
            {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
            {QStringLiteral("location"), QVariant::fromValue(&location)},
            {QStringLiteral("startupMaps"), QVariantList{testMap()}},
        });
        QVERIFY(window);
        window->showMaximized();
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        map = window->findChild<MapView *>();
        QVERIFY(map);
        QTRY_VERIFY(map->mapAvailable());
        waitForLayers(window);
        QVERIFY(layersReady(window));
        touch = QTest::createTouchDevice();
    }

    QQuickItem *quickButton() const
    {
        return sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
    }

    void observeStableButton(QPointer<QQuickItem> &button)
    {
        // Both maximization and closing the file dialog can leave a frame pending.
        // Resolve the button again after the map window has presented its layout.
        // Touch is directed to this window. After Cancel it must be exposed
        // and unblocked, even if the compositor has not restored keyboard focus.
        QTRY_VERIFY(window->isExposed() && !QGuiApplication::modalWindow());
        QTRY_VERIFY(touchTargetReady(window, quickButton()));
        QPointer<QQuickItem> pending = quickButton();
        const auto original = pending->mapRectToScene(pending->boundingRect());
        auto offset = std::make_unique<PendingLayoutOffset>(original.width());
        offset->appendToItem(pending);
        const auto staleCenter = sceneCenter(pending);
        QVERIFY(!original.contains(staleCenter));
        QObject context;
        QVERIFY(QMetaObject::invokeMethod(&context, [&offset] { offset.reset(); }, Qt::QueuedConnection));
        QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
        button = quickButton();
        QVERIFY(!offset);
        QVERIFY(pending && pending == button);
        QVERIFY(touchTargetReady(window, button));
        const auto bounds = button->mapRectToScene(button->boundingRect());
        QVERIFY(!bounds.contains(staleCenter));
        QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
        QVERIFY(button && button == quickButton());
        QVERIFY(touchTargetReady(window, button));
        QCOMPARE(button->mapRectToScene(button->boundingRect()), bounds);
        QVERIFY(window->isExposed() && !QGuiApplication::modalWindow());
    }

    void openQuickActions()
    {
        QPointer<QQuickItem> button;
        observeStableButton(button);
        if (QTest::currentTestFailed())
            return;
        QSignalSpy buttonClicked(button, SIGNAL(clicked()));
        QVERIFY(buttonClicked.isValid());
        const auto center = sceneCenter(button);
        const auto trace = [&](const char *phase) {
            auto *current = quickButton();
            qInfo() << "GPX simulation quick action" << phase << button.data() << current
                    << center << (current ? current->mapRectToScene(current->boundingRect()) : QRectF())
                    << window->size() << window->isActive() << window->isExposed()
                    << (QGuiApplication::modalWindow() != nullptr);
        };
        trace("before press");
        QTest::touchEvent(window, touch).press(0, center, window);
        trace("after press");
        QTest::touchEvent(window, touch).release(0, center, window);
        trace("after release");
        QTRY_COMPARE(buttonClicked.size(), 1);
    }

    void runSimulation()
    {
        openQuickActions();
        if (QTest::currentTestFailed())
            return;
        QPointer<QObject> menu = window->findChild<QObject *>(QStringLiteral("quickActionsMenu"));
        QTRY_VERIFY(menu && menu->property("opened").toBool());
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        QPointer<QQuickItem> action = sceneItem(content, QStringLiteral("quickActionRun-location.simulation"));
        QVERIFY(action);
        revealControl(action);
        QTRY_VERIFY(touchTargetReady(window, action));
        QSignalSpy actionClicked(action, SIGNAL(clicked()));
        QVERIFY(actionClicked.isValid());
        tap(action);
        QTRY_COMPARE(actionClicked.size(), 1);
    }

    void chooseSettingsTrack()
    {
        QVERIFY(triggerProfilesAction(window));
        QPointer<QQuickItem> profilesPage = sceneItem(window->contentItem(), QStringLiteral("profilesPage"));
        QTRY_VERIFY(profilesPage && profilesPage->isVisible());
        waitForLayers(window);
        if (QTest::currentTestFailed()) return;
        profilesPage = sceneItem(window->contentItem(), QStringLiteral("profilesPage"));
        QVERIFY(profilesPage);
        QVERIFY(QMetaObject::invokeMethod(profilesPage, "configureQuickActionsRequested"));
        QPointer<QQuickItem> page = sceneItem(window->contentItem(), QStringLiteral("quickActionsPage"));
        QTRY_VERIFY(page && page->isVisible());
        waitForLayers(window);
        if (QTest::currentTestFailed()) return;
        page = sceneItem(window->contentItem(), QStringLiteral("quickActionsPage"));
        QVERIFY(page);
        QPointer<QQuickItem> scroll = page->property("flickable").value<QQuickItem *>();
        QVERIFY(scroll && QMetaObject::invokeMethod(scroll, "cancelFlick"));
        QPointer<QQuickItem> chooseTrack = sceneItem(page, QStringLiteral("quickActionSimulationChooseTrack"));
        QVERIFY(chooseTrack);
        revealControl(chooseTrack);
        QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
        QVERIFY(page && scroll);
        QTRY_VERIFY(touchTargetReady(window, chooseTrack));
        QSignalSpy clicked(chooseTrack, SIGNAL(clicked()));
        QSignalSpy requested(page, SIGNAL(chooseSimulationTrackRequested()));
        QVERIFY(clicked.isValid());
        QVERIFY(requested.isValid());
        tap(chooseTrack);
        if (clicked.isEmpty()) {
            qWarning() << "settings touch" << window->isActive() << QGuiApplication::focusWindow()
                       << chooseTrack << (chooseTrack ? sceneCenter(chooseTrack) : QPoint());
            if (chooseTrack) {
                const QPointF point = sceneCenter(chooseTrack);
                for (auto *hit = window->contentItem(); hit;) {
                    qWarning() << "hit chain" << hit << hit->objectName() << hit->size();
                    const auto local = hit->mapFromScene(point);
                    hit = hit->childAt(local.x(), local.y());
                }
                for (auto *parent = chooseTrack.data(); parent; parent = parent->parentItem())
                    qWarning() << "target ancestry" << parent << parent->objectName()
                               << parent->position() << parent->size() << parent->clip();
            }
        }
        QTRY_COMPARE(clicked.size(), 1);
        QTRY_COMPARE(requested.size(), 1);
    }

    void tap(QQuickItem *target)
    {
        QVERIFY(target && target->isVisible());
        const auto center = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    }
};

void acceptTrack(QObject *picker, const QString &path)
{
    QTRY_VERIFY(picker->property("visible").toBool());
    QTRY_VERIFY(visibleItemWithTextInVisibleWindows(QStringLiteral("simulation.gpx")));
    auto *entry = visibleItemWithTextInVisibleWindows(QStringLiteral("simulation.gpx"));
    QVERIFY(entry);
    QPointer<QQuickWindow> dialog = entry->window();
    QVERIFY(dialog);
    dialog->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(dialog));
    QVERIFY(dialog);
    // Activating the window can process events that replace file-list delegates.
    entry = visibleItemWithText(dialog, QStringLiteral("simulation.gpx"));
    QVERIFY(entry);
    QTest::mouseClick(dialog, Qt::LeftButton, Qt::NoModifier, sceneCenter(entry));
    QTRY_COMPARE(picker->property("selectedFile").toUrl(), QUrl::fromLocalFile(path));
    auto *open = visibleItemWithText(dialog, QStringLiteral("Open"));
    QVERIFY(open && open->isEnabled());
    QTest::mouseClick(dialog, Qt::LeftButton, Qt::NoModifier, sceneCenter(open));
    QTRY_VERIFY(!picker->property("visible").toBool());
    QTRY_VERIFY(!dialog || !dialog->isVisible());
}
}

void MapActionTest::opensAndAcceptsGpxSimulationPickerFromQuickAction()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("simulation.gpx"));
    writeSimulationTrack(path);
    if (QTest::currentTestFailed()) return;
    SimulationPickerUi ui(directory.filePath(QStringLiteral("settings.ini")));
    ui.open();
    if (QTest::currentTestFailed()) return;
    constexpr int nonNative = 0x00000008;
    QPointer<QObject> picker = ui.window->findChild<QObject *>(QStringLiteral("gpxSimulationPicker"));
    QVERIFY(picker && picker->setProperty("options", nonNative)
            && picker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    ui.runSimulation();
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(picker->property("visible").toBool());
    auto *cancel = visibleItemWithTextInVisibleWindows(QStringLiteral("Cancel"));
    QVERIFY(cancel);
    QPointer<QQuickWindow> dialog = cancel->window();
    QVERIFY(dialog);
    dialog->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(dialog));
    QVERIFY(dialog);
    cancel = visibleItemWithText(dialog, QStringLiteral("Cancel"));
    QVERIFY(cancel);
    QTest::mouseClick(dialog, Qt::LeftButton, Qt::NoModifier, sceneCenter(cancel));
    QTRY_VERIFY(!picker->property("visible").toBool());
    QTRY_VERIFY(!dialog || !dialog->isVisible());
    QVERIFY(!ui.map->gpxSimulationActive());
    ui.runSimulation();
    if (QTest::currentTestFailed()) return;
    acceptTrack(picker, path);
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(ui.map->gpxSimulationActive());
    ui.map->stopGpxSimulation();
    QTRY_VERIFY(!ui.map->gpxSimulationActive());
}

void MapActionTest::opensAndAcceptsGpxSimulationPickerFromSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("simulation.gpx"));
    writeSimulationTrack(path);
    if (QTest::currentTestFailed()) return;
    SimulationPickerUi ui(directory.filePath(QStringLiteral("settings.ini")));
    ui.open();
    if (QTest::currentTestFailed()) return;
    constexpr int nonNative = 0x00000008;
    QPointer<QObject> settingsPicker = ui.window->findChild<QObject *>(QStringLiteral("gpxSimulationSettingsPicker"));
    QVERIFY(settingsPicker && settingsPicker->setProperty("options", nonNative)
            && settingsPicker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    ui.chooseSettingsTrack();
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(settingsPicker->property("visible").toBool());
    acceptTrack(settingsPicker, path);
    if (QTest::currentTestFailed()) return;
    QTRY_COMPARE(ui.profiles.gpxSimulationQuickAction().value(QStringLiteral("file")).toString(),
                 QUrl::fromLocalFile(path).toString());
    QCOMPARE(ui.profiles.gpxSimulationQuickAction().value(QStringLiteral("current")).toBool(), false);
    ui.settings.sync();
    ApplicationProfiles reopened(ui.settings);
    QCOMPARE(reopened.gpxSimulationQuickAction().value(QStringLiteral("file")).toString(),
             QUrl::fromLocalFile(path).toString());
}
