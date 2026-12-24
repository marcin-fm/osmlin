#include <OsmAndCore/QtExtensions.h>

#include "TrackVisibilityReentryTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "fixtures/WaypointGroup.h"
#include "tracks/Tracks.h"

#include <QDir>
#include <QFile>
#include <QPointer>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {
struct Fixture {
    QTemporaryDir directory;
    QString root = directory.filePath("tracks");
    QString source = directory.filePath("River.gpx");
    Tracks tracks{root};

    bool prepare()
    {
        if (!directory.isValid()
            || !MapDownloadFixtures::writeFile(source, MapViewTestSupport::waypointGroupGpx)
            || !tracks.importGpx(QUrl::fromLocalFile(source))
            || tracks.shownFiles() != QStringList{"River.gpx"}
            || !tracks.toggleAllShown()
            || !tracks.shownFiles().isEmpty())
            return false;
        QSettings selection(selectionPath(), QSettings::IniFormat);
        return selection.value("quickActionBackup").toStringList() == QStringList{"River.gpx"};
    }

    QString selectionPath() const { return QDir(root).filePath("selection.ini"); }
};

void signalRows()
{
    QTest::addColumn<bool>("visibilitySignal");
    QTest::newRow("dataChanged") << false;
    QTest::newRow("visibilityChanged") << true;
}

void observe(Tracks &tracks, QObject &observer, bool visibilitySignal, const std::function<void()> &callback)
{
    if (visibilitySignal)
        QObject::connect(&tracks, &Tracks::visibilityChanged, &observer, callback);
    else
        QObject::connect(&tracks, &Tracks::dataChanged, &observer, callback);
}

void verifyNewBackup(Fixture &fixture, const QStringList &expected)
{
    QSettings selection(fixture.selectionPath(), QSettings::IniFormat);
    QVERIFY(selection.contains("quickActionBackup"));
    QCOMPARE(selection.value("quickActionBackup").toStringList(), expected);
    QFile disk(fixture.selectionPath());
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QVERIFY(disk.readAll().contains("quickActionBackup"));
    Tracks reopened(fixture.root);
    QVERIFY(reopened.shownFiles().isEmpty());
    QVERIFY(reopened.toggleAllShown());
    QCOMPARE(reopened.shownFiles(), expected);
}
}

void TrackVisibilityReentryTest::nestedHide_data() { signalRows(); }

void TrackVisibilityReentryTest::nestedHide()
{
    QFETCH(bool, visibilitySignal);
    Fixture fixture;
    QVERIFY(fixture.prepare());
    QObject observer;
    bool called = false;
    bool succeeded = false;
    QStringList visibleAtCallback;
    observe(fixture.tracks, observer, visibilitySignal, [&] {
        if (called)
            return;
        called = true;
        visibleAtCallback = fixture.tracks.shownFiles();
        succeeded = fixture.tracks.toggleAllShown();
    });
    QVERIFY(fixture.tracks.toggleAllShown());
    QVERIFY(called);
    QCOMPARE(visibleAtCallback, QStringList{"River.gpx"});
    QVERIFY(succeeded);
    QVERIFY(fixture.tracks.shownFiles().isEmpty());
    verifyNewBackup(fixture, {"River.gpx"});
}

void TrackVisibilityReentryTest::nestedHideRestoreHide_data() { signalRows(); }

void TrackVisibilityReentryTest::nestedHideRestoreHide()
{
    QFETCH(bool, visibilitySignal);
    Fixture fixture;
    QVERIFY(fixture.prepare());
    QObject observer;
    bool called = false;
    QList<bool> results;
    observe(fixture.tracks, observer, visibilitySignal, [&] {
        if (called)
            return;
        called = true;
        results << fixture.tracks.toggleAllShown();
        results << fixture.tracks.toggleAllShown();
        results << fixture.tracks.toggleAllShown();
    });
    QVERIFY(fixture.tracks.toggleAllShown());
    QVERIFY(called);
    QCOMPARE(results, (QList<bool>{true, true, true}));
    QVERIFY(fixture.tracks.shownFiles().isEmpty());
    verifyNewBackup(fixture, {"River.gpx"});
}

