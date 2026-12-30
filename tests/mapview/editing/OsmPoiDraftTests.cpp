#include <OsmAndCore/QtExtensions.h>

#include "mapview/MainWindow.h"
#include "mapview/editing/OsmEditingTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "editing/OsmPoiEdits.h"

#include <QAccessible>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>

using namespace MapViewTestSupport;

static void verifyPoiBackup(const QUrl &backup, const QVariantMap &updated, const QVariantMap &cafe)
{
    QFile backupFile(backup.toLocalFile());
    QVERIFY(backupFile.open(QIODevice::ReadOnly));
    const auto items = QJsonDocument::fromJson(backupFile.readAll()).object().value("items").toArray();
    QCOMPARE(items.size(), 3);
    bool foundExisting = false;
    for (const auto &item : items) {
        const auto entry = item.toObject();
        const auto entity = entry.value("entity").toObject();
        if (entity.value("id").toInteger() == 9007199254740993LL) {
            foundExisting = true;
            QCOMPARE(entity.value("type").toString(), QStringLiteral("NODE"));
            QCOMPARE(entity.value("action").toString(), QStringLiteral("modify"));
            QCOMPARE(entity.value("tags").toObject().toVariantMap(), updated);
            QCOMPARE(entry.value("original").toObject().toVariantMap(), cafe);
            QVERIFY(!entry.value("publicationUncertain").toBool());
        }
    }
    QVERIFY(foundExisting);
}

static void verifyChangedNode(QXmlStreamReader &xml, const QString &action, const QString &id,
                              const QVariantMap &tags)
{
    QVERIFY(xml.readNextStartElement());
    QCOMPARE(xml.name(), action);
    QVERIFY(xml.readNextStartElement());
    QCOMPARE(xml.name(), QStringLiteral("node"));
    QCOMPARE(xml.attributes().value(u"id"), id);
    QCOMPARE(xml.attributes().value(u"lat").toDouble(), 56.92607);
    QCOMPARE(xml.attributes().value(u"lon").toDouble(), 24.159547);
    QVariantMap readTags;
    while (xml.readNextStartElement()) {
        QCOMPARE(xml.name(), QStringLiteral("tag"));
        readTags.insert(xml.attributes().value(u"k").toString(), xml.attributes().value(u"v").toString());
        xml.skipCurrentElement();
    }
    QCOMPARE(readTags, tags);
    QVERIFY(!xml.readNextStartElement());
}

static void verifyPoiChanges(const QUrl &output, const QVariantMap &existing, const QVariantMap &deletion,
                             const QVariantMap &updated, const QVariantMap &cafe)
{
    QFile file(output.toLocalFile());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QXmlStreamReader xml(&file);
    QVERIFY(xml.readNextStartElement());
    QCOMPARE(xml.name(), QStringLiteral("osmChange"));
    verifyChangedNode(xml, QStringLiteral("create"), QStringLiteral("-2"), cafe);
    if (QTest::currentTestFailed())
        return;
    verifyChangedNode(xml, QStringLiteral("modify"), existing.value("id").toString(), updated);
    if (QTest::currentTestFailed())
        return;
    verifyChangedNode(xml, QStringLiteral("delete"), deletion.value("id").toString(), cafe);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!xml.readNextStartElement());
    QVERIFY(!xml.hasError());
}

