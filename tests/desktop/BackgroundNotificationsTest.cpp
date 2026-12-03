#include "desktop/BackgroundNotifications.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QSignalSpy>
#include <QtTest>

class NotificationFixture : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    int calls = 0;
    uint replacement = 0;
    QStringList actions;
    QString body;
    QVariantMap hints;
    uint closedId = 0;
    int timeout = 0;
public slots:
    uint Notify(const QString &, uint replace, const QString &, const QString &, const QString &text,
                const QStringList &buttons, const QVariantMap &values, int expiry)
    {
        ++calls;
        replacement = replace;
        actions = buttons;
        body = text;
        hints = values;
        timeout = expiry;
        return replace ? replace : 42;
    }
    void CloseNotification(uint id) { closedId = id; }
signals:
    void ActionInvoked(uint id, const QString &action);
    void NotificationClosed(uint id, uint reason);
};

class BackgroundNotificationsTest : public QObject
{
    Q_OBJECT
private slots:
    void updatesActionsAndClose()
    {
        auto bus = QDBusConnection::sessionBus();
        NotificationFixture fixture;
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.Notifications")));
        QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/Notifications"), &fixture,
                                   QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        BackgroundNotifications notifications(bus);
        QSignalSpy action(&notifications, &BackgroundNotifications::action);
        notifications.update("download", "Downloads", "First", {"default", "Open", "cancel", "Cancel"}, 25);
        QTRY_COMPARE(fixture.calls, 1);
        QTRY_VERIFY(!fixture.actions.isEmpty());
        QCOMPARE(fixture.hints.value("value").toInt(), 25);
        notifications.update("download", "Downloads", "Second", {"default", "Open", "cancel", "Cancel"}, 50);
        QTRY_COMPARE(fixture.calls, 2);
        QCOMPARE(fixture.replacement, 42u);
        QCOMPARE(fixture.body, QStringLiteral("Second"));
        emit fixture.ActionInvoked(42, "cancel");
        QTRY_COMPARE(action.size(), 1);
        QCOMPARE(action.at(0).at(0).toString(), QStringLiteral("download"));
        QCOMPARE(action.at(0).at(1).toString(), QStringLiteral("cancel"));
        emit fixture.ActionInvoked(42, "unknown");
        QTest::qWait(20);
        QCOMPARE(action.size(), 1);
        QSignalSpy unavailable(&notifications, &BackgroundNotifications::unavailable);
        emit fixture.NotificationClosed(42, 2);
        QTRY_COMPARE(unavailable.size(), 1);
        notifications.update("download", "Downloads", "Second", {"default", "Open", "cancel", "Cancel"}, 50);
        QTRY_COMPARE(fixture.calls, 3);
        QCOMPARE(fixture.replacement, 0u);
        notifications.remove("download");
        QTRY_COMPARE(fixture.closedId, 42u);
        notifications.showResult("Download failed", "<invalid map>");
        QTRY_COMPARE(fixture.calls, 4);
        QCOMPARE(fixture.replacement, 0u);
        QCOMPARE(fixture.body, QStringLiteral("&lt;invalid map&gt;"));
        QVERIFY(!fixture.hints.contains("resident"));
        QCOMPARE(fixture.timeout, -1);
        bus.unregisterObject(QStringLiteral("/org/freedesktop/Notifications"));
        bus.unregisterService(QStringLiteral("org.freedesktop.Notifications"));
    }
    void missingServiceReportsFailure()
    {
        BackgroundNotifications notifications;
        QSignalSpy errors(&notifications, &BackgroundNotifications::unavailable);
        notifications.update("navigation", "Navigation", "Paused", {"default", "Open"});
        QTRY_COMPARE(errors.size(), 1);
    }
};

QTEST_GUILESS_MAIN(BackgroundNotificationsTest)
#include "BackgroundNotificationsTest.moc"