void TrackVisibilityReentryTest::relocationDuringRestore_data()
{
    QTest::addColumn<bool>("newBackup");
    QTest::newRow("existing-backup") << false;
    QTest::newRow("new-backup") << true;
}

void TrackVisibilityReentryTest::relocationDuringRestore()
{
    QFETCH(bool, newBackup);
    Fixture fixture;
    QVERIFY(fixture.prepare());
    QObject observer;
    bool called = false;
    bool hideSucceeded = !newBackup;
    QString renamed;
    observe(fixture.tracks, observer, false, [&] {
        if (called)
            return;
        called = true;
        if (newBackup)
            hideSucceeded = fixture.tracks.toggleAllShown();
        renamed = fixture.tracks.renameTrack(fixture.tracks.rowForFile("River.gpx"), "Creek");
    });
    QVERIFY(fixture.tracks.toggleAllShown());
    QVERIFY(called);
    QVERIFY(hideSucceeded);
    QCOMPARE(renamed, QStringLiteral("Creek"));
    if (newBackup)
        verifyNewBackup(fixture, {"Creek.gpx"});
    else {
        QSettings selection(fixture.selectionPath(), QSettings::IniFormat);
        QVERIFY(!selection.contains("quickActionBackup"));
        QCOMPARE(fixture.tracks.shownFiles(), QStringList{"Creek.gpx"});
    }
}

void TrackVisibilityReentryTest::removalDuringRestore_data()
{
    QTest::addColumn<bool>("newBackup");
    QTest::newRow("existing-backup") << false;
    QTest::newRow("new-backup") << true;
}

void TrackVisibilityReentryTest::removalDuringRestore()
{
    QFETCH(bool, newBackup);
    Fixture fixture;
    QVERIFY(fixture.prepare());
    QObject observer;
    bool called = false;
    bool hideSucceeded = !newBackup;
    bool removed = false;
    observe(fixture.tracks, observer, true, [&] {
        if (called)
            return;
        called = true;
        if (newBackup)
            hideSucceeded = fixture.tracks.toggleAllShown();
        removed = fixture.tracks.removeTrackFile("River.gpx");
    });
    QVERIFY(fixture.tracks.toggleAllShown());
    QVERIFY(called);
    QVERIFY(hideSucceeded);
    QVERIFY(removed);
    if (newBackup)
        verifyNewBackup(fixture, {});
    else {
        QSettings selection(fixture.selectionPath(), QSettings::IniFormat);
        QVERIFY(!selection.contains("quickActionBackup"));
        QVERIFY(fixture.tracks.shownFiles().isEmpty());
    }
}

void TrackVisibilityReentryTest::senderDestroyedDuringRestore_data() { signalRows(); }

void TrackVisibilityReentryTest::senderDestroyedDuringRestore()
{
    QFETCH(bool, visibilitySignal);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath("tracks");
    const auto source = directory.filePath("River.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, MapViewTestSupport::waypointGroupGpx));
    QPointer<Tracks> tracks = new Tracks(root);
    QVERIFY(tracks->importGpx(QUrl::fromLocalFile(source)));
    QCOMPARE(tracks->shownFiles(), QStringList{"River.gpx"});
    QVERIFY(tracks->toggleAllShown());
    QVERIFY(tracks->shownFiles().isEmpty());
    QObject observer;
    observe(*tracks, observer, visibilitySignal, [&] { delete tracks.data(); });
    Tracks *target = tracks.data();
    QVERIFY(target->toggleAllShown());
    QVERIFY(tracks.isNull());
    Tracks reopened(root);
    QCOMPARE(reopened.shownFiles(), QStringList{"River.gpx"});
}

void TrackVisibilityReentryTest::emptyRestoreClearsErrorWithoutVisibilitySignals()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(!tracks.showFiles({"missing.gpx"}));
    QVERIFY(!tracks.error().isEmpty());
    QSignalSpy changes(&tracks, &Tracks::dataChanged);
    QSignalSpy visibility(&tracks, &Tracks::visibilityChanged);
    QSignalSpy errors(&tracks, &Tracks::errorChanged);
    QVERIFY(tracks.toggleAllShown());
    QVERIFY(tracks.error().isEmpty());
    QCOMPARE(errors.size(), 1);
    QCOMPARE(changes.size(), 0);
    QCOMPARE(visibility.size(), 0);
}
