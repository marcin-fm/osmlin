#include "MapViewTest.h"
#include "mapview/backup/CloudServer.h"
#include "mapview/backup/CloudTouch.h"
#include "mapview/TestSupport.h"
#include "backup/CloudBackup.h"

#include <QAccessible>
#include <QCryptographicHash>
#include <QDateTime>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;
using CloudBackupTestSupport::CloudServer;
using CloudBackupTestSupport::tapControl;

void MapViewTest::rejectsMalformedCloudRegistrationError()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token","error":"bad"})"},
        {"200 OK", R"({"id":"1","accesstoken":"token","error":null})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.state(), CloudBackup::SignedOut);
    QVERIFY(!cloud.error().isEmpty());
    cloud.begin("test@example.org", true);
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedIn);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(server.requests.size(), 3);
}

void MapViewTest::reportsCloudAccountServiceErrors()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":4,"message":"No order id"}})"},
        {"503 Unavailable", R"({"error":{"errorCode":6,"message":"Temporarily unavailable"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":999,"message":"Account requires administrator review"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":999,"message":"<a href='https://example.org'>click</a>"}})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().contains("subscription"));
    QVERIFY(cloud.state() != CloudBackup::SignedIn);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().contains("temporarily unavailable"));
    QVERIFY(cloud.state() != CloudBackup::SignedIn);
    for (int i = 0; i < 2; ++i) {
        cloud.begin("test@example.org", true);
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(cloud.error(), QStringLiteral("OsmAnd Cloud did not return the expected response."));
        QVERIFY(cloud.state() != CloudBackup::SignedIn);
    }
    QCOMPARE(server.requests.size(), 4);
}

void MapViewTest::reportsCloudSubscriptionAccountWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":109,"message":"Subscription: user was already signed up as owner@example.org"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":109,"message":"user was already signed up as <b>owner@example.org</b>"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":109,"message":"user was already signed up as owner@example.org\nsecret"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":109}})"},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&cloud)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    QTRY_VERIFY(item("cloudEmail") && item("cloudEmail")->isVisible());
    QVERIFY(item("cloudEmail")->setProperty("text", QStringLiteral("test@example.org")));
    for (int i = 0; i < 4; ++i) {
        QVERIFY(tapControl(window, touch, "cloudSignIn"));
        QTRY_COMPARE(server.requests.size(), i + 1);
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(cloud.state(), CloudBackup::SignedOut);
        auto *error = item("cloudBackupError");
        QTRY_VERIFY(error && error->isVisible());
        const auto expected = i == 0
            ? QStringLiteral("This subscription is already linked to another account: owner@example.org.")
            : QStringLiteral("This subscription is already linked to another account.");
        QCOMPARE(cloud.error(), expected);
        QCOMPARE(error->property("text").toString(), expected);
        auto *accessible = QAccessible::queryAccessibleInterface(error);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), expected);
        if (i == 0) {
            QTest::qWait(1000); // Allow the inline-message reveal animation to finish.
            saveScreenshot(window, QStringLiteral("phone-cloud-linked-account.png"));
            auto *page = item("cloudBackupPage");
            QVERIFY(page);
            auto *scroll = page->property("flickable").value<QQuickItem *>();
            QVERIFY(scroll);
            const QPoint bottom = scroll->mapToScene({8, scroll->height() * 3 / 4}).toPoint();
            const QPoint top = scroll->mapToScene({8, scroll->height() / 4}).toPoint();
            const auto swipe = [&](const QPoint &from, const QPoint &to) {
                QTest::touchEvent(window, touch).press(0, from, window);
                QTest::qWait(50);
                QTest::touchEvent(window, touch).move(0, (from + to) / 2, window);
                QTest::qWait(50);
                QTest::touchEvent(window, touch).move(0, to, window);
                QTest::qWait(50);
                QTest::touchEvent(window, touch).release(0, to, window);
            };
            const bool scrollable = !scroll->property("atYEnd").toBool();
            for (int gesture = 0; gesture < 8 && !scroll->property("atYEnd").toBool(); ++gesture) {
                swipe(bottom, top);
                QTRY_VERIFY(!scroll->property("moving").toBool());
            }
            QVERIFY(scroll->property("atYEnd").toBool());
            if (scrollable) {
                saveScreenshot(window, QStringLiteral("phone-cloud-linked-account-bottom.png"));
                for (int gesture = 0; gesture < 8 && !scroll->property("atYBeginning").toBool(); ++gesture) {
                    swipe(top, bottom);
                    QTRY_VERIFY(!scroll->property("moving").toBool());
                }
                QVERIFY(scroll->property("atYBeginning").toBool());
            }
        }
    }
    QVERIFY(tapControl(window, touch, "cloudSignIn"));
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedIn);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QTRY_VERIFY(!item("cloudBackupError")->isVisible());
    QCOMPARE(server.requests.size(), 6);
}

