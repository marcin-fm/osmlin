#include <OsmAndCore/QtExtensions.h>
#include "TrackVisibilityFailureTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "fixtures/WaypointGroup.h"
#include "places/MapMarkers.h"
#include "tracks/Tracks.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

void TrackVisibilityFailureTest::waypointCommitReentry_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *action : {"clear", "replace", "same", "invalid", "unrelated"})
        QTest::newRow(action) << QString::fromLatin1(action);
}

void TrackVisibilityFailureTest::waypointCommitReentry()
{
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath("tracks");
    for (const auto *name : {"Keep.gpx", "Other.gpx"}) {
        const auto source = directory.filePath(name);
        QVERIFY(MapDownloadFixtures::writeFile(source, MapViewTestSupport::waypointGroupGpx));
    }
    Tracks tracks(root);
    for (const auto *name : {"Keep.gpx", "Other.gpx"})
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(directory.filePath(name))));
    const auto row = tracks.rowForFile("Keep.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, false));
    const auto path = directory.filePath("markers.json");
    MapMarkers markers(path, nullptr, &tracks);
    QVERIFY(!markers.setWaypointCategories("Keep.gpx", {"Absent"}));
    bool called = false;
    bool nested = false;
    QObject context;
    connect(&markers, &MapMarkers::errorChanged, &context, [&] {
        if (called || !markers.error().isEmpty())
            return;
        called = true;
        QVERIFY(!tracks.isShown(row));
        MapMarkers committed(path, nullptr, &tracks);
        QCOMPARE(committed.selectedWaypointCategories("Keep.gpx"), QStringList{"Walks"});
        const auto name = action == "unrelated" ? "Other.gpx" : "Keep.gpx";
        const QStringList selection = action == "clear" ? QStringList{}
            : action == "replace" || action == "unrelated" ? QStringList{QString()}
            : action == "invalid" ? QStringList{"Absent"} : QStringList{"Walks"};
        nested = markers.setWaypointCategories(name, selection);
    });
    QVERIFY(markers.setWaypointCategories("Keep.gpx", {"Walks"}));
    QVERIFY(called);
    QCOMPARE(nested, action != "invalid");
    const QStringList expected = action == "clear" ? QStringList{}
        : action == "replace" ? QStringList{QString()} : QStringList{"Walks"};
    QCOMPARE(markers.selectedWaypointCategories("Keep.gpx"), expected);
    QCOMPARE(tracks.isShown(row), action != "clear");
    QCOMPARE(markers.error().isEmpty(), action != "invalid");
    Tracks reopened(root);
    QCOMPARE(reopened.isShown(reopened.rowForFile("Keep.gpx")), action != "clear");
    MapMarkers restored(path, nullptr, &reopened);
    QCOMPARE(restored.selectedWaypointCategories("Keep.gpx"), expected);
    QCOMPARE(restored.selectedWaypointCategories("Other.gpx"),
             action == "unrelated" ? QStringList{QString()} : QStringList{});
}

void TrackVisibilityFailureTest::waypointCommitOwnerLoss_data()
{
    QTest::addColumn<QString>("owner");
    QTest::newRow("tracks") << QStringLiteral("tracks");
    QTest::newRow("markers") << QStringLiteral("markers");
}

