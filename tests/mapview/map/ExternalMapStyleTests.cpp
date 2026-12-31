#include "MapViewTest.h"
#include "MapComboTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/MapSession.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

using namespace MapViewTestSupport;

static void rejectUnwritableStyleDirectory(const QString &installedParent)
{
    MapView blocked;
    blocked.setMapStyleDirectory(QStringLiteral("/dev/null/rendering"));
    QVERIFY(blocked.importMapStyle(QUrl::fromLocalFile(installedParent)).isEmpty());
    QCOMPARE(blocked.mapStyleError(),
             QCoreApplication::translate("MapStyles", "Could not save %1.").arg(QStringLiteral("Parent.render.xml")));
    QCOMPARE(blocked.mapStyles().size(), 12);
}

static void checkRestoredStyles(const QString &installed, QSettings &settings)
{
    // A broken sibling file must not hide valid styles on the next launch.
    QVERIFY(MapDownloadFixtures::writeFile(installed + QStringLiteral("/Broken.render.xml"),
                                          R"(<renderingStyle depends="nowhere"/>)"));
    MapView restored;
    restored.setMapStyleDirectory(installed);
    MapSession restoredSession(restored, settings);
    QCOMPARE(restored.mapStyle(), QStringLiteral("child"));
    QCOMPARE(restored.mapStyles().size(), 14);
    QVERIFY(restored.removeMapStyle(QStringLiteral("child")));
    QCOMPARE(restored.mapStyle(), QStringLiteral("default"));
    QCOMPARE(restored.mapMagnifier(), 125);
    QVERIFY(!QFileInfo::exists(installed + QStringLiteral("/Child.render.xml")));
    QVERIFY(restored.removeMapStyle(QStringLiteral("parent")));
    QVERIFY(!restored.removeMapStyle(QStringLiteral("default")));
}