void MapViewTest::retriesCloudDeviceRegistrationAfterOutage()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"404 Not Found", "{}"},
        {"503 Unavailable", R"({"error":{"errorCode":101}})"},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    for (int i = 0; i < 2; ++i) {
        cloud.begin("test@example.org", true);
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(cloud.state(), CloudBackup::SignedOut);
        QVERIFY(cloud.error().contains("temporarily unavailable"));
    }
    cloud.begin("test@example.org", true);
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedIn);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(server.requests.size(), 4);
}

void MapViewTest::resendsCloudSignupCodeAsLogin()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":103}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"503 Unavailable", "{}"},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin("test@example.org", false);
    QTRY_COMPARE(cloud.state(), CloudBackup::CodeRequired);
    const auto key = QStringLiteral("cloud/codeSent/") + QString::fromLatin1(
        QCryptographicHash::hash(QByteArray("test@example.org"), QCryptographicHash::Sha256).toHex());
    const auto initialSent = settings.value(key).toLongLong();
    QVERIFY(initialSent > 0);
    QVERIFY(!cloud.codeResendDue());
    settings.setValue(key, QDateTime::currentMSecsSinceEpoch() + 600000);
    QVERIFY(!cloud.codeResendDue());
    const auto expired = QDateTime::currentMSecsSinceEpoch() - 600001;
    settings.setValue(key, expired);
    QVERIFY(cloud.codeResendDue());
    QCOMPARE(server.requests.at(1).fields.queryItemValue("login"), QStringLiteral("false"));
    cloud.resend();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.state(), CloudBackup::CodeRequired);
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(settings.value(key).toLongLong(), expired);
    QVERIFY(cloud.codeResendDue());
    QCOMPARE(server.requests.at(2).fields.queryItemValue("login"), QStringLiteral("true"));
    cloud.resend();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.state(), CloudBackup::CodeRequired);
    QVERIFY(cloud.error().isEmpty());
    QVERIFY(settings.value(key).toLongLong() > expired);
    QVERIFY(!cloud.codeResendDue());
    QCOMPARE(server.requests.at(3).fields.queryItemValue("login"), QStringLiteral("true"));
    cloud.verify("123456");
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedIn);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 6);
}

void MapViewTest::resendsExpiredCloudCodeWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":104}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"503 Unavailable", "{}"},
        {"200 OK", R"({"status":"ok"})"}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.begin("test@example.org", true);
    QTRY_COMPARE(backup.state(), CloudBackup::CodeRequired);
    const auto key = QStringLiteral("cloud/codeSent/") + QString::fromLatin1(
        QCryptographicHash::hash(QByteArray("test@example.org"), QCryptographicHash::Sha256).toHex());
    settings.setValue(key, QDateTime::currentMSecsSinceEpoch() - 600001);
    settings.sync();
    QSettings reopened(directory.filePath("settings.ini"), QSettings::IniFormat);
    QCOMPARE(reopened.value(key).toLongLong(), settings.value(key).toLongLong());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&] {
        QTRY_VERIFY(item("cloudCodeMissing") && item("cloudCodeMissing")->isVisible()
                    && item("cloudCodeMissing")->isEnabled());
        const auto position = sceneCenter(item("cloudCodeMissing"));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    tap();
    QTRY_COMPARE(server.requests.size(), 3);
    QTRY_VERIFY(!backup.busy());
    QVERIFY(!backup.error().isEmpty());
    QVERIFY(backup.codeResendDue());
    QVERIFY(!item("cloudCodeHelp")->isVisible());
    tap();
    QTRY_COMPARE(server.requests.size(), 4);
    QTRY_VERIFY(!backup.busy());
    QVERIFY(backup.error().isEmpty());
    QVERIFY(!backup.codeResendDue());
    tap();
    QTRY_VERIFY(item("cloudCodeHelp")->isVisible());
    QCOMPARE(server.requests.size(), 4);
}
