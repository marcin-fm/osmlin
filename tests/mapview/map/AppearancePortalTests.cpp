#include "MapViewTest.h"
#include "MockAppearancePortal.h"
#include "desktop/PhonePalette.h"
#include "map/MapView.h"

#include <QDBusConnection>
#include <QGuiApplication>
#include <QScopeGuard>
#include <QStyleHints>
#include <QtTest>

void MapViewTest::portalAppTheme()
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
}
