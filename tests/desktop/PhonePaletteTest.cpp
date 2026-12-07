#include "desktop/PhonePalette.h"

#include <QTest>

class PhonePaletteTest : public QObject
{
    Q_OBJECT
private slots:
    void respectsExplicitStyle()
    {
        QVERIFY(PhonePalette::shouldManage("Phosh:GNOME", {}, {}, {}));
        QVERIFY(!PhonePalette::shouldManage("GNOME", {}, {}, {}));
        QVERIFY(!PhonePalette::shouldManage("Phosh", "Material", {}, {}));
        QVERIFY(!PhonePalette::shouldManage("Phosh", {}, "kde", {}));
        QVERIFY(!PhonePalette::shouldManage("Phosh", {}, {}, {"-style", "Fusion"}));
        QVERIFY(!PhonePalette::shouldManage("Phosh", {}, {}, {"-platformtheme", "gtk3"}));
        QVERIFY(!PhonePalette::shouldManage("Phosh", {}, {}, {}, "0"));
        QVERIFY(!PhonePalette::shouldManage("Phosh", {}, {}, {}, {}, true));
        QVERIFY(!PhonePalette::shouldManage("Phosh", {}, {}, {}, {}, false, "/tmp/custom.conf"));
    }

    void initiallyDarkThenLight()
    {
        QPalette dark;
        dark.setColor(QPalette::Window, QColor("#101010"));
        QGuiApplication::setPalette(dark);
        PhonePalette controller;
        controller.apply(Qt::ColorScheme::Unknown);
        QCOMPARE(QGuiApplication::palette().color(QPalette::Window), QColor("#101010"));
        controller.updatePortal(QVariant::fromValue(uint(2)));
        QCOMPARE(QGuiApplication::palette().color(QPalette::Window), QColor("#101010"));
        controller.updatePortal(QVariant::fromValue(uint(1)));
        QCOMPARE(QGuiApplication::palette().color(QPalette::Window), QColor("#101010"));
    }

    void switchesAndRestores()
    {
        QPalette original = QGuiApplication::palette();
        original.setColor(QPalette::Window, QColor("#faf9f8"));
        original.setColor(QPalette::WindowText, QColor("#202124"));
        QGuiApplication::setPalette(original);
        QPalette platform = original;
        PhonePalette controller(nullptr, [&platform] { QGuiApplication::setPalette(platform); });
        controller.apply(Qt::ColorScheme::Dark);
        const QPalette dark = QGuiApplication::palette();
        QCOMPARE(dark.color(QPalette::Window), QColor("#202124"));
        QCOMPARE(dark.color(QPalette::WindowText), QColor("#f1f3f4"));
        QCOMPARE(dark.color(QPalette::Base), QColor("#292a2d"));
        QCOMPARE(dark.color(QPalette::Text), QColor("#f1f3f4"));
        QCOMPARE(dark.color(QPalette::Button), QColor("#35363a"));
        QCOMPARE(dark.color(QPalette::ButtonText), QColor("#f1f3f4"));
        controller.apply(Qt::ColorScheme::Light);
        QCOMPARE(QGuiApplication::palette(), original);
        controller.updatePortal(QVariant::fromValue(uint(1)));
        QCOMPARE(QGuiApplication::palette().color(QPalette::Window), QColor("#202124"));
        controller.updatePortal(QVariant::fromValue(uint(2)));
        QCOMPARE(QGuiApplication::palette(), original);
        controller.updatePortal(QVariant::fromValue(uint(1)));
        controller.updatePortal(QVariant::fromValue(uint(0)));
        const QPalette afterDefault = QGuiApplication::palette();
        controller.updatePortal(QVariant::fromValue(uint(99)));
        QCOMPARE(QGuiApplication::palette(), afterDefault);
        controller.updatePortal(QVariant::fromValue(QDBusVariant(QVariant::fromValue(uint(1)))));
        QCOMPARE(QGuiApplication::palette().color(QPalette::Window), QColor("#202124"));
        controller.updatePortal(QVariant::fromValue(uint(2)));
        QCOMPARE(QGuiApplication::palette(), original);
    }

    void reacquiresChangedPlatformOnExplicitLight()
    {
        QPalette platform;
        platform.setColor(QPalette::Window, QColor("#fafafa"));
        QGuiApplication::setPalette(platform);
        PhonePalette controller(nullptr, [&platform] { QGuiApplication::setPalette(platform); });
        controller.updatePortal(QVariant::fromValue(uint(1)));
        QCOMPARE(QGuiApplication::palette().color(QPalette::Window), QColor("#202124"));
        platform.setColor(QPalette::Window, QColor("#e0e1e2"));
        controller.updatePortal(QVariant::fromValue(uint(2)));
        QCOMPARE(QGuiApplication::palette().color(QPalette::Window), QColor("#e0e1e2"));
    }

    void restoresPlatformPaletteMask()
    {
        QPalette platform;
        platform.setResolveMask(0);
        QGuiApplication::setPalette(platform);
        QVERIFY(!QCoreApplication::testAttribute(Qt::AA_SetPalette));
        if (QGuiApplication::palette().color(QPalette::Window).lightness() < 128)
            QSKIP("Platform baseline is not light");
        PhonePalette controller;
        controller.apply(Qt::ColorScheme::Dark);
        QVERIFY(QCoreApplication::testAttribute(Qt::AA_SetPalette));
        controller.apply(Qt::ColorScheme::Light);
        QVERIFY(!QCoreApplication::testAttribute(Qt::AA_SetPalette));
    }
};

QTEST_MAIN(PhonePaletteTest)
#include "PhonePaletteTest.moc"
