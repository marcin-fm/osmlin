#include "MapViewTest.h"
#include "settings/ApplicationProfiles.h"
#include "desktop/ScreenWake.h"
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

namespace {
class FakeWake final : public ScreenWakeBackend
{
public:
    bool acquire() override { ++attempts; return available; }
    void release() override { ++releases; }
    bool available = true;
    int attempts = 0;
    int releases = 0;
};
}

void StartupSearchScenariosTest::screenWakeProfilesAndRelease()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("wake.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    FakeWake backend;
    {
        ScreenWake wake(profiles, backend);
        wake.setVisible(true);
        QCOMPARE(backend.attempts, 1);
        profiles.setSystemScreenTimeout(true);
        QCOMPARE(backend.releases, 1);
        wake.instruction();
        QCOMPARE(backend.attempts, 1);
        profiles.setScreenWakeInstructions(true);
        wake.instruction();
        QCOMPARE(backend.attempts, 2);
        wake.setVisible(false);
        QCOMPARE(backend.releases, 2);
        profiles.setActive(QStringLiteral("bicycle"));
        QVERIFY(!profiles.systemScreenTimeout());
        profiles.setScreenWakeSeconds(5);
        wake.setVisible(true);
        QCOMPARE(backend.attempts, 3);
        QTRY_COMPARE_WITH_TIMEOUT(backend.releases, 3, 7000);
        wake.interaction();
        QCOMPARE(backend.attempts, 4);
        profiles.setActive(QStringLiteral("default"));
        QVERIFY(profiles.systemScreenTimeout());
        QVERIFY(profiles.screenWakeInstructions());
        QCOMPARE(backend.releases, 4);
        backend.available = false;
        profiles.setSystemScreenTimeout(false);
        QCOMPARE(backend.attempts, 5);
        wake.setVisible(false);
        QCOMPARE(backend.releases, 4);
    }
    backend.available = true;
    profiles.setSystemScreenTimeout(true);
    {
        ScreenWake wake(profiles, backend);
        wake.setVisible(true);
        wake.instruction();
        QCOMPARE(backend.attempts, 6);
        wake.clearInstruction();
        QCOMPARE(backend.releases, 5);
        wake.instruction();
        QCOMPARE(backend.attempts, 7);
    }
    QCOMPARE(backend.releases, 6);
    ApplicationProfiles reloaded(settings);
    QCOMPARE(reloaded.active(), QStringLiteral("default"));
    QVERIFY(reloaded.systemScreenTimeout());
    QCOMPARE(reloaded.screenWakeSeconds(), 0);
    QVERIFY(reloaded.screenWakeInstructions());
    reloaded.setActive(QStringLiteral("bicycle"));
    QVERIFY(!reloaded.systemScreenTimeout());
    QCOMPARE(reloaded.screenWakeSeconds(), 5);
}
