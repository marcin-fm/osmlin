#include "OfflineMapsTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QDir>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>
#include <QUrl>
#include <QVariant>

#include <memory>

using namespace MapViewTestSupport;

void OfflineMapsTest::confirmsActiveDownloadCancellationOnPhone()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTcpSocket *request = nullptr;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        request = server.nextPendingConnection();
        connect(request, &QTcpSocket::readyRead, request, [request] {
            request->readAll();
            request->write("HTTP/1.1 200 OK\r\nContent-Length: 1000000\r\nConnection: keep-alive\r\n\r\n");
            request->flush();
        });
    });

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(MapDownloadFixtures::writeFile(catalogPath, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions><region type=\"map\" name=\"New_region_2.obf.zip\" "
        "containerSize=\"1000000\"/><wiki type=\"wikimap\" name=\"New_region_2.wiki.obf.zip\" "
        "containerSize=\"1000000\"/></osmand_regions>", true)));
    const QUrl endpoint(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalogPath), endpoint);
    downloads.refresh();
    QTRY_COMPARE(downloads.rowCount(), 1);
    downloads.download(QStringLiteral("New_region_2.obf.zip"));
    QTRY_VERIFY(downloads.canCancel());
    QQmlApplicationEngine engine;
    QQmlComponent notifications(&engine);
    notifications.setData(R"(
        import QtQml
        QtObject {
            signal available()
            signal unavailable(string message)
            signal action(string operation, string actionName)
            function update(operation, title, text, actions, progress) {
                if (operation === "download")
                    available()
            }
            function remove(operation) {}
            function showResult(title, text) {}
        }
    )", QUrl());
    std::unique_ptr<QObject> notificationFixture(notifications.create());
    QVERIFY2(notificationFixture, qPrintable(notifications.errorString()));
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("backgroundNotifications"), QVariant::fromValue(notificationFixture.get())},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTRY_VERIFY(request);

    auto *touch = QTest::createTouchDevice();
    QVERIFY(QMetaObject::invokeMethod(window, "updateBackgroundNotifications"));
    window->close();
    const auto keepRunning = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("keepRunningInBackground"));
    };
    QTRY_VERIFY(keepRunning() && keepRunning()->isVisible() && keepRunning()->isEnabled());
    window->grabWindow();
    QVERIFY(CheckedTouch::tapControl(window, touch, keepRunning()));
    QTRY_VERIFY(!window->isVisible());
    QVERIFY(downloads.canCancel());
    QVERIFY(QMetaObject::invokeMethod(notificationFixture.get(), "action",
                                     Q_ARG(QString, QStringLiteral("download")),
                                     Q_ARG(QString, QStringLiteral("default"))));
    QVERIFY(QTest::qWaitForWindowExposed(window));
    waitForLayers(window);

    const auto cancel = [&] { return sceneItem(window->contentItem(), QStringLiteral("cancelDownloadButton")); };
    QTRY_VERIFY(cancel() && cancel()->isVisible());
    const auto storage = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineStorageSummary")); };
    QVERIFY(storage() && !storage()->isVisible());
    auto *cancelAccessible = QAccessible::queryAccessibleInterface(cancel());
    QVERIFY(cancelAccessible);
    QCOMPARE(cancelAccessible->text(QAccessible::Name), QStringLiteral("Cancel download"));
    auto *progress = sceneItem(window->contentItem(), QStringLiteral("mapDownloadProgress"));
    QVERIFY(progress && progress->isVisible());
    auto *progressAccessible = QAccessible::queryAccessibleInterface(progress);
    QVERIFY(progressAccessible);
    QCOMPARE(progressAccessible->text(QAccessible::Name), downloads.activity());
    QVERIFY(CheckedTouch::tapControl(window, touch, cancel()));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("confirmCancelDownloadDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(downloads.canCancel());

    QVERIFY(CheckedTouch::tapControl(window, touch, cancel()));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, sceneItem(window->contentItem(), QStringLiteral("keepDownloadButton"))));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(downloads.canCancel());

    QVERIFY(CheckedTouch::tapControl(window, touch, cancel()));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, sceneItem(window->contentItem(), QStringLiteral("confirmCancelDownloadButton"))));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QTRY_VERIFY(storage() && storage()->isVisible());
    QVERIFY(!downloads.canCancel());
    QVERIFY(downloads.installedMaps().isEmpty());
    QVERIFY(QDir(directory.path()).entryList({QStringLiteral(".map-*"), QStringLiteral(".extract-*")},
                                             QDir::Files | QDir::Hidden).isEmpty());

    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY(QMetaObject::invokeMethod(layers, "clear"));
    QVERIFY(QMetaObject::invokeMethod(window, "openWikipedia",
        Q_ARG(QVariant, QPointF(7.434, 43.747)), Q_ARG(QVariant, QStringLiteral("New region")),
        Q_ARG(QVariant, QString()), Q_ARG(QVariant, QVariant::fromValue(nullptr))));
    waitForLayers(window);
    auto *downloadAction = window->findChild<QObject *>(QStringLiteral("downloadWikipediaMap"));
    QVERIFY(downloadAction);
    const auto unavailable = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("wikiArticleUnavailable"));
    };
    QTRY_VERIFY(unavailable() && unavailable()->isVisible());
    QVERIFY(QMetaObject::invokeMethod(downloadAction, "trigger"));
    waitForLayers(window);
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapRow")); };
    QTRY_VERIFY(row() && row()->isVisible());
    QCOMPARE(row()->property("archiveName").toString(), QStringLiteral("New_region_2.wiki.obf.zip"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(CheckedTouch::tapControl(window, touch, row()));
    QTRY_VERIFY(downloads.canCancel());
    QVERIFY(!window->close());
    auto *closeDialog = window->findChild<QObject *>(QStringLiteral("backgroundCloseDialog"));
    QVERIFY(closeDialog);
    QTRY_VERIFY(closeDialog->property("opened").toBool());
    auto *stop = sceneItem(window->contentItem(), QStringLiteral("stopOperationsAndClose"));
    QVERIFY(stop && stop->isEnabled());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(CheckedTouch::tapControl(window, touch, stop));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QTRY_VERIFY(!window->isVisible());
    QVERIFY(downloads.installedMaps().isEmpty());
}