void OsmEditingTest::persistsAndExportsOsmPoiDrafts()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto database = directory.filePath(QStringLiteral("poi.sqlite"));
    const auto output = QUrl::fromLocalFile(directory.filePath(QStringLiteral("drafts.osc")));
    const auto backup = QUrl::fromLocalFile(directory.filePath(QStringLiteral("drafts.json")));
    const QPointF location(24.159547, 56.92607);
    const QVariantMap cafe{{"amenity", QStringLiteral("cafe")}};
    const QVariantMap existing{{"id", QStringLiteral("9007199254740993")}, {"location", location}, {"tags", cafe}};
    const QVariantMap deletion{{"id", QStringLiteral("42")}, {"location", location}, {"tags", cafe}};
    auto updated = cafe;
    updated.insert(QStringLiteral("name"), QStringLiteral("Coffee & Friends"));

    {
        OsmPoiEdits edits(database);
        QCOMPARE(edits.typeTags(QStringLiteral("cafe")), cafe);
        QCOMPARE(edits.typeTags(QStringLiteral("charging_station")),
                 (QVariantMap{{"amenity", QStringLiteral("charging_station")}}));
        QCOMPARE(edits.typeTags(QStringLiteral("embassy")),
                 (QVariantMap{{"office", QStringLiteral("diplomatic")}, {"diplomatic", QStringLiteral("embassy")}}));
        QVERIFY(edits.types().contains(QVariantMap{{"id", QStringLiteral("fast_food")},
                                                   {"title", QStringLiteral("Fast food")}}));
        QVERIFY(edits.typeTags(QStringLiteral("ford")).isEmpty());
        QVERIFY(edits.typeTags(QStringLiteral("toll_booth")).isEmpty());
        QVERIFY(edits.typeTags(QStringLiteral("not_a_poi_type")).isEmpty());
        QVERIFY(!edits.exportChanges(output));
        QVERIFY(!edits.exportBackup(backup));
        QVERIFY(!edits.save({{"location", QPointF(0, 100)}}, cafe));
        QVERIFY(!edits.save({{"location", location}}, {{"amenity", 5}}));
        QVERIFY(edits.drafts().isEmpty());
        QVERIFY2(edits.save({{"location", location}}, cafe), qPrintable(edits.error()));
        QVERIFY2(edits.save({{"location", location}}, updated), qPrintable(edits.error()));
        QCOMPARE(edits.draft(QStringLiteral("-2")).value("tags").toMap(), cafe);
        QVERIFY(edits.markDeleted(edits.draft(QStringLiteral("-3"))));
        QVERIFY(edits.draft(QStringLiteral("-3")).isEmpty());
        QVERIFY(edits.save(existing, updated));
        QVERIFY(edits.save(existing, cafe));
        QVERIFY(edits.draft(existing.value("id").toString()).isEmpty());
        QVERIFY(edits.save(existing, updated));
        QVERIFY(edits.markDeleted(deletion));
    }

    OsmPoiEdits reopened(database);
    QCOMPARE(reopened.drafts().size(), 3);
    const auto changed = reopened.draft(existing.value("id").toString());
    QCOMPARE(changed.value("changedTags").toStringList(), QStringList{QStringLiteral("name")});
    QCOMPARE(changed.value("original").toMap(), cafe);
    QVERIFY(!reopened.exportBackup(QUrl(QStringLiteral("https://example.com/drafts.json"))));
    QVERIFY(!reopened.exportBackup(QUrl::fromLocalFile(directory.filePath("missing/drafts.json"))));
    QVERIFY2(reopened.exportBackup(backup), qPrintable(reopened.error()));
    verifyPoiBackup(backup, updated, cafe);
    if (QTest::currentTestFailed())
        return;
    QVERIFY2(reopened.exportChanges(output), qPrintable(reopened.error()));
    verifyPoiChanges(output, existing, deletion, updated, cafe);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(reopened.discard(QStringLiteral("-2")));
    QVERIFY(!reopened.discard(QStringLiteral("-2")));
}

