#include <OsmAndCore/QtExtensions.h>

#include "mapview/plugins/PluginTest.h"
#include "mapview/plugins/PluginPackageTestSupport.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/TestSupport.h"
#include "plugins/BundledPlugins.h"
#include "map/MapView.h"
#include "plugins/PluginPackages.h"

#include <QAccessible>
#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QLocale>
#include <QPoint>
#include <QRect>
#include <QRectF>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QUrl>
#include <QVariant>
#include <QtTest>

using namespace MapViewTestSupport;
using namespace PluginPackageTestSupport;

namespace {
struct PluginMapWindow {
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;

    void open(BundledPlugins &plugins, PluginPackages &packages, QSettings &settings,
              const QString &styleDirectory)
    {
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                     {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                     {QStringLiteral("pluginPackages"), QVariant::fromValue(&packages)}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        map = window->findChild<MapView *>();
        QVERIFY(map);
        map->setMapStyleDirectory(styleDirectory);
        packages.restoreEnabledStyles(*map, settings);
        auto *action = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
    }
};

}


void PluginTest::identifiesPluginPackageActions()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    const auto first = directory.filePath(QStringLiteral("first.osf"));
    const auto second = directory.filePath(QStringLiteral("second.osf"));
    const auto third = directory.filePath(QStringLiteral("unnamed.osf"));
    QVERIFY(writeBytes(first, MapDownloadFixtures::archiveBytes({{"items.json", renderManifest},
        {"rendering/valley.render.xml", valleyStyle}, {"resources/ridge.render.xml", ridgeStyle}})));
    auto other = renderManifest;
    other.replace("example.styles", "example.other");
    other.replace("Valley styles", "Mountain styles");
    QVERIFY(writeBytes(second, MapDownloadFixtures::archiveBytes({{"items.json", other},
        {"rendering/valley.render.xml", valleyStyle}, {"resources/ridge.render.xml", ridgeStyle}})));
    auto unnamed = renderManifest;
    unnamed.replace("example.styles", "example.unnamed");
    unnamed.replace("Valley styles", "");
    QVERIFY(writeBytes(third, MapDownloadFixtures::archiveBytes({{"items.json", unnamed},
        {"rendering/valley.render.xml", valleyStyle}, {"resources/ridge.render.xml", ridgeStyle}})));
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(first)));
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(second)));
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(third)));
    QCOMPARE(packages.packages().size(), 3);

    PluginMapWindow fixture;
    fixture.open(plugins, packages, settings, directory.filePath(QStringLiteral("styles")));
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *page = sceneItem(window->contentItem(), QStringLiteral("pluginsPage"));
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll);
    saveScreenshot(window, QStringLiteral("phone-package-accessibility-top.png"));
    auto *touch = QTest::createTouchDevice();
    const qreal initialY = scroll->property("contentY").toReal();
    for (int swipe = 0; swipe < 12; ++swipe) {
        const qreal before = scroll->property("contentY").toReal();
        const auto start = scroll->mapToScene(QPointF(scroll->width() * 0.8, scroll->height() * 0.8)).toPoint();
        const auto end = scroll->mapToScene(QPointF(scroll->width() * 0.8, scroll->height() * 0.2)).toPoint();
        auto sequence = QTest::touchEvent(window, touch);
        sequence.press(0, start, window).commit();
        for (int step = 1; step <= 12; ++step) {
            QTest::qWait(20);
            sequence.move(0, start + (end - start) * step / 12, window).commit();
        }
        sequence.release(0, end, window).commit();
        QTest::qWait(500);
        if (qAbs(scroll->property("contentY").toReal() - before) < 1)
            break;
    }
    QTRY_VERIFY(!scroll->property("moving").toBool());
    QVERIFY(scroll->property("contentY").toReal() > initialY);
    const qreal bottom = scroll->property("originY").toReal() + scroll->property("contentHeight").toReal()
        + scroll->property("bottomMargin").toReal() - scroll->height();
    QVERIFY(scroll->property("contentY").toReal() >= bottom - 2);
    saveScreenshot(window, QStringLiteral("phone-package-accessibility-bottom.png"));

    const auto findNamed = [&](const QString &objectName, const QString &name) {
        const auto find = [&](auto &&self, QQuickItem *root) -> QQuickItem * {
            if (root->objectName() == objectName) {
                auto *accessible = QAccessible::queryAccessibleInterface(root);
                if (accessible && accessible->text(QAccessible::Name) == name)
                    return root;
            }
            for (auto *child : root->childItems())
                if (auto *found = self(self, child))
                    return found;
            return nullptr;
        };
        return find(find, window->contentItem());
    };
    for (const auto &name : {QStringLiteral("Valley styles"), QStringLiteral("Mountain styles"),
                             QStringLiteral("example.unnamed")}) {
        for (const auto &verb : {QStringLiteral("Update"), QStringLiteral("Export"), QStringLiteral("Remove")}) {
            auto *control = findNamed(verb.toLower() + QStringLiteral("PluginPackage"), verb + u' ' + name);
            QVERIFY(control);
            auto *accessible = QAccessible::queryAccessibleInterface(control);
            QCOMPARE(accessible->role(), QAccessible::Button);
            QVERIFY(!accessible->state().disabled);
        }
    }
    QVERIFY(packages.setStylePluginEnabled(QStringLiteral("example.styles"), true));
    QTRY_VERIFY(findNamed(QStringLiteral("updatePluginPackage"), QStringLiteral("Update Valley styles"))
                && !findNamed(QStringLiteral("updatePluginPackage"), QStringLiteral("Update Valley styles"))->isEnabled());
    auto *disabledUpdate = findNamed(QStringLiteral("updatePluginPackage"), QStringLiteral("Update Valley styles"));
    QVERIFY(disabledUpdate && QAccessible::queryAccessibleInterface(disabledUpdate)->state().disabled);
    auto *disabled = findNamed(QStringLiteral("removePluginPackage"), QStringLiteral("Remove Valley styles"));
    QVERIFY(disabled && QAccessible::queryAccessibleInterface(disabled)->state().disabled);
    QVERIFY(findNamed(QStringLiteral("exportPluginPackage"), QStringLiteral("Export Valley styles"))->isEnabled());
    QVERIFY(findNamed(QStringLiteral("updatePluginPackage"), QStringLiteral("Update Mountain styles"))->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-package-accessibility-disabled.png"));

    class PackageTranslator final : public QTranslator {
    public:
        QString translate(const char *context, const char *source, const char *, int) const override {
            if (QByteArray(context) != "PluginsPage")
                return {};
            if (QByteArray(source) == "Update %1")
                return QStringLiteral("%1 aktualisieren");
            if (QByteArray(source) == "Export %1")
                return QStringLiteral("%1 exportieren");
            if (QByteArray(source) == "Remove %1")
                return QStringLiteral("%1 entfernen");
            return {};
        }
        bool isEmpty() const override { return false; }
    } translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
    fixture.engine.retranslate();
    for (const auto &name : {QStringLiteral("Valley styles"), QStringLiteral("Mountain styles")}) {
        QTRY_VERIFY(findNamed(QStringLiteral("updatePluginPackage"), name + QStringLiteral(" aktualisieren")));
        QTRY_VERIFY(findNamed(QStringLiteral("exportPluginPackage"), name + QStringLiteral(" exportieren")));
        QTRY_VERIFY(findNamed(QStringLiteral("removePluginPackage"), name + QStringLiteral(" entfernen")));
    }

    auto *row = sceneItem(window->contentItem(), QStringLiteral("storedPluginPackage"));
    QVERIFY(row);
    auto model = row->property("modelData").toMap();
    model.insert(QStringLiteral("name"), QStringLiteral("  "));
    QVERIFY(row->setProperty("modelData", model));
    for (const auto &verb : {QStringLiteral("Update"), QStringLiteral("Export"), QStringLiteral("Remove")})
        QTRY_VERIFY(findNamed(verb.toLower() + QStringLiteral("PluginPackage"), verb + QStringLiteral(" package")));
}

