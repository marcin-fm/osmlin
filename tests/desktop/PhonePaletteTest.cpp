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
        QVERIFY(PhonePalette::shouldManage("GNOME", {}, {}, {}, {}, false, {}, true));
        QVERIFY(PhonePalette::shouldManage("", {}, {}, {}, {}, false, {}, true));
        QVERIFY(!PhonePalette::shouldManage("KDE", {}, {}, {}, {}, false, {}, true));
        QVERIFY(!PhonePalette::shouldManage("KDE:GNOME", {}, {}, {}, {}, false, {}, true));
        QVERIFY(!PhonePalette::shouldManage("GNOME", "Fusion", {}, {}, {}, false, {}, true));
        QVERIFY(!PhonePalette::shouldManage("GNOME", {}, "gtk3", {}, {}, false, {}, true));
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

    void breezeSchemesFollowPortal()
    {
        const auto light = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                  QStringLiteral("color-schemes/BreezeLight.colors"));
        const auto dark = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                 QStringLiteral("color-schemes/BreezeDark.colors"));
        QVERIFY(!light.isEmpty());
        QVERIFY(!dark.isEmpty());
        PhonePalette controller(nullptr, {}, true);
        controller.updatePortal(QVariant::fromValue(uint(1)));
        QCOMPARE(qApp->property("KDE_COLOR_SCHEME_PATH").toString(), dark);
        QCOMPARE(QGuiApplication::palette(), KColorScheme::createApplicationPalette(KSharedConfig::openConfig(dark)));
        controller.updatePortal(QVariant::fromValue(uint(2)));
        QCOMPARE(qApp->property("KDE_COLOR_SCHEME_PATH").toString(), light);
        QCOMPARE(QGuiApplication::palette(), KColorScheme::createApplicationPalette(KSharedConfig::openConfig(light)));
        qApp->setProperty("KDE_COLOR_SCHEME_PATH", QVariant());
    }

    void unmanagedPalettePreservesIconTheme()
    {
        const QString originalTheme = QIcon::themeName();
        const QPalette originalPalette = QGuiApplication::palette();
        QPalette palette = originalPalette;
        palette.setColor(QPalette::Window, QColor("#f0f0f0"));
        QGuiApplication::setPalette(palette);
        QIcon::setThemeName(QStringLiteral("custom-theme"));
        PhonePalette controller(nullptr, {}, false, false);
        QCOMPARE(QIcon::themeName(), QStringLiteral("custom-theme"));
        palette.setColor(QPalette::Window, QColor("#202020"));
        QGuiApplication::setPalette(palette);
        QCOMPARE(QIcon::themeName(), QStringLiteral("custom-theme"));
        controller.apply(Qt::ColorScheme::Unknown);
        QCOMPARE(QIcon::themeName(), QStringLiteral("custom-theme"));
        palette.setColor(QPalette::Window, QColor("#f0f0f0"));
        QGuiApplication::setPalette(palette);
        QCOMPARE(QIcon::themeName(), QStringLiteral("custom-theme"));
        QGuiApplication::setPalette(originalPalette);
        QIcon::setThemeName(originalTheme);
    }

    void managedIconThemesFollowPortal()
    {
        const QString originalTheme = QIcon::themeName();
        const QPalette originalPalette = QGuiApplication::palette();
        PhonePalette controller(nullptr, {}, true);
        controller.updatePortal(QVariant::fromValue(uint(1)));
        QCOMPARE(QIcon::themeName(), QStringLiteral("breeze-dark"));
        controller.updatePortal(QVariant::fromValue(uint(2)));
        QCOMPARE(QIcon::themeName(), QStringLiteral("breeze"));
        controller.updatePortal(QVariant::fromValue(uint(99)));
        QCOMPARE(QIcon::themeName(), QStringLiteral("breeze"));
        controller.apply(Qt::ColorScheme::Unknown);
        QCOMPARE(QIcon::themeName(),
                 QGuiApplication::palette().color(QPalette::Window).lightness() < 128
                     ? QStringLiteral("breeze-dark") : QStringLiteral("breeze"));
        QGuiApplication::setPalette(originalPalette);
        QIcon::setThemeName(originalTheme);
    }

    void managedIconsFollowDelayedPlatformReset()
    {
        const QString originalTheme = QIcon::themeName();
        const QPalette originalPalette = QGuiApplication::palette();
        QPalette light = originalPalette;
        light.setColor(QPalette::Window, QColor("#f0f0f0"));
        QGuiApplication::setPalette(light);
        PhonePalette controller(nullptr, [] {});
        controller.updatePortal(QVariant::fromValue(uint(1)));
        QCOMPARE(QIcon::themeName(), QStringLiteral("breeze-dark"));
        controller.updatePortal(QVariant::fromValue(uint(0)));
        QCOMPARE(QIcon::themeName(), QStringLiteral("breeze-dark"));
        QGuiApplication::setPalette(light);
        QCOMPARE(QIcon::themeName(), QStringLiteral("breeze"));
        QGuiApplication::setPalette(originalPalette);
        QIcon::setThemeName(originalTheme);
    }
};

QTEST_MAIN(PhonePaletteTest)
#include "PhonePaletteTest.moc"
