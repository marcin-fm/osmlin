#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "backup/CloudBackup.h"
#include "mapview/TestSupport.h"
#include "mapview/backup/CloudServer.h"
#include "mapview/backup/CloudTouch.h"

#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;
using CloudBackupTestSupport::CloudServer;
using CloudBackupTestSupport::TapInputMode;

namespace {
struct CloudPreferenceControls
{
    QQuickWindow *window;
    QPointingDevice *touch;

    QQuickItem *item(const char *name) const
    {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    }

    bool tap(const char *name) const
    {
        auto *control = item(name);
        if (!control || !control->isVisible() || !control->isEnabled())
            return false;
        revealControl(control);
        return CloudBackupTestSupport::deliverTap(window, touch, sceneCenter(control),
                                                  TapInputMode::CompositorWhenConfigured);
    }
};
}

static void openSignedInCloudPreferences(CloudBackup &backup, QSettings &settings,
                                         QQmlApplicationEngine &engine, QQuickWindow *&window)
{
    backup.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(backup.state() == CloudBackup::SignedIn && !backup.busy());
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);

    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
}

static void obstructCloudPreferences(const QString &path, const QString &originalPath)
{
    QVERIFY(QFile::rename(path, originalPath));
    QVERIFY(QDir().mkdir(path));
}

void MapViewTest::reportsCloudPreferenceWriteFailuresWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("settings.ini"));
    QSettings settings(path, QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup backup(settings, server.endpoint());
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openSignedInCloudPreferences(backup, settings, engine, window);
    if (QTest::currentTestFailed())
        return;
    CloudPreferenceControls controls{window, QTest::createTouchDevice()};
    const auto originalPath = path + QStringLiteral(".saved");
    obstructCloudPreferences(path, originalPath);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(controls.tap("cloudAutoSync"));
    QTRY_VERIFY(backup.preferenceError().contains(QStringLiteral("automatic cloud backup")));
    QVERIFY(!backup.autoSync());
    QTRY_VERIFY(!controls.item("cloudAutoSync")->property("checked").toBool());
    QTRY_VERIFY(controls.item("cloudPreferenceError")->isVisible());
    QVERIFY(controls.tap("cloudCategoryNAVIGATION_HISTORY"));
    QTRY_VERIFY(backup.preferenceError().contains(QStringLiteral("category")));
    QVERIFY(!backup.syncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY")));
    QTRY_VERIFY(!controls.item("cloudCategoryNAVIGATION_HISTORY")->property("checked").toBool());
    QTest::qWait(250); // Allow the inline message to finish opening.
    saveScreenshot(window, QStringLiteral("phone-cloud-preference-write-error.png"));

    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(originalPath, path));
    QVERIFY(controls.tap("cloudCategoryNAVIGATION_HISTORY"));
    QTRY_VERIFY(backup.syncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY")));
    QTRY_VERIFY(backup.preferenceError().isEmpty());
    QVERIFY(controls.tap("cloudAutoSync"));
    QTRY_VERIFY(backup.autoSync());

    obstructCloudPreferences(path, originalPath);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(controls.tap("cloudAutoSync"));
    QTRY_VERIFY(!backup.autoSync());
    QTRY_VERIFY(!controls.item("cloudAutoSync")->property("checked").toBool());
    QVERIFY(!backup.preferenceError().isEmpty());
    QVERIFY(controls.tap("cloudCategoryNAVIGATION_HISTORY"));
    QTRY_VERIFY(!backup.syncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY")));
    QTRY_VERIFY(!controls.item("cloudCategoryNAVIGATION_HISTORY")->property("checked").toBool());
    QTRY_COMPARE(backup.pendingOptOuts().size(), 2);
    QVERIFY(!controls.item("cloudAutoSync")->isEnabled());
    QVERIFY(!controls.item("cloudCategoryNAVIGATION_HISTORY")->isEnabled());
    QVERIFY(controls.tap("cloudRetrySetting"));
    QCOMPARE(backup.pendingOptOuts().size(), 2);
    QVERIFY(!backup.autoSync());
    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(originalPath, path));
    QVERIFY(controls.tap("cloudRetrySettingNAVIGATION_HISTORY"));
    QTRY_COMPARE(backup.pendingOptOuts().size(), 1);
    QVERIFY(!backup.syncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY")));
    QVERIFY(!controls.item("cloudAutoSync")->isEnabled());
    QVERIFY(controls.tap("cloudRetrySetting"));
    QTRY_VERIFY(backup.pendingOptOuts().isEmpty());
    QVERIFY(!backup.autoSync());
    QVERIFY(controls.tap("cloudAutoSync"));
    QTRY_VERIFY(backup.autoSync());
    QVERIFY(controls.tap("cloudAutoSync"));
    QTRY_VERIFY(!backup.autoSync());
    QCOMPARE(server.requests.size(), 2);
}
