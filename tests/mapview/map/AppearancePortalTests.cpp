#include "mapview/map/scenarios/MapScenariosTest.h"
#include "MockAppearancePortal.h"
#include "desktop/PhonePalette.h"
#include "map/MapView.h"

#include <QDBusConnection>
#include <QGuiApplication>
#include <QScopeGuard>
#include <QStyleHints>
#include <QtTest>

namespace {
class SchemeObserver : public QObject
{
public:
    int publications = 0;
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::DynamicPropertyChange
            && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == EffectiveColorScheme::propertyName)
            ++publications;
        return false;
    }
};

void delayedAppearanceReads(MapView &map, QDBusConnection bus)
{
    const auto name = QStringLiteral("delayed-appearance");
    auto service = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
    auto disconnect = qScopeGuard([&] { QDBusConnection::disconnectFromBus(name); });
    QVERIFY(service.isConnected());
    QVERIFY(service.baseService() != bus.baseService());
    QThread thread;
    MockAppearancePortal portal;
    QDBusMessage request;
    QObject receiver;
    portal.defer = [&](QDBusMessage message) {
        QMetaObject::invokeMethod(&receiver, [&request, message] { request = message; }, Qt::QueuedConnection);
    };
    auto *owner = portal.thread();
    portal.moveToThread(&thread);
    thread.start();
    const auto path = QStringLiteral("/org/freedesktop/portal/desktop");
    auto stop = qScopeGuard([&] {
        service.unregisterService(QStringLiteral("org.freedesktop.portal.Desktop"));
        QMetaObject::invokeMethod(&portal, [&] {
            service.unregisterObject(path);
            portal.moveToThread(owner);
        }, Qt::BlockingQueuedConnection);
        thread.quit();
        thread.wait();
    });
    // QtDBus creates an adaptor connector parented to the exported object.
    bool registered = false;
    QVERIFY(QMetaObject::invokeMethod(&portal, [&] {
        registered = service.registerObject(path, &portal,
            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    }, Qt::BlockingQueuedConnection));
    QVERIFY(registered);
    QVERIFY(service.registerService(QStringLiteral("org.freedesktop.portal.Desktop")));
    const auto received = [&] {
        return request.service() == bus.baseService() && request.member() == QStringLiteral("Read")
            && request.arguments() == QVariantList{QStringLiteral("org.freedesktop.appearance"),
                                                   QStringLiteral("color-scheme")};
    };
    const auto darkReply = [&] {
        return request.createReply(QVariant::fromValue(QDBusVariant(uint(1))));
    };
    {
        PhonePalette controller(nullptr, {}, true);
        QTRY_VERIFY(received());
        const auto initial = EffectiveColorScheme::owned();
        QVERIFY(service.send(request.createErrorReply(QDBusError::Failed, QStringLiteral("Read failed"))));
        QTRY_VERIFY(!controller.findChild<QDBusPendingCallWatcher *>());
        QCOMPARE(EffectiveColorScheme::owned(), initial);
        request = {};
    }
    {
        PhonePalette cancelled(nullptr, {}, true);
        QTRY_VERIFY(received());
        QVERIFY(cancelled.findChild<QDBusPendingCallWatcher *>());
    }
    {
        SchemeObserver observer;
        qApp->installEventFilter(&observer);
        QVERIFY(service.send(darkReply()));
        // A later message on the same connection fences the discarded reply.
        const auto call = QDBusMessage::createMethodCall(bus.baseService(), QStringLiteral("/"),
            QStringLiteral("org.freedesktop.DBus.Peer"), QStringLiteral("Ping"));
        QDBusPendingCallWatcher ping(service.asyncCall(call));
        QTRY_VERIFY(ping.isFinished());
        QVERIFY(!ping.isError());
        QCOMPARE(observer.publications, 0);
        QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Unknown);
        request = {};
    }
    {
        PhonePalette current(nullptr, {}, true);
        QTRY_VERIFY(received());
        for (uint value : {1u, 2u}) {
            QMetaObject::invokeMethod(&portal, [&, value] {
                emit portal.SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                                           QStringLiteral("color-scheme"), QDBusVariant(value));
            }, Qt::QueuedConnection);
            QTRY_COMPARE(EffectiveColorScheme::owned(), value == 1 ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
        }
        QVERIFY(current.findChild<QDBusPendingCallWatcher *>());
        QVERIFY(service.send(darkReply()));
        QTRY_VERIFY(!current.findChild<QDBusPendingCallWatcher *>());
        QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Light);
        QVERIFY(!map.nightColors());
    }
    QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Unknown);
}
}

void MapScenariosTest::portalAppTheme()
{
    if (!qEnvironmentVariableIsSet("OSMLIN_TEST_MOCK_SCHEME_PORTAL"))
        QSKIP("Requires a private session bus");
    const auto palette = QGuiApplication::palette();
    const auto schemePath = qApp->property("KDE_COLOR_SCHEME_PATH");
    auto restore = qScopeGuard([&] {
        qApp->setProperty("KDE_COLOR_SCHEME_PATH", schemePath);
        QGuiApplication::setPalette(palette);
    });
    auto bus = QDBusConnection::sessionBus();
    QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.portal.Desktop")));
    MockAppearancePortal portal;
    QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), &portal,
                               QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    auto cleanup = qScopeGuard([&] {
        bus.unregisterObject(QStringLiteral("/org/freedesktop/portal/desktop"));
        bus.unregisterService(QStringLiteral("org.freedesktop.portal.Desktop"));
    });
    const bool platformNight = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    MapView map;
    map.setPalette(MapView::AppTheme);
    {
        PhonePalette controller(nullptr, {}, true);
        QTRY_COMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Dark);
        QVERIFY(map.nightColors());
        emit portal.SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                                   QStringLiteral("color-scheme"), QDBusVariant(uint(2)));
        QTRY_COMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Light);
        QVERIFY(!map.nightColors());
        emit portal.SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                                   QStringLiteral("color-scheme"), QDBusVariant(uint(0)));
        if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Unknown)
            QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Light);
    }
    QCOMPARE(EffectiveColorScheme::owned(), Qt::ColorScheme::Unknown);
    QCOMPARE(map.nightColors(), platformNight);
    bus.unregisterObject(QStringLiteral("/org/freedesktop/portal/desktop"));
    QVERIFY(bus.unregisterService(QStringLiteral("org.freedesktop.portal.Desktop")));
    cleanup.dismiss();
    delayedAppearanceReads(map, bus);
}