void TrackVisibilityFailureTest::waypointCommitOwnerLoss()
{
    QFETCH(QString, owner);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath("tracks");
    const auto source = directory.filePath("Keep.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, MapViewTestSupport::waypointGroupGpx));
    auto tracks = std::make_unique<Tracks>(root);
    QVERIFY(tracks->importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks->setShown(0, false));
    const auto path = directory.filePath("markers.json");
    auto markers = std::make_unique<MapMarkers>(path, nullptr, tracks.get());
    QVERIFY(!markers->setWaypointCategories("Keep.gpx", {"Absent"}));
    QObject context;
    bool called = false;
    connect(markers.get(), &MapMarkers::errorChanged, &context, [&] {
        called = true;
        QVERIFY(QFile::exists(path));
        QVERIFY(!tracks->isShown(0));
        if (owner == "tracks")
            tracks.reset();
        else
            markers.reset();
    });
    QVERIFY(markers->setWaypointCategories("Keep.gpx", {"Walks"}));
    QVERIFY(called);
    Tracks reopened(root);
    QVERIFY(!reopened.isShown(0));
    MapMarkers restored(path, nullptr, &reopened);
    QCOMPARE(restored.selectedWaypointCategories("Keep.gpx"), QStringList{"Walks"});
}

void TrackVisibilityFailureTest::waypointRevealFailureKeepsCommit()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath("tracks");
    const auto source = directory.filePath("Keep.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, MapViewTestSupport::waypointGroupGpx));
    Tracks tracks(root);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.setShown(0, false));
    const auto selection = QDir(root).filePath("selection.ini");
    QVERIFY(QFile::rename(selection, selection + ".saved"));
    QVERIFY(QDir().mkdir(selection));
    const auto path = directory.filePath("markers.json");
    MapMarkers markers(path, nullptr, &tracks);
    QVERIFY(markers.setWaypointCategories("Keep.gpx", {"Walks"}));
    QCOMPARE(tracks.error(), Tracks::tr("Could not save track settings."));
    QVERIFY(!tracks.isShown(0));
    QVERIFY(markers.error().isEmpty());
    MapMarkers restored(path, nullptr, &tracks);
    QCOMPARE(restored.selectedWaypointCategories("Keep.gpx"), QStringList{"Walks"});
}

void TrackVisibilityFailureTest::markerNotificationsSurviveReentry_data()
{
    QTest::addColumn<bool>("replace");
    QTest::newRow("unrelated-save") << false;
    QTest::newRow("nested-replacement") << true;
}

