#include <OsmAndCore/QtExtensions.h>
#include "TrackVisibilityFailureTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "fixtures/WaypointGroup.h"
#include "tracks/Tracks.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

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
    QProcess worker;
    worker.start(QCoreApplication::applicationFilePath(), {"--track-limit-worker", root, QString::number(limit)});
    QVERIFY(worker.waitForFinished(10000));
    QCOMPARE(worker.exitStatus(), QProcess::NormalExit);
    QCOMPARE(worker.exitCode(), 0);
    const auto result = worker.readAllStandardOutput();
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
