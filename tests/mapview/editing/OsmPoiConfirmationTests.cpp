#include <OsmAndCore/QtExtensions.h>

#include "mapview/editing/OsmEditingTest.h"
#include "mapview/search/SearchTestSupport.h"
#include "mapview/TestSupport.h"
#include "editing/OsmPoiEdits.h"
#include "map/MapView.h"
#include "search/MapSearch.h"

#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace MapViewTestSupport;

namespace {
const QString poiId = QStringLiteral("260267733");

struct PoiConfirmationFixture {
    QTemporaryDir directory;
    std::unique_ptr<OsmPoiEdits> edits;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    QQuickItem *panel = nullptr;
    QObject *dialog = nullptr;
    QPointingDevice *touch = nullptr;

    void tap(QQuickItem *item)
    {
        QVERIFY(item && item->isVisible() && item->isEnabled());
        const auto position = sceneCenter(item);
        QVERIFY(window->contentItem()->contains(position));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    }

    void selectRealPoi()
    {
        QVERIFY(directory.isValid());
        edits = std::make_unique<OsmPoiEdits>(directory.filePath(QStringLiteral("poi.sqlite")));
        const auto poiMap = searchMap(QStringLiteral("poi_biergarten"), directory);
        QVERIFY(poiMap.isLocalFile());
        engine.setInitialProperties({{"width", 390}, {"height", 720}, {"osmPoiEdits", QVariant::fromValue(edits.get())}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        const QList<QUrl> maps{testMap(), poiMap};
        map->restoreMaps(maps, QPointF(13.73815, 51.04933), 16);
        QTRY_COMPARE(map->openedMaps(), maps);
        auto *search = map->search();
        auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
        QVERIFY(searchAction && QMetaObject::invokeMethod(searchAction, "trigger"));
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchCategories")));
        waitForLayers(window);
        if (QTest::currentTestFailed()) return;
        search->setCategory(QStringLiteral("sustenance"));
        search->setQuery(QStringLiteral("Biergarten"));
        QTRY_VERIFY(!search->busy());
        int row = -1;
        for (int i = 0; i < search->rowCount(); ++i) {
            if (search->osmPoi(i).value(QStringLiteral("id")).toString() == poiId) {
                row = i;
                break;
            }
        }
        QVERIFY(row >= 0);
        auto *results = sceneItem(window->contentItem(), QStringLiteral("searchResults"));
        QVERIFY(results);
        QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, row), Q_ARG(int, 2)));
        QQuickItem *result = nullptr;
        QTRY_VERIFY(QMetaObject::invokeMethod(results, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, result),
                                              Q_ARG(int, row)) && result && result->isVisible());
        touch = QTest::createTouchDevice();
        tap(result);
        if (QTest::currentTestFailed()) return;
        panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
        QTRY_VERIFY(panel && panel->isVisible());
        QCOMPARE(panel->property("osmPoi").toMap().value(QStringLiteral("id")).toString(), poiId);
        auto *context = QQmlEngine::contextForObject(window);
        QVERIFY(context);
        dialog = context->objectForName(QStringLiteral("deleteOsmPoi"));
        QVERIFY(dialog);
    }

    void openConfirmation()
    {
        waitForLayers(window);
        if (QTest::currentTestFailed()) return;
        auto *actions = sceneItem(window->contentItem(), QStringLiteral("openPlaceActions"));
        QTRY_VERIFY(panel->isVisible() && actions && actions->isVisible() && actions->isEnabled()
                    && actions->width() > 0 && actions->height() > 0
                    && window->contentItem()->contains(sceneCenter(actions)));
        tapPlaceAction(window, touch, "deleteOsmPoi");
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY(dialog->property("opened").toBool());
    }

    void respond(const QString &name, const char *signal)
    {
        QQmlExpression expression(QQmlEngine::contextForObject(dialog), dialog,
                                  QStringLiteral("standardButton(QQC.Dialog.%1)").arg(name));
        auto *button = expression.evaluate().value<QQuickItem *>();
        QVERIFY2(button, qPrintable(expression.error().toString()));
        QTRY_VERIFY(button->isVisible() && button->isEnabled());
        QSignalSpy response(dialog, signal);
        QVERIFY(response.isValid());
        tap(button);
        if (QTest::currentTestFailed()) return;
        QTRY_COMPARE(response.size(), 1);
        QTRY_VERIFY(!dialog->property("visible").toBool());
    }
};
}

void OsmEditingTest::confirmsRealPoiDeletionWithTouch()
{
    PoiConfirmationFixture fixture;
    fixture.selectRealPoi();
    if (QTest::currentTestFailed()) return;
    fixture.openConfirmation();
    if (QTest::currentTestFailed()) return;
    fixture.respond(QStringLiteral("Cancel"), SIGNAL(rejected()));
    if (QTest::currentTestFailed()) return;
    QVERIFY(fixture.edits->drafts().isEmpty());
    QVERIFY(fixture.panel->isVisible());

    fixture.openConfirmation();
    if (QTest::currentTestFailed()) return;
    fixture.respond(QStringLiteral("Ok"), SIGNAL(accepted()));
    if (QTest::currentTestFailed()) return;
    QTRY_COMPARE(fixture.edits->drafts().size(), 1);
    QTRY_VERIFY(!fixture.panel->isVisible());
    OsmPoiEdits reopened(fixture.directory.filePath(QStringLiteral("poi.sqlite")));
    QCOMPARE(reopened.drafts().size(), 1);
    const auto draft = reopened.draft(poiId);
    QCOMPARE(draft.value(QStringLiteral("id")).toString(), poiId);
    QCOMPARE(draft.value(QStringLiteral("action")).toString(), QStringLiteral("delete"));
}