void PluginTest::opensPluginPackageWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    QFile input(directory.filePath(QStringLiteral("example.osf")));
    const auto archive = MapDownloadFixtures::archiveBytes({{"items.json", renderManifest},
                                                            {"rendering/valley.render.xml", valleyStyle},
                                                            {"resources/ridge.render.xml", ridgeStyle}});
    QVERIFY(input.open(QIODevice::WriteOnly));
    QCOMPARE(input.write(archive), archive.size());
    input.close();

    PluginMapWindow fixture;
    fixture.open(plugins, packages, settings, directory.filePath(QStringLiteral("styles")));
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *picker = window->findChild<QObject *>(QStringLiteral("importPluginPackagePicker"));
    QVERIFY(picker);
    constexpr int dontUseNativeDialog = 0x00000008;
    QVERIFY(picker->setProperty("options", dontUseNativeDialog));
    QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [touch](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        auto *target = control->window();
        const auto point = sceneCenter(control);
        QTest::touchEvent(target, touch).press(0, point, target);
        QTest::touchEvent(target, touch).release(0, point, target);
    };
    auto *page = item("pluginsPage");
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll && QMetaObject::invokeMethod(scroll, "cancelFlick"));
    QTRY_VERIFY(item("importPluginPackage"));
    window->grabWindow();
    const qreal bottom = scroll->property("originY").toReal()
        + scroll->property("contentHeight").toReal() + scroll->property("bottomMargin").toReal()
        - scroll->height();
    QVERIFY(scroll->setProperty("contentY", bottom));
    const auto buttonIsInViewport = [&] {
        const auto *button = item("importPluginPackage");
        const QRectF viewport = scroll->mapRectToScene(scroll->boundingRect());
        return button && button->isVisible()
            && viewport.contains(button->mapRectToScene(button->boundingRect()));
    };
    QTRY_VERIFY(buttonIsInViewport());
    QTRY_VERIFY(!scroll->property("moving").toBool());
    tap(item("importPluginPackage"));
    QTRY_VERIFY(picker->property("visible").toBool());
    const auto itemWithText = [](auto &find, QQuickItem *root, const QString &text) -> QQuickItem * {
        if (root->isVisible() && root->property("text").toString() == text)
            return root;
        for (auto *child : root->childItems())
            if (auto *result = find(find, child, text))
                return result;
        return nullptr;
    };
    const auto entry = [&] {
        for (auto *topLevel : QGuiApplication::topLevelWindows())
            if (auto *quick = qobject_cast<QQuickWindow *>(topLevel); quick && quick->isVisible())
                if (auto *found = itemWithText(itemWithText, quick->contentItem(), QStringLiteral("example.osf")))
                    return found;
        return static_cast<QQuickItem *>(nullptr);
    };
    QTRY_VERIFY(entry());
    auto *pickerWindow = entry()->window();
    pickerWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(pickerWindow));
    tap(entry());
    QTRY_COMPARE(picker->property("selectedFile").toUrl(), QUrl::fromLocalFile(input.fileName()));
    auto *open = itemWithText(itemWithText, pickerWindow->contentItem(), QStringLiteral("Open"));
    QTRY_VERIFY(open && open->isEnabled());
    tap(open);
    QTRY_VERIFY2(packages.packages().size() == 1, qPrintable(packages.error()));
    QTRY_VERIFY(!picker->property("visible").toBool());
    QTRY_VERIFY(item("storedPluginName"));
    QCOMPARE(item("storedPluginName")->property("text").toString(), QStringLiteral("Valley styles"));
    saveScreenshot(window, QStringLiteral("phone-stored-plugin.png"));
}