template<typename Tap>
static void openPoiDraftsFromDrawer(QQuickWindow *window, const Tap &tap)
{
    auto *action = window->findChild<QObject *>(QStringLiteral("osmPoiEditsAction"));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *icon = sceneItem(content, QStringLiteral("compactDrawerAction-osmPoiEditsAction-icon"));
    QVERIFY(icon);
    QCOMPARE(icon->property("source").toUrl(), QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/drawer-edit.svg")));
    QVERIFY(icon->property("isMask").toBool());
    QVERIFY(QFile::exists(QStringLiteral(":/qt/qml/Osmlin/drawer-edit.svg")));
    auto *drawerEntry = sceneItem(content, QStringLiteral("compactDrawerAction-osmPoiEditsAction"));
    QVERIFY(drawerEntry);
    revealControl(drawerEntry);
    tap("compactDrawerAction-osmPoiEditsAction");
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QVERIFY(action);
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-osm-poi-drafts.png"));
}

template<typename Find, typename Tap>
static void saveCafeAfterInvalidTags(QQuickWindow *window, OsmPoiEdits &edits, const Find &item, const Tap &tap)
{
    QVERIFY(item("osmPoiName")->setProperty("text", QStringLiteral("Coffee & Friends")));
    QVERIFY(item("osmPoiTags")->setProperty("text", QStringLiteral("missing separator")));
    tap("saveOsmPoiDraft");
    QCOMPARE(edits.drafts().size(), 0);
    auto *error = item("osmPoiEditorError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QVERIFY(!error->property("text").toString().isEmpty());
    QCOMPARE(accessibleError->text(QAccessible::Name), error->property("text").toString());
    QVERIFY(item("osmPoiTags")->setProperty("text", QStringLiteral("amenity=cafe")));
    saveScreenshot(window, QStringLiteral("phone-osm-poi-editor.png"));
    tap("saveOsmPoiDraft");
    QTRY_COMPARE(edits.drafts().size(), 1);
}

void OsmEditingTest::poiValidationVisible_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<QString>("tags");
    QTest::newRow("landscape-empty") << QSize(580, 258) << QString();
    QTest::newRow("landscape-malformed") << QSize(580, 258) << QStringLiteral("amenity");
    QTest::newRow("portrait-empty") << QSize(360, 580) << QString();
    QTest::newRow("portrait-malformed") << QSize(360, 580) << QStringLiteral("amenity");
}

void OsmEditingTest::poiValidationVisible()
{
    QFETCH(QSize, size);
    QFETCH(QString, tags);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    OsmPoiEdits edits(directory.filePath(QStringLiteral("poi.sqlite")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                           {"osmPoiEdits", QVariant::fromValue(&edits)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(map) + QPoint(40, 35);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placePanel"))->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    tapPlaceAction(window, touch, "editOsmPoi");
    if (QTest::currentTestFailed()) return;
    auto find = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(find("osmPoiName") && find("osmPoiName")->isVisible());
    const QString name = tags.isEmpty() ? QString() : QStringLiteral("Test place");
    QVERIFY(find("osmPoiName")->setProperty("text", name));
    QVERIFY(find("osmPoiTags")->setProperty("text", tags));
    window->resize(size);
    QTRY_COMPARE(window->size(), size);
    auto *save = find("saveOsmPoiDraft");
    QVERIFY(save);
    const auto point = sceneCenter(save);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    auto *error = find("osmPoiEditorError");
    QTRY_VERIFY(error && error->isVisible());
    QVERIFY(!error->property("text").toString().isEmpty());
    const QRectF bounds(error->mapToScene(QPointF(0, 0)), error->size());
    QVERIFY2(bounds.top() >= 0 && bounds.bottom() <= window->height(), qPrintable(QString::number(bounds.bottom())));
    QCOMPARE(edits.drafts().size(), 0);
    QCOMPARE(find("osmPoiName")->property("text").toString(), name);
    QCOMPARE(find("osmPoiTags")->property("text").toString(), tags);
    QVERIFY(find("osmPoiTags")->setProperty("text", QStringLiteral("amenity=cafe")));
    const auto second = sceneCenter(save);
    QTest::touchEvent(window, touch).press(0, second, window);
    QTest::touchEvent(window, touch).release(0, second, window);
    QTRY_COMPARE(edits.drafts().size(), 1);
}

void OsmEditingTest::draftsOsmPoiWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    OsmPoiEdits edits(directory.filePath(QStringLiteral("poi.sqlite")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                           {"osmPoiEdits", QVariant::fromValue(&edits)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), name);
        const auto position = sceneCenter(item(name));
        QVERIFY2(window->contentItem()->contains(position), name);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    const auto position = sceneCenter(map) + QPoint(40, 35);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *actionsSheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    QVERIFY(actionsSheet);
    tapPlaceAction(window, touch, "editOsmPoi");
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(!actionsSheet->property("opened").toBool());
    QTRY_VERIFY(item("osmPoiName") && item("osmPoiName")->isVisible());
    saveCafeAfterInvalidTags(window, edits, item, tap);
    if (QTest::currentTestFailed())
        return;
    openPoiDraftsFromDrawer(window, tap);
    if (QTest::currentTestFailed())
        return;
    tap("editOsmPoiDraft");
    QTRY_VERIFY(item("osmPoiName") && item("osmPoiName")->isVisible());
    QCOMPARE(item("osmPoiName")->property("text").toString(), QStringLiteral("Coffee & Friends"));
    QVERIFY(item("osmPoiName")->setProperty("text", QStringLiteral("River Café")));
    tap("saveOsmPoiDraft");
    QTRY_COMPARE(edits.draft(QStringLiteral("-2")).value("tags").toMap().value("name").toString(),
                 QStringLiteral("River Café"));
}
