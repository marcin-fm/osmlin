#include <OsmAndCore/QtExtensions.h>
#include "MapViewTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/poi/NativeSymbolMatcher.h"

#include <QGuiApplication>
#include <QJSValue>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QStyleHints>
#include <QtTest>
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <mutex>

using namespace MapViewTestSupport;

void MapViewTest::selectsCrowdedMapPoisWithTouch()
{
    const auto monaco = qEnvironmentVariable("OSMLIN_TEST_MONACO");
    if (monaco.isEmpty())
        QSKIP("Set OSMLIN_TEST_MONACO to a standard Monaco OBF.");
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(map);
    QVERIFY(panel);
    const QList<QUrl> maps{QUrl::fromLocalFile(monaco)};
    const QPointF center(7.42902, 43.73961);
    const QStringList categories{QStringLiteral("sustenance"), QStringLiteral("tourism"),
                                 QStringLiteral("shop"), QStringLiteral("transportation"),
                                 QStringLiteral("amenity"), QStringLiteral("leisure")};
    map->restoreMaps(maps, center, 17);
    QTRY_COMPARE(map->openedMaps(), maps);
    map->setPoiFilters({});
    map->setPoiCategories(categories);

    struct Observation { std::mutex mutex; QPoint point; unsigned frame = 0; unsigned swapped = 0; };
    const auto observation = std::make_shared<Observation>();
    const auto mapSize = map->size();
    map->m_renderObserver = [observation, mapSize, categories](OsmAnd::IMapRenderer *renderer, qreal scale) {
        QPoint matched;
        if (renderer && renderer->getZoom() == 17) {
            for (int y = 120; y < mapSize.height() - 100 && matched.isNull(); y += 8) {
                for (int x = 90; x < mapSize.width() - 90; x += 8) {
                    const auto hit = NativeSymbolMatcher::nearest(
                        *renderer, OsmAnd::PointI(qRound(x * scale), qRound(y * scale)), scale,
                        false, categories, {});
                    QSet<quint64> ids;
                    for (const auto &poi : hit.amenities)
                        ids.insert(poi->id.id);
                    if (ids == QSet<quint64>({536226668, 536226246})) {
                        matched = QPoint(x, y);
                        break;
                    }
                }
            }
        }
        const std::lock_guard lock(observation->mutex);
        observation->point = matched;
        ++observation->frame;
    };
    const auto swap = QObject::connect(window, &QQuickWindow::frameSwapped, window, [observation] {
        const std::lock_guard lock(observation->mutex);
        observation->swapped = observation->frame;
    }, Qt::DirectConnection);
    const auto cleanup = qScopeGuard([map, swap] {
        map->m_renderObserver = {};
        QObject::disconnect(swap);
    });
    const auto ready = [&] {
        std::lock_guard lock(observation->mutex);
        if (observation->point.isNull() || !observation->frame || observation->swapped != observation->frame) {
            map->update();
            return false;
        }
        return true;
    };
    QTRY_VERIFY_WITH_TIMEOUT(ready(), 15000);
    QPoint point;
    { const std::lock_guard lock(observation->mutex); point = observation->point; }
    const auto scene = map->mapToScene(point).toPoint();
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &position) {
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::qWait(60);
        QTest::touchEvent(window, touch).release(0, position, window);
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
    };
    QSignalSpy multiple(map, &MapView::multiplePoisSelected);
    QSignalSpy points(map, &MapView::mapPointSelected);
    QSignalSpy singles(map, &MapView::poiSelected);
    QSignalSpy opened(panel, SIGNAL(openedChanged()));
    QVERIFY(opened.isValid());
    tap(scene);
    QTRY_COMPARE_WITH_TIMEOUT(multiple.size(), 1, 5000);
    QCOMPARE(points.size(), 0);
    QCOMPARE(singles.size(), 0);
    QVERIFY(!panel->property("opened").toBool());
    auto *chooser = window->findChild<QObject *>(QStringLiteral("multiplePoiChooser"));
    QVERIFY(chooser);
    QTRY_VERIFY(chooser->property("opened").toBool());
    const auto choices = multiple.first().first().toList();
    QCOMPARE(choices.size(), 2);
    QSet<QString> ids;
    for (const auto &choice : choices)
        ids.insert(choice.toMap().value(QStringLiteral("osmPoi")).toMap().value(QStringLiteral("id")).toString());
    QCOMPARE(ids, QSet<QString>({QStringLiteral("268113334"), QStringLiteral("268113123")}));
    const auto second = choices.at(1).toMap();
    const auto name = second.value(QStringLiteral("name")).toString();
    const auto category = second.value(QStringLiteral("category")).toString();
    const auto id = second.value(QStringLiteral("osmPoi")).toMap().value(QStringLiteral("id")).toString();
    saveScreenshot(window, QStringLiteral("crowded-poi-chooser.png"));
    QQuickItem *row = nullptr;
    QTRY_VERIFY((row = visibleItemWithText(window, name + QStringLiteral(" — ") + category)));
    tap(sceneCenter(row));
    QTRY_VERIFY(panel->property("opened").toBool());
    QCOMPARE(panel->property("placeName").toString(), name);
    auto panelPoi = panel->property("osmPoi");
    if (panelPoi.metaType() == QMetaType::fromType<QJSValue>())
        panelPoi = panelPoi.value<QJSValue>().toVariant();
    QCOMPARE(panelPoi.toMap().value(QStringLiteral("id")).toString(), id);
    QCOMPARE(opened.size(), 1);
    QCOMPARE(singles.size(), 1);
    QCOMPARE(singles.first().at(4).toMap().value(QStringLiteral("id")).toString(), id);
    saveScreenshot(window, QStringLiteral("crowded-poi-second.png"));
    QQuickItem *close = nullptr;
    QTRY_VERIFY((close = sceneItem(panel, QStringLiteral("closePlace"))) && close->isVisible());
    tap(sceneCenter(close));
    QTRY_VERIFY(!panel->property("opened").toBool());
    opened.clear();
    multiple.clear();
    tap(scene);
    QTRY_COMPARE_WITH_TIMEOUT(multiple.size(), 1, 5000);
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(chooser, "reject"));
    QTRY_VERIFY(!chooser->property("opened").toBool());
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 200);
    QCOMPARE(opened.size(), 0);
    QVERIFY(!panel->property("opened").toBool());
    QCOMPARE(points.size(), 0);
    QCOMPARE(singles.size(), 1); // Cancel emits no further selection.
    saveScreenshot(window, QStringLiteral("crowded-poi-cancel.png"));
}