void PluginTest::opensPluginUpdateWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    const auto path = directory.filePath(QStringLiteral("example.osf"));
    QVERIFY(writeBytes(path, MapDownloadFixtures::archiveBytes({{"items.json", renderManifest},
                                                                 {"rendering/valley.render.xml", valleyStyle},
                                                                 {"resources/ridge.render.xml", ridgeStyle}})));
    const auto invalid = directory.filePath(QStringLiteral("broken.osf"));
    QVERIFY(writeBytes(invalid, MapDownloadFixtures::archiveBytes({{"items.json", renderManifest}})));
    const auto local = directory.filePath(QStringLiteral("local.render.xml"));
    QVERIFY(writeBytes(local, valleyStyle));
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(path)));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("pluginPackages"), QVariant::fromValue(&packages)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapStyleDirectory(directory.filePath(QStringLiteral("styles")));
    QCOMPARE(map->importMapStyle(QUrl::fromLocalFile(local)), QStringLiteral("local"));
    packages.restoreEnabledStyles(*map, settings);
    auto *action = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("updatePluginPackage") && item("updatePluginPackage")->isVisible()
                && item("updatePluginPackage")->isEnabled());
    auto *page = item("pluginsPage");
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll && QMetaObject::invokeMethod(scroll, "cancelFlick"));
    window->grabWindow();
    const qreal updateBottom = scroll->property("originY").toReal()
        + scroll->property("contentHeight").toReal() + scroll->property("bottomMargin").toReal()
        - scroll->height();
    QVERIFY(scroll->setProperty("contentY", updateBottom));
    QTRY_VERIFY(!scroll->property("moving").toBool());
    QTRY_VERIFY(scroll->mapRectToScene(scroll->boundingRect()).contains(
        item("updatePluginPackage")->mapRectToScene(item("updatePluginPackage")->boundingRect())));
    auto *updatePicker = window->findChild<QObject *>(QStringLiteral("updatePluginPackagePicker"));
    QVERIFY(updatePicker);
    constexpr int dontUseNativeDialog = 0x00000008;
    QVERIFY(updatePicker->setProperty("options", dontUseNativeDialog));
    QVERIFY(updatePicker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    saveScreenshot(window, QStringLiteral("phone-stored-plugin-update.png"));
    auto *updateButton = item("updatePluginPackage");
    auto *touch = QTest::createTouchDevice();
    const auto tap = [touch](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        auto *target = control->window();
        const auto point = sceneCenter(control);
        QTest::touchEvent(target, touch).press(0, point, target);
        QTest::touchEvent(target, touch).release(0, point, target);
    };
    const auto findText = [](auto &find, QQuickItem *root, const QString &text) -> QQuickItem * {
        if (root->isVisible() && root->property("text").toString() == text)
            return root;
        for (auto *child : root->childItems())
            if (auto *found = find(find, child, text))
                return found;
        return nullptr;
    };
    const auto visibleText = [&](const QString &text) -> QQuickItem * {
        for (auto *top : QGuiApplication::topLevelWindows())
            if (auto *quick = qobject_cast<QQuickWindow *>(top); quick && quick->isVisible())
                if (auto *found = findText(findText, quick->contentItem(), text))
                    return found;
        return nullptr;
    };
    const auto selectFile = [&](QObject *picker, const QString &name) {
        QTRY_VERIFY(visibleText(name));
        auto *pickerWindow = visibleText(name)->window();
        QVERIFY(QTest::qWaitForWindowExposed(pickerWindow));
        tap(visibleText(name));
        QTRY_COMPARE(picker->property("selectedFile").toUrl(), QUrl::fromLocalFile(directory.filePath(name)));
        QTRY_VERIFY(visibleText(QStringLiteral("Open")));
        tap(visibleText(QStringLiteral("Open")));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QTRY_VERIFY(!QGuiApplication::modalWindow());
    };
    const auto bottom = [&] {
        QVERIFY(scroll->setProperty("contentY", scroll->property("originY").toReal()
            + scroll->property("contentHeight").toReal() + scroll->property("bottomMargin").toReal()
            - scroll->height()));
        QTRY_VERIFY(!scroll->property("moving").toBool());
    };
    tap(updateButton);
    QTRY_VERIFY(updatePicker->property("visible").toBool());
    QTRY_VERIFY(visibleText(QStringLiteral("Cancel")));
    tap(visibleText(QStringLiteral("Cancel")));
    QTRY_VERIFY(!updatePicker->property("visible").toBool());
    QTRY_VERIFY(!QGuiApplication::modalWindow());
    QTest::qWait(500);
    bottom();
    QCOMPARE(packages.packages().size(), 1);
    tap(item("updatePluginPackage"));
    QTRY_VERIFY(updatePicker->property("visible").toBool());
    selectFile(updatePicker, QStringLiteral("broken.osf"));
    QVERIFY(!packages.error().isEmpty());
    QTest::qWait(500);
    bottom();
    tap(item("updatePluginPackage"));
    QTRY_VERIFY(updatePicker->property("visible").toBool());
    selectFile(updatePicker, QStringLiteral("example.osf"));
    QVERIFY2(packages.error().isEmpty(), qPrintable(packages.error()));
    saveScreenshot(window, QStringLiteral("phone-plugin-update-applied.png"));
    QTest::qWait(500);
    bottom();
    QTRY_VERIFY(item("stylePlugin-example.styles"));
    tap(item("stylePlugin-example.styles"));
    QTRY_VERIFY(map->setMapAppearance(QStringLiteral("ridge"), 100, 100));
    QVERIFY(!item("updatePluginPackage")->isEnabled());
    QVERIFY(!item("removePluginPackage")->isEnabled());
    tap(item("stylePlugin-example.styles"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("default"));
    tap(item("stylePlugin-example.styles"));
    QTRY_VERIFY(map->setMapAppearance(QStringLiteral("ridge"), 100, 100));
    tap(item("stylePlugin-example.styles"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("default"));
    tap(item("removePluginPackage"));
    auto *removeDialog = window->findChild<QObject *>(QStringLiteral("removePluginPackageDialog"));
    QVERIFY(removeDialog);
    QTRY_VERIFY(removeDialog->property("visible").toBool());
    QTRY_VERIFY(visibleText(QStringLiteral("OK")));
    saveScreenshot(window, QStringLiteral("phone-plugin-remove-confirm.png"));
    tap(visibleText(QStringLiteral("OK")));
    QTRY_VERIFY(packages.packages().isEmpty());
    QVERIFY(map->isExternalMapStyle(QStringLiteral("local")));
    bottom();
    auto *importPicker = window->findChild<QObject *>(QStringLiteral("importPluginPackagePicker"));
    QVERIFY(importPicker);
    QVERIFY(importPicker->setProperty("options", dontUseNativeDialog));
    QVERIFY(importPicker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    tap(item("importPluginPackage"));
    QTRY_VERIFY(importPicker->property("visible").toBool());
    selectFile(importPicker, QStringLiteral("example.osf"));
    QTRY_COMPARE(packages.packages().size(), 1);
    QTest::qWait(500);
    bottom();
    tap(item("stylePlugin-example.styles"));
    QTRY_VERIFY(map->setMapAppearance(QStringLiteral("ridge"), 100, 100));
    QVERIFY(map->isExternalMapStyle(QStringLiteral("local")));
    saveScreenshot(window, QStringLiteral("phone-plugin-reinstalled.png"));
}

void PluginTest::togglesPluginStylesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    QFile input(directory.filePath(QStringLiteral("example.osf")));
    const auto archive = MapDownloadFixtures::archiveBytes({{"items.json", renderManifest},
                                                            {"rendering/valley.render.xml", valleyStyle},
                                                            {"resources/ridge.render.xml", ridgeStyle}});
    QVERIFY(input.open(QIODevice::WriteOnly));
    QCOMPARE(input.write(archive), archive.size());
    input.close();
    QVERIFY2(packages.importPackage(QUrl::fromLocalFile(input.fileName())), qPrintable(packages.error()));

    PluginMapWindow fixture;
    fixture.open(plugins, packages, settings, directory.filePath(QStringLiteral("styles")));
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto enableButton = "stylePlugin-example.styles";
    QTRY_VERIFY(item(enableButton));
    auto *page = item("pluginsPage");
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll && QMetaObject::invokeMethod(scroll, "cancelFlick"));
    window->grabWindow();
    const qreal bottom = scroll->property("originY").toReal()
        + scroll->property("contentHeight").toReal() + scroll->property("bottomMargin").toReal()
        - scroll->height();
    QVERIFY(scroll->setProperty("contentY", bottom));
    QTRY_VERIFY(!scroll->property("moving").toBool());
    const auto buttonIsInViewport = [&] {
        const auto *button = item(enableButton);
        const QRectF viewport = scroll->mapRectToScene(scroll->boundingRect());
        return button && button->isVisible()
            && viewport.contains(button->mapRectToScene(button->boundingRect()));
    };
    QTRY_VERIFY(buttonIsInViewport());
    auto *touch = QTest::createTouchDevice();
    const auto tapStyleSwitch = [&] {
        const auto point = sceneCenter(item(enableButton));
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tapStyleSwitch();
    QTRY_COMPARE(item(enableButton)->property("text").toString(), QStringLiteral("Disable map styles"));
    QVERIFY(map->setMapAppearance(QStringLiteral("ridge"), 100, 100));
    saveScreenshot(window, QStringLiteral("phone-plugin-map-styles.png"));
    window->grabWindow();
    QTRY_VERIFY(buttonIsInViewport());
    tapStyleSwitch();
    QTRY_COMPARE(item(enableButton)->property("text").toString(), QStringLiteral("Enable map styles"));
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
}