void MapViewTest::managesExternalMapStyles()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto installed = directory.filePath(QStringLiteral("rendering"));
    MapView view;
    view.setMapStyleDirectory(installed);
    const auto import = [&](const QString &fileName, const QByteArray &contents) {
        const auto path = directory.filePath(fileName);
        if (!MapDownloadFixtures::writeFile(path, contents)) {
            QTest::qFail(qPrintable(QStringLiteral("Could not write map style fixture: %1").arg(path)),
                         __FILE__, __LINE__);
            return QString();
        }
        return view.importMapStyle(QUrl::fromLocalFile(path));
    };
    const QByteArray valid = R"(<renderingStyle name="Parent" depends="default">
        <renderingConstant name="testBackground" value="#cc3388"/>
        <renderingAttribute name="defaultColor"><case attrColorValue="$testBackground"/></renderingAttribute>
    </renderingStyle>)";
    QVERIFY(import(QStringLiteral("default.render.xml"), valid).isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"), "<renderingStyle>").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"),
                   R"(<renderingStyle><line><case seq="bad" tag="" value=""/></line></renderingStyle>)").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"), "<renderingStyle><apply/></renderingStyle>").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"),
                   R"(<renderingStyle depends="invalid"><line><case tag="" value=""/></line></renderingStyle>)").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"),
                   R"(<renderingStyle><renderingConstant name="a" value="$b"/><renderingConstant name="b" value="$a"/></renderingStyle>)").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"),
                   R"(<renderingStyle><renderingAttribute name="a"><case attrColorValue="$a"/></renderingAttribute></renderingStyle>)").isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.addon.render.xml"), valid).isEmpty());
    QVERIFY(import(QStringLiteral("Invalid.render.xml"), R"(<renderingStyle addon="yes"/>)").isEmpty());
    const QByteArray child = R"(<renderingStyle name="Child" depends="Parent.render.xml"/>)";
    QVERIFY(import(QStringLiteral("Child.render.xml"), child).isEmpty());
    QCOMPARE(view.mapStyles().size(), 12);
    QVERIFY(!QFileInfo::exists(installed + QStringLiteral("/Invalid.render.xml")));
    QCOMPARE(import(QStringLiteral("Parent.render.xml"), valid), QStringLiteral("parent"));
    QVERIFY2(view.mapStyleError().isEmpty(), qPrintable(view.mapStyleError()));
    QCOMPARE(import(QStringLiteral("Child.render.xml"), child), QStringLiteral("child"));
    QVERIFY(view.isExternalMapStyle(QStringLiteral("child")));
    QVERIFY(!view.removeMapStyle(QStringLiteral("parent")));
    QVERIFY(view.mapStyleError().contains(QStringLiteral("parent")));
    QVERIFY(import(QStringLiteral("Parent.render.xml"), R"(<renderingStyle depends="child"/>)").isEmpty());
    QCOMPARE(view.mapStyles().size(), 14);
    const auto installedParent = installed + QStringLiteral("/Parent.render.xml");
    QVERIFY(QFileInfo::exists(installedParent));

    rejectUnwritableStyleDirectory(installedParent);
    if (QTest::currentTestFailed())
        return;
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    MapSession session(view, settings);
    QVERIFY(view.setMapAppearance(QStringLiteral("child"), 125, 150));
    QFile parentBeforeFailure(installedParent);
    QVERIFY(parentBeforeFailure.open(QIODevice::ReadOnly));
    const auto parentBytesBeforeFailure = parentBeforeFailure.readAll();
    parentBeforeFailure.close();
    // A replacement that cannot resolve must not replace the installed file,
    // collection, or the user's currently selected style.
    QVERIFY(import(QStringLiteral("Parent.render.xml"),
                   R"(<renderingStyle depends="missing-style"><renderingAttribute name="defaultColor"><case attrColorValue="#000000"/></renderingAttribute></renderingStyle>)").isEmpty());
    QCOMPARE(view.mapStyle(), QStringLiteral("child"));
    QFile parentAfterFailure(installedParent);
    QVERIFY(parentAfterFailure.open(QIODevice::ReadOnly));
    QCOMPARE(parentAfterFailure.readAll(), parentBytesBeforeFailure);
    QVERIFY(view.mapStyles().size() == 14);
    checkRestoredStyles(installed, settings);
}

static void importRoseStyle(QQuickWindow *window, QPointingDevice *touch, MapView *map,
                            const QTemporaryDir &directory, const QString &source)
{
    const auto tap = MapComboTouch::makeTap(window, touch);
    QVERIFY(tap(QStringLiteral("importMapStyle")));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("mapStylePicker")));
    QPointer<QObject> picker = window->findChild<QObject *>(QStringLiteral("mapStylePicker"));
    constexpr int dontUseNativeDialog = 0x00000008;
    QVERIFY(picker->setProperty("options", dontUseNativeDialog));
    QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    QTRY_VERIFY(picker->property("visible").toBool());
    auto *importButton = sceneItem(window->contentItem(), QStringLiteral("importMapStyle"));
    QVERIFY(importButton);
    QVERIFY(QMetaObject::invokeMethod(importButton, "clicked"));
    QCOMPARE(window->findChildren<QObject *>(QStringLiteral("mapStylePicker")).size(), 1);
    QCOMPARE(window->findChild<QObject *>(QStringLiteral("mapStylePicker")), picker.data());
    const auto findEntry = [&]() -> QQuickItem * {
        return visibleItemWithTextInVisibleWindows(QStringLiteral("rose-map.render.xml"));
    };
    QTRY_VERIFY(findEntry());
    QPointer<QQuickWindow> importWindow = findEntry()->window();
    QVERIFY(importWindow);
    importWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(importWindow));
    QVERIFY(importWindow);
    auto *entry = visibleItemWithText(importWindow, QStringLiteral("rose-map.render.xml"));
    QVERIFY(entry && entry->window() == importWindow);
    QTest::mouseClick(importWindow.data(), Qt::LeftButton, Qt::NoModifier, sceneCenter(entry));
    QTRY_COMPARE(picker->property("selectedFile").toUrl(), QUrl::fromLocalFile(source));
    QVERIFY(importWindow);
    QPointer<QQuickItem> open = visibleItemWithText(importWindow, QStringLiteral("Open"));
    QVERIFY(open);
    QTRY_VERIFY(importWindow && open && open->window() == importWindow && open->isEnabled());
    QTest::mouseClick(importWindow.data(), Qt::LeftButton, Qt::NoModifier, sceneCenter(open));
    QTRY_VERIFY2(map->isExternalMapStyle(QStringLiteral("rose-map")), qPrintable(map->mapStyleError()));
    QTRY_VERIFY(!picker);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QVERIFY(layersReady(window));
}

