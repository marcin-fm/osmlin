#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/search/ClearActionGeometry.h"
#include "places/Favorites.h"

#include <QAccessible>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::filtersFavoritesFromPhone()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(favorites.add(QStringLiteral("River walk"), QStringLiteral("Travel"), {24.15, 56.93}));
    QVERIFY(favorites.add(QStringLiteral("City park"), QStringLiteral("Outdoors"), {24.16, 56.94}));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                          {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("favoritesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteList")));
    auto *list = sceneItem(window->contentItem(), QStringLiteral("favoriteList"));
    QTRY_COMPARE(list->property("count").toInt(), 2);
    QVERIFY(!favorites.importGpx(QUrl(QStringLiteral("https://example.invalid/test.gpx"))));
    auto *error = sceneItem(window->contentItem(), QStringLiteral("favoritesError"));
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), favorites.error());

    auto *search = sceneItem(window->contentItem(), QStringLiteral("favoriteSearch"));
    QVERIFY(search);
    QVERIFY(search->setProperty("text", QStringLiteral("river")));
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"))
                && sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"))
                       ->property("name").toString() == QStringLiteral("River walk"));

    auto *empty = sceneItem(window->contentItem(), QStringLiteral("favoritesEmptyMessage"));
    QVERIFY(empty);
    for (const auto &query : {QStringLiteral("riverx"), QStringLiteral("outdoorx")}) {
        QVERIFY(search->setProperty("text", query));
        QTRY_COMPARE(list->property("count").toInt(), 0);
        QTRY_VERIFY(empty->isVisible());
        QCOMPARE(empty->property("text").toString(), QStringLiteral("No matching favorites"));
        QCOMPARE(empty->property("explanation").toString(), QStringLiteral("Edit or clear the search to see your favorites."));
    }
    QVERIFY(search->setProperty("text", QStringLiteral("OUTDOOR")));
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"))
                && sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"))
                       ->property("name").toString() == QStringLiteral("City park"));
    auto *clear = sceneItem(window->contentItem(), QStringLiteral("clearSearchAction"));
    QTRY_VERIFY(clear && clear->isVisible());
    auto *accessibleClear = QAccessible::queryAccessibleInterface(clear);
    QVERIFY(accessibleClear);
    QCOMPARE(accessibleClear->role(), QAccessible::Button);
    QCOMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Clear search"));
    {
        class ClearTranslator final : public QTranslator {
        public:
            QString translate(const char *, const char *source, const char *, int) const override {
                return QByteArray(source) == "Clear search" ? QStringLiteral("Suche löschen") : QString();
            }
            bool isEmpty() const override { return false; }
        } translator;
        QVERIFY(QCoreApplication::installTranslator(&translator));
        const auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
        engine.retranslate();
        QTRY_COMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Suche löschen"));
    }
    engine.retranslate();
    QTRY_COMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Clear search"));
    QVERIFY(accessibleClear->actionInterface());
    accessibleClear->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QTRY_COMPARE(search->property("text").toString(), QString());
    QTRY_VERIFY(search->hasActiveFocus());
    QVERIFY(!clear->isVisible());
    QTRY_COMPARE(list->property("count").toInt(), 2);
    QVERIFY(!empty->isVisible());
    QVERIFY(favorites.remove(1));
    QVERIFY(favorites.remove(0));
    QTRY_COMPARE(list->property("count").toInt(), 0);
    QTRY_VERIFY(empty->isVisible());
    QCOMPARE(empty->property("text").toString(), QStringLiteral("No favorites"));
    QVERIFY(search->setProperty("text", QStringLiteral("missing")));
    QTRY_COMPARE(empty->property("text").toString(), QStringLiteral("No favorites"));
    QVERIFY(search->setProperty("text", QString()));
    QVERIFY(favorites.add(QStringLiteral("River walk"), QStringLiteral("Travel"), {24.15, 56.93}));
    QVERIFY(favorites.add(QStringLiteral("City park"), QStringLiteral("Outdoors"), {24.16, 56.94}));
    QTRY_COMPARE(list->property("count").toInt(), 2);
    auto *touch = QTest::createTouchDevice();
    {
        const auto direction = QGuiApplication::layoutDirection();
        QVERIFY(search->setProperty("text", QStringLiteral("a long favorite query that fills the search field")));
        qInfo() << "application layout direction" << direction;
        saveScreenshot(window, direction == Qt::RightToLeft ? QStringLiteral("favorites-clear-rtl.png")
                                                           : QStringLiteral("favorites-clear-ltr.png"));
        for (const bool right : {false, true}) {
            QVERIFY(search->setProperty("text", QStringLiteral("a long favorite query that fills the search field")));
            QTRY_VERIFY(clear->isVisible());
            ClearActionGeometry::tapEdge(window, touch, clear, right);
            QVERIFY(!QTest::currentTestFailed());
            QTRY_COMPARE(search->property("text").toString(), QString());
            QTRY_VERIFY(search->hasActiveFocus());
            ClearActionGeometry::verifyInsetAfterClear(search, clear, direction == Qt::RightToLeft);
            QTest::qWait(300);
            ClearActionGeometry::verifyInsetAfterClear(search, clear, direction == Qt::RightToLeft);
        }
        QVERIFY(search->setProperty("text", QStringLiteral("a long favorite query that fills the search field")));
        QTRY_VERIFY(clear->isVisible());
        ClearActionGeometry::verify(window, search, clear, true, direction == Qt::RightToLeft);
        QTest::qWait(300);
        ClearActionGeometry::verify(window, search, clear, true, direction == Qt::RightToLeft);
        QVERIFY(!QTest::currentTestFailed());
    }
}
