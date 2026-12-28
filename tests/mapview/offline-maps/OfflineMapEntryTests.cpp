#include "OfflineMapsTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "offline-maps/MapDownloads.h"
#include "articles/TravelGuide.h"

#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace MapViewTestSupport;

void OfflineMapsTest::opensOfflineMapsFromNotificationAndWikipediaRequest_data()
{
    QTest::addColumn<bool>("notification");
    QTest::newRow("notification") << true;
    QTest::newRow("wikipedia") << false;
}

void OfflineMapsTest::opensOfflineMapsFromNotificationAndWikipediaRequest()
{
    QFETCH(bool, notification);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.gz"))));
    QSettings settings(directory.filePath(QStringLiteral("travel.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);

    QQmlApplicationEngine engine;
    QQmlComponent notifications(&engine);
    notifications.setData(R"(
        import QtQml
        QtObject {
            signal available()
            signal unavailable(string message)
            signal action(string operation, string actionName)
            function update(operation, title, text, actions, progress) {}
            function remove(operation) {}
            function showResult(title, text) {}
        }
    )", QUrl());
    std::unique_ptr<QObject> notificationFixture(notifications.create());
    QVERIFY2(notificationFixture, qPrintable(notifications.errorString()));
    engine.setInitialProperties({
        {QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
        {QStringLiteral("travelGuide"), QVariant::fromValue(&guide)},
        {QStringLiteral("backgroundNotifications"), QVariant::fromValue(notificationFixture.get())},
        {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}
    });
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY(QMetaObject::invokeMethod(layers, "clear"));

    downloads.setView(MapDownloads::LocalMaps);
    if (notification) {
        QVERIFY(QMetaObject::invokeMethod(notificationFixture.get(), "action",
            Q_ARG(QString, QStringLiteral("download")), Q_ARG(QString, QStringLiteral("default"))));
        waitForLayers(window);
        QCOMPARE(layers->property("depth").toInt(), 2);
        QCOMPARE(downloads.view(), MapDownloads::LocalMaps);
        return;
    }

    const QPointF location(7.434, 43.747);
    const QString title = QStringLiteral("Monaco");
    auto *articleWorkflow = window->findChild<QObject *>(QStringLiteral("articleReturnWorkflow"));
    QVERIFY(articleWorkflow);
    QVERIFY(QMetaObject::invokeMethod(articleWorkflow, "openWikipedia",
        Q_ARG(QVariant, QVariant(location)), Q_ARG(QVariant, title),
        Q_ARG(QVariant, QString()), Q_ARG(QVariant, QVariant::fromValue(nullptr))));
    waitForLayers(window);
    auto *wikiPage = window->findChild<QObject *>(QStringLiteral("wikiArticlePage"));
    QVERIFY(wikiPage);
    auto *downloadAction = wikiPage->findChild<QObject *>(QStringLiteral("downloadWikipediaMap"));
    QVERIFY(downloadAction && QMetaObject::invokeMethod(downloadAction, "trigger"));
    waitForLayers(window);
    QCOMPARE(layers->property("depth").toInt(), 2);
    QCOMPARE(downloads.view(), MapDownloads::AllMaps);
    QCOMPARE(downloads.filter(), QString());
    QCOMPARE(downloads.catalogType(), int(MapCatalog::Type::Wikipedia));
}