void MapViewTest::appliesExternalMapStyleWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("rose-map.render.xml"));
    QVERIFY(MapDownloadFixtures::writeFile(source, R"(<renderingStyle name="Rose map" depends="default">
        <renderingAttribute name="defaultColor"><case attrColorValue="#cc3388"/></renderingAttribute>
    </renderingStyle>)"));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapStyleDirectory(directory.filePath(QStringLiteral("rendering")));
    map->restoreMaps({testMap()}, {24.159547, 56.92607}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = MapComboTouch::makeTap(window, touch);
    QVERIFY(tap(QStringLiteral("mapAppearance")));
    auto *appearanceDialog = window->findChild<QObject *>(QStringLiteral("mapAppearanceDialog"));
    QTRY_VERIFY(appearanceDialog && appearanceDialog->property("opened").toBool());
    QVERIFY(tap(QStringLiteral("importMapStyle")));
    QPointer<QObject> cancelled = window->findChild<QObject *>(QStringLiteral("mapStylePicker"));
    QTRY_VERIFY(cancelled && cancelled->property("visible").toBool());
    QVERIFY(cancelled->setProperty("selectedFile", QUrl::fromLocalFile(source)));
    QVERIFY(QMetaObject::invokeMethod(appearanceDialog, "reject"));
    // Simulate a result delivered during dismissal, before deferred deletion.
    QVERIFY(cancelled);
    QVERIFY(QMetaObject::invokeMethod(cancelled, "accepted"));
    QTRY_VERIFY(!cancelled && !appearanceDialog->property("visible").toBool());
    QVERIFY(!map->isExternalMapStyle(QStringLiteral("rose-map")));
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    QVERIFY(tap(QStringLiteral("mapAppearance")));
    QTRY_VERIFY(appearanceDialog->property("opened").toBool());
    importRoseStyle(window, touch, map, directory, source);
    if (QTest::currentTestFailed())
        return;
    auto *choice = sceneItem(window->contentItem(), QStringLiteral("mapStyleChoice"));
    QVERIFY(choice);
    QTRY_COMPARE(choice->property("currentText").toString(), QStringLiteral("Rose map"));
    saveScreenshot(window, QStringLiteral("phone-external-map-style-settings.png"));
    auto *apply = sceneItem(window->contentItem(), QStringLiteral("applyMapAppearance"));
    QVERIFY(apply && apply->isVisible() && apply->isEnabled());
    // The headless compositor can leave input focus on the closed file picker.
    // Invoke the button's activation after exercising the picker with real input.
    QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("rose-map"));
    QTRY_VERIFY(!appearanceDialog->property("visible").toBool());
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(layersReady(window));
    const auto hasRose = [window] {
        const auto image = mapImage(window);
        for (int y = 0; y < image.height(); y += 4) {
            for (int x = 0; x < image.width(); x += 4) {
                if (image.pixelColor(x, y) == QColor(QStringLiteral("#cc3388")))
                    return true;
            }
        }
        return false;
    };
    QTRY_VERIFY(hasRose());
    saveScreenshot(window, QStringLiteral("phone-external-map-style.png"));

    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QVERIFY(tap(QStringLiteral("mapAppearance")));
    auto *page = sceneItem(window->contentItem(), QStringLiteral("configureMapPage"));
    QVERIFY(page);
    auto *reopenedDialog = page->findChild<QObject *>(QStringLiteral("mapAppearanceDialog"));
    QTRY_VERIFY(reopenedDialog && reopenedDialog->property("opened").toBool());
    auto *remove = sceneItem(window->contentItem(), QStringLiteral("removeMapStyle"));
    QVERIFY(remove && !remove->isEnabled());
    QVERIFY(MapComboTouch::select(window, touch, QStringLiteral("mapStyleChoice"),
                                  QStringLiteral("mapStyle-default"), QStringLiteral("default")));
    QVERIFY(tap(QStringLiteral("applyMapAppearance")));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("default"));
    QTRY_VERIFY(!reopenedDialog->property("visible").toBool());
    QVERIFY(tap(QStringLiteral("mapAppearance")));
    QTRY_VERIFY(reopenedDialog->property("opened").toBool());
    QVERIFY(MapComboTouch::select(window, touch, QStringLiteral("mapStyleChoice"),
                                  QStringLiteral("mapStyle-rose-map"), QStringLiteral("rose-map")));
    auto *styleChoice = sceneItem(window->contentItem(), QStringLiteral("mapStyleChoice"));
    QVERIFY(styleChoice);
    auto *stylePopup = styleChoice->property("popup").value<QObject *>();
    QVERIFY(stylePopup);
    QTRY_COMPARE(styleChoice->property("currentValue").toString(), QStringLiteral("rose-map"));
    QTRY_VERIFY(!stylePopup->property("visible").toBool());
    QTRY_VERIFY(remove->isVisible() && remove->isEnabled());
    window->grabWindow();
    QVERIFY(tap(QStringLiteral("removeMapStyle")));
    auto *removeDialog = window->findChild<QObject *>(QStringLiteral("removeMapStyleDialog"));
    QTRY_VERIFY(removeDialog && removeDialog->property("opened").toBool());
    QVERIFY(tap(QStringLiteral("confirmRemoveMapStyle")));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("default"));
    QVERIFY(!map->isExternalMapStyle(QStringLiteral("rose-map")));
    QVERIFY(QFileInfo::exists(source));
}