void TrackVisibilityFailureTest::markerNotificationsSurviveReentry()
{
    QFETCH(bool, replace);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("Other.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, MapViewTestSupport::waypointGroupGpx));
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    const auto path = directory.filePath("markers.json");
    MapMarkers markers(path, nullptr, &tracks);
    QStringList notifications;
    bool called = false;
    bool nested = false;
    connect(&markers, &MapMarkers::sideMarkersChanged, &markers, [&] {
        notifications.append("side");
        if (called)
            return;
        called = true;
        nested = replace ? markers.add("Second", QPointF(3, 4))
                         : markers.setWaypointCategories("Other.gpx", {});
    });
    connect(&markers, &MapMarkers::hasActiveChanged, &markers, [&] { notifications.append("active"); });
    connect(&markers, &MapMarkers::firstActiveLocationChanged, &markers, [&] { notifications.append("location"); });

    QVERIFY(markers.add("First", QPointF(1, 2)));
    QVERIFY(called);
    QVERIFY(nested);
    QCOMPARE(notifications, replace ? (QStringList{"side", "side", "location", "active", "location"})
                                    : (QStringList{"side", "active", "location"}));
    QVERIFY(markers.hasActive());
    QCOMPARE(markers.firstActiveLocation(), replace ? QGeoCoordinate(4, 3) : QGeoCoordinate(2, 1));
    MapMarkers restored(path, nullptr, &tracks);
    QCOMPARE(restored.rowCount(), replace ? 2 : 1);
    QCOMPARE(restored.firstActiveLocation(), replace ? QGeoCoordinate(4, 3) : QGeoCoordinate(2, 1));
}

void TrackVisibilityFailureTest::failedNestedSelectionKeepsError()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("Keep.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, MapViewTestSupport::waypointGroupGpx));
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    const auto path = directory.filePath("markers.json");
    MapMarkers markers(path, nullptr, &tracks);
    bool called = false;
    bool nested = true;
    connect(&markers, &MapMarkers::sideMarkersChanged, &markers, [&] {
        if (called)
            return;
        called = true;
        nested = markers.setWaypointCategories("Keep.gpx", {"Absent"});
    });

    QVERIFY(markers.add("Outer", QPointF(1, 2)));
    QVERIFY(called);
    QVERIFY(!nested);
    QCOMPARE(markers.error(), QStringLiteral("The waypoint categories have changed."));
    QCOMPARE(markers.rowCount(), 1);
    MapMarkers restored(path, nullptr, &tracks);
    QCOMPARE(restored.rowCount(), 1);
}

void TrackVisibilityFailureTest::persistentLimitExperiment_data()
{
    QTest::addColumn<QByteArray>("action");
    QTest::newRow("relocate") << QByteArray("relocate");
    QTest::newRow("remove") << QByteArray("remove");
    QTest::newRow("repeat") << QByteArray("repeat");
    QTest::newRow("delete") << QByteArray("delete");
}

void TrackVisibilityFailureTest::persistentLimitExperiment()
{
    QFETCH(QByteArray, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath("tracks");
    const auto river = QString(100, QLatin1Char('r')) + ".gpx";
    const auto source = directory.filePath(river);
    QVERIFY(MapDownloadFixtures::writeFile(source, MapViewTestSupport::waypointGroupGpx));
    {
        Tracks tracks(root);
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    }
    const auto path = QDir(root).filePath("selection.ini");
    const QStringList previous{QString(200, QLatin1Char('x')) + ".gpx"};
    {
        QSettings settings(path, QSettings::IniFormat);
        settings.clear();
        settings.setValue("quickActionBackup", previous);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    const auto priorSize = QFileInfo(path).size();
    const auto measurement = directory.filePath("measurement.ini");
    qint64 backupSize;
    qint64 combinedSize;
    {
        QSettings settings(measurement, QSettings::IniFormat);
        settings.setValue("quickActionBackup", QStringList{river});
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
        backupSize = QFileInfo(measurement).size();
        settings.setValue("hidden", QStringList{river});
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
        combinedSize = QFileInfo(measurement).size();
    }
    QVERIFY(priorSize > backupSize);
    QVERIFY(combinedSize > backupSize);
    QVERIFY(backupSize > 120);
    QProcess worker;
    worker.start(QCoreApplication::applicationFilePath(),
                 {"--track-persistent-worker", root, QString::number(backupSize), QString::fromLatin1(action)});
    QVERIFY(worker.waitForFinished(10000));
    QCOMPARE(worker.exitStatus(), QProcess::NormalExit);
    QCOMPARE(worker.exitCode(), 0);
    const auto output = worker.readAllStandardOutput();
    qInfo().noquote() << "sizes" << priorSize << backupSize << combinedSize << action << output;
    const auto previousBytes = previous.join(",").toUtf8();
    QVERIFY2(output.contains(QByteArray("OBSERVER error=Could not save track settings. cachedBackup=") + previousBytes), output.constData());
    const auto immediate = QByteArray("disk=REOPEN shown=") + river.toUtf8() + " backup=" + river.toUtf8() + " present=1";
    QVERIFY2(output.contains(immediate), output.constData());
    QVERIFY2(output.contains("DONE ok=0 errors=1"), output.constData());
    if (action == "relocate") {
        QVERIFY2(output.contains("ACTION renamed=Creek toggled=1"), output.constData());
        QVERIFY2(output.contains("RECOVERY REOPEN shown= backup=Creek.gpx present=1"), output.constData());
    } else if (action == "remove") {
        QVERIFY2(output.contains("ACTION removed=1"), output.constData());
        QVERIFY2(output.contains(QByteArray("RECOVERY REOPEN shown= backup=") + previousBytes + " present=1"), output.constData());
    } else if (action == "repeat") {
        QVERIFY2(output.contains("REPEAT ok=0 error=Could not save track settings."), output.constData());
    } else {
        QVERIFY2(output.contains("alive=0"), output.constData());
        QVERIFY2(output.contains("DELETE sync=0"), output.constData());
    }
    QProcess inspect;
    inspect.start(QCoreApplication::applicationFilePath(), {"--inspect-track-visibility", root});
    QVERIFY(inspect.waitForFinished(10000));
    QCOMPARE(inspect.exitCode(), 0);
    const auto after = inspect.readAllStandardOutput();
    qInfo().noquote() << "AFTER" << action << after;
    QByteArray expectedAfter;
    if (action == "relocate")
        expectedAfter = "REOPEN shown= backup=Creek.gpx present=1";
    else if (action == "remove")
        expectedAfter = QByteArray("REOPEN shown= backup=") + previousBytes + " present=1";
    else if (action == "repeat")
        expectedAfter = QByteArray("REOPEN shown=") + river.toUtf8() + " backup=" + river.toUtf8() + " present=1";
    else
        expectedAfter = QByteArray("REOPEN shown=") + river.toUtf8() + " backup=" + previousBytes + " present=1";
    QCOMPARE(after.trimmed(), expectedAfter);
}

void TrackVisibilityFailureTest::limitExperiment_data()
{
    QTest::addColumn<bool>("previousPresent");
    QTest::newRow("absent") << false;
    QTest::newRow("same-value") << true;
}

static void runLimitedVisibilityWorker(const QString &root, qint64 limit, QByteArray &result)
{
    QProcess worker;
    worker.start(QCoreApplication::applicationFilePath(), {"--track-limit-worker", root, QString::number(limit)});
    QVERIFY(worker.waitForFinished(10000));
    QCOMPARE(worker.exitStatus(), QProcess::NormalExit);
    QCOMPARE(worker.exitCode(), 0);
    result = worker.readAllStandardOutput();
}

void TrackVisibilityFailureTest::limitExperiment()
{
    QFETCH(bool, previousPresent);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath("tracks");
    const auto river = QString(100, QLatin1Char('r')) + ".gpx";
    const auto source = directory.filePath(river);
    QVERIFY(MapDownloadFixtures::writeFile(source, MapViewTestSupport::waypointGroupGpx));
    {
        Tracks tracks(root);
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    }
    const auto path = QDir(root).filePath("selection.ini");
    {
        QSettings settings(path, QSettings::IniFormat);
        settings.clear();
        if (previousPresent)
            settings.setValue("quickActionBackup", QStringList{river});
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    const auto initialSize = QFileInfo(path).size();
    {
        QSettings settings(path, QSettings::IniFormat);
        settings.setValue("quickActionBackup", QStringList{river});
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    const auto backupSize = QFileInfo(path).size();
    {
        QSettings settings(path, QSettings::IniFormat);
        settings.setValue("hidden", QStringList{river});
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
        settings.remove("hidden");
        if (!previousPresent)
            settings.remove("quickActionBackup");
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    const auto combinedPath = directory.filePath("combined.ini");
    {
        QSettings combined(combinedPath, QSettings::IniFormat);
        combined.setValue("quickActionBackup", QStringList{river});
        combined.setValue("hidden", QStringList{river});
        combined.sync();
        QCOMPARE(combined.status(), QSettings::NoError);
    }
    const auto combinedSize = QFileInfo(combinedPath).size();
    const auto limit = qMax(initialSize, backupSize);
    QVERIFY(limit > 120);
    QVERIFY2(combinedSize > limit, qPrintable(QString("initial=%1 backup=%2 combined=%3").arg(initialSize).arg(backupSize).arg(combinedSize)));
    QByteArray result;
    runLimitedVisibilityWorker(root, limit, result);
    if (QTest::currentTestFailed())
        return;
    qInfo().noquote() << "sizes" << initialSize << backupSize << combinedSize << "worker" << result;
    QVERIFY2(result.contains(QByteArray("WORKER ok=0 visibility=0 errors=1 error=Could not save track settings. shown=") + river.toUtf8()), result.constData());
    QProcess inspect;
    inspect.start(QCoreApplication::applicationFilePath(), {"--inspect-track-visibility", root});
    QVERIFY(inspect.waitForFinished(10000));
    QCOMPARE(inspect.exitCode(), 0);
    const auto output = inspect.readAllStandardOutput();
    qInfo().noquote() << output;
    const auto expected = QByteArray("REOPEN shown=") + river.toUtf8() + " backup="
        + (previousPresent ? river.toUtf8() : QByteArray()) + " present=" + (previousPresent ? "1" : "0");
    QVERIFY2(result.contains(QByteArray("before=") + expected + " after=" + expected), result.constData());
    QVERIFY2(output.contains(expected), output.constData());
}
