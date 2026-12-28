#include <OsmAndCore/QtExtensions.h>
#include "mapview/tracks/TrackRecoveryTest.h"

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "settings/ApplicationProfiles.h"
#include "location/MapLocation.h"
#include "tracks/Tracks.h"
#include "tracks/recording/TrackRecorder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QXmlStreamReader>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

#include <algorithm>

using namespace MapViewTestSupport;

void TrackRecoveryTest::exportsRecoveredWaypointsByTimestamp()
{
    MapLocation location(new TestPositionSource);
    const QPointF coordinate(24.159547, 56.92607);
    // Recording recovery retains creation order for UI, while export follows
    // Android's timestamp order, including equal and epoch-zero timestamps.
    const QTemporaryDir orderedDirectory;
    QVERIFY(orderedDirectory.isValid());
    Tracks orderedTracks(orderedDirectory.filePath(QStringLiteral("tracks")));
    const auto orderedDatabase = orderedDirectory.filePath(QStringLiteral("draft.sqlite"));
    const auto localZone = QTimeZone::systemTimeZone();
    const QDateTime firstTime(QDate(2025, 6, 10), QTime(12, 0), localZone);
    {
        TrackRecorder draft(orderedTracks, location, orderedDatabase);
        draft.start();
        for (const auto &name : {QStringLiteral("later"), QStringLiteral("first-tie"),
                                 QStringLiteral("second-tie"), QStringLiteral("zero")})
            QVERIFY(draft.addWaypoint(coordinate, name, {}, {}));
    }
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("waypoint-order"));
        db.setDatabaseName(orderedDatabase);
        QVERIFY(db.open());
        QSqlQuery query(db);
        const qint64 base = firstTime.toMSecsSinceEpoch();
        query.prepare(QStringLiteral("UPDATE waypoints SET time = CASE name "
                                     "WHEN 'later' THEN ? WHEN 'first-tie' THEN ? "
                                     "WHEN 'second-tie' THEN ? ELSE 0 END"));
        query.addBindValue(base + 10000);
        query.addBindValue(base);
        query.addBindValue(base);
        QVERIFY(query.exec());
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("waypoint-order"));
    {
        TrackRecorder draft(orderedTracks, location, orderedDatabase);
        const auto visible = draft.waypoints();
        QCOMPARE(visible.size(), 4);
        QCOMPARE(visible.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("later"));
        QCOMPARE(visible.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("first-tie"));
        QCOMPARE(visible.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("second-tie"));
        QCOMPARE(visible.at(3).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("zero"));
        QVERIFY2(draft.finish(), qPrintable(draft.error()));
    }
    QCOMPARE(orderedTracks.rowCount(), 2);
    const auto epochDate = QDateTime::fromMSecsSinceEpoch(0, localZone).date();
    QMap<QDate, QStringList> waypointsByDate;
    for (int i = 0; i < orderedTracks.rowCount(); ++i) {
        const auto fileName = orderedTracks.fileName(i);
        const auto date = QDate::fromString(QFileInfo(fileName).baseName().right(10), Qt::ISODate);
        QVERIFY(date.isValid());
        const auto document = OsmAnd::GpxDocument::loadFrom(
            orderedDirectory.filePath(QStringLiteral("tracks/") + fileName));
        QVERIFY(document);
        for (const auto &point : document->points)
            waypointsByDate[date].append(point->name);
    }
    QCOMPARE(waypointsByDate.value(epochDate), QStringList{QStringLiteral("zero")});
    QCOMPARE(waypointsByDate.value(firstTime.date()),
             (QStringList{QStringLiteral("first-tie"), QStringLiteral("second-tie"), QStringLiteral("later")}));
}

void MapViewTest::recoversRecordingWaypoints()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        auto legacy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("legacy-waypoints"));
        legacy.setDatabaseName(database);
        QVERIFY(legacy.open());
        QSqlQuery query(legacy);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE waypoints (id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " time INTEGER NOT NULL, latitude REAL NOT NULL, longitude REAL NOT NULL,"
            " name TEXT, category TEXT, description TEXT, track_name TEXT NOT NULL, stem TEXT NOT NULL,"
            " color TEXT, icon TEXT, background TEXT)")));
        legacy.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("legacy-waypoints"));
    MapLocation location(new TestPositionSource);
    const QPointF coordinate(24.159547, 56.92607);
    {
        QSettings blocked(directory.path(), QSettings::IniFormat);
        TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("blocked.sqlite")), &blocked);
        QVERIFY(recorder.shown());
        recorder.setShown(false);
        QVERIFY(!recorder.error().isEmpty());
        QVERIFY(recorder.shown());
        QVERIFY(blocked.value(QStringLiteral("recording/shown")).toBool());
    }
    qint64 keep = 0;
    qint64 remove = 0;
    const auto oldTime = QDateTime::currentDateTimeUtc().addDays(-3).toMSecsSinceEpoch();
    QDateTime updatedTime;
    {
        TrackRecorder recorder(tracks, location, database, &settings);
        QVERIFY(recorder.shown());
        recorder.setShown(false);
        QVERIFY(!recorder.shown());
        QVERIFY(!recorder.addWaypoint(coordinate, {}, {}, {}));
        recorder.start();
        QVERIFY(!recorder.addWaypoint(QPointF(361, 57), {}, {}, {}));
        QVERIFY(!recorder.addWaypoint(coordinate, QStringLiteral("Invalid"), {}, {},
                                     {{QStringLiteral("color"), QStringLiteral("invalid-color")}}));
        QVERIFY(recorder.waypoints().isEmpty());
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("River"), {}, {},
                                     {{QStringLiteral("color"), QStringLiteral("#d00d0d")},
            {QStringLiteral("icon"), QStringLiteral("special_star")},
            {QStringLiteral("address"), QStringLiteral("Forest road")}}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("Duplicate location"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("photo.tmp"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral(".jpg"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("photo%zz.jpg"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("a&\"<.jpg"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QStringLiteral("a\t\n\r.jpg"), {}, {}));
        QVERIFY(recorder.addWaypoint(coordinate, QString::fromUtf8("żółć 📷.jpg"), {}, {}));
        QVERIFY(recorder.canSave());
        QCOMPARE(recorder.pointCount(), 0);
        QCOMPARE(recorder.waypoints().size(), 8);
        keep = recorder.waypoints().first().toMap().value(QStringLiteral("id")).toLongLong();
        remove = recorder.waypoints().at(1).toMap().value(QStringLiteral("id")).toLongLong();
        QVERIFY(keep > 0 && remove > keep);
    }
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("waypoint-old-time"));
        db.setDatabaseName(database);
        QVERIFY(db.open());
        QSqlQuery query(db);
        query.prepare(QStringLiteral("UPDATE waypoints SET time = ? WHERE id = ?"));
        query.addBindValue(oldTime);
        query.addBindValue(keep);
        QVERIFY(query.exec());
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("waypoint-old-time"));
    {
        TrackRecorder recorder(tracks, location, database, &settings);
        QVERIFY(!recorder.shown());
        recorder.setShown(true);
        QVERIFY(recorder.shown());
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QVERIFY(recorder.canSave());
        QCOMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("color")).toString(),
                 QStringLiteral("#d00d0d"));
        QCOMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("address")).toString(),
                 QStringLiteral("Forest road"));
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("waypoint-fail-update"));
            db.setDatabaseName(database);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_waypoint_update BEFORE UPDATE ON waypoints "
                                              "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
            QVERIFY(!recorder.updateWaypoint(keep, QStringLiteral("Rejected"), {}, {}, {}));
            QCOMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("name")).toString(),
                     QStringLiteral("River"));
            QVERIFY(!recorder.error().isEmpty());
            QVERIFY(query.exec(QStringLiteral("SELECT time, name FROM waypoints WHERE id = %1").arg(keep)));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), oldTime);
            QCOMPARE(query.value(1).toString(), QStringLiteral("River"));
            query.finish();
            QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_waypoint_update")));
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("waypoint-fail-update"));
        const auto beforeUpdate = QDateTime::currentDateTimeUtc();
        QVERIFY(recorder.updateWaypoint(keep, QStringLiteral("Crossing"), QStringLiteral("Hike"),
                                        QStringLiteral("Downstream"),
                                        {{QStringLiteral("background"), QStringLiteral("square")}}));
        const auto afterUpdate = QDateTime::currentDateTimeUtc();
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("waypoint-check-time"));
            db.setDatabaseName(database);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("SELECT time FROM waypoints WHERE id = %1").arg(keep)));
            QVERIFY(query.next());
            updatedTime = QDateTime::fromMSecsSinceEpoch(query.value(0).toLongLong(), Qt::UTC);
            QVERIFY(updatedTime >= beforeUpdate && updatedTime <= afterUpdate);
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("waypoint-check-time"));
        const auto photo = recorder.waypoints().at(2).toMap().value(QStringLiteral("id")).toLongLong();
        QVERIFY(recorder.updateWaypoint(photo, QStringLiteral("photo.jpg"), {}, {}, {}));
        QVERIFY(recorder.removeWaypoint(remove));
        QVERIFY(!recorder.removeWaypoint(remove));
    }
    {
        TrackRecorder recorder(tracks, location, database);
        QCOMPARE(recorder.waypoints().size(), 7);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QVERIFY2(recorder.finish(), qPrintable(recorder.error()));
        QCOMPARE(recorder.state(), TrackRecorder::Idle);
        QVERIFY(!recorder.canSave());
        QVERIFY(recorder.waypoints().isEmpty());
    }
    QCOMPARE(tracks.rowCount(), 1);
    const auto points = tracks.overview(0).value(QStringLiteral("waypoints")).toList();
    QCOMPARE(points.size(), 7);
    const auto pointIt = std::find_if(points.cbegin(), points.cend(), [](const auto &value) {
        return value.toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Crossing");
    });
    QVERIFY(pointIt != points.cend());
    const auto point = pointIt->toMap();
    QCOMPARE(point.value(QStringLiteral("name")).toString(), QStringLiteral("Crossing"));
    QCOMPARE(point.value(QStringLiteral("category")).toString(), QStringLiteral("Hike"));
    QCOMPARE(point.value(QStringLiteral("description")).toString(), QStringLiteral("Downstream"));
    QCOMPARE(point.value(QStringLiteral("color")).toString(), QStringLiteral("#d00d0d"));
    QCOMPARE(point.value(QStringLiteral("icon")).toString(), QStringLiteral("special_star"));
    QCOMPARE(point.value(QStringLiteral("background")).toString(), QStringLiteral("square"));
    QCOMPARE(point.value(QStringLiteral("location")).toPointF(), coordinate);
    QFile exported(directory.filePath(QStringLiteral("tracks/") + tracks.fileName(0)));
    QVERIFY(exported.open(QIODevice::ReadOnly));
    QVERIFY(tracks.fileName(0).endsWith(u'_' + updatedTime.toLocalTime().date().toString(Qt::ISODate)
                                      + QStringLiteral(".gpx")));
    const auto xml = exported.readAll();
    QVERIFY(exported.seek(0));
    const auto saved = OsmAnd::GpxDocument::loadFrom(exported);
    QVERIFY(saved);
    QCOMPARE(saved->points.size(), 7);
    const auto crossing = std::find_if(saved->points.cbegin(), saved->points.cend(), [](const auto &p) { return p->name == QStringLiteral("Crossing"); });
    QVERIFY(crossing != saved->points.cend());
    QCOMPARE((*crossing)->timestamp.toSecsSinceEpoch(), updatedTime.toSecsSinceEpoch());
    QCOMPARE((*crossing)->getValues().value(QStringLiteral("address")).toString(), QStringLiteral("Forest road"));
    QVERIFY(xml.contains("Forest road"));
    QVERIFY(xml.contains("<link href=\"photo.jpg\""));
    // Android writes the original name as the XML attribute, not a parsed URL.
    QVERIFY(xml.contains("<link href=\"photo%zz.jpg\""));
    QVERIFY(xml.contains("<link href=\"a&amp;&quot;&lt;.jpg\""));
    QXmlStreamReader xmlReader(xml);
    QStringList hrefs;
    while (!xmlReader.atEnd()) {
        xmlReader.readNext();
        if (xmlReader.isStartElement() && xmlReader.name() == u"link")
            hrefs.append(xmlReader.attributes().value(u"href").toString());
    }
    QVERIFY2(!xmlReader.hasError(), qPrintable(xmlReader.errorString()));
    QVERIFY(hrefs.contains(QStringLiteral("photo%zz.jpg")));
    QVERIFY(hrefs.contains(QStringLiteral("a&\"<.jpg")));
    QVERIFY(hrefs.contains(QStringLiteral("a\t\n\r.jpg")));
    QVERIFY(hrefs.contains(QString::fromUtf8("żółć 📷.jpg")));
    QVERIFY(!xml.contains("<link href=\".jpg\""));
    QVERIFY(!xml.contains("<link href=\"Crossing\""));
    TrackRecorder recorder(tracks, location, database);
    QCOMPARE(recorder.state(), TrackRecorder::Idle);
    QVERIFY(recorder.waypoints().isEmpty());

    {
    QSettings retrySettings(directory.filePath(QStringLiteral("retry.ini")), QSettings::IniFormat);
    TrackRecorder retry(tracks, location, directory.filePath(QStringLiteral("retry.sqlite")), &retrySettings);
    retry.start();
    const auto invalid = QStringLiteral("bad") + QChar(1) + QStringLiteral(".jpg");
    QVERIFY(retry.addWaypoint(coordinate, invalid, {}, {}));
    QVERIFY(!retry.finish());
    QVERIFY(!retry.error().isEmpty());
    QCOMPARE(retry.state(), TrackRecorder::Paused);
    QVERIFY(retry.canSave());
    QCOMPARE(retry.waypoints().size(), 1);
    QCOMPARE(tracks.rowCount(), 1);
    const auto id = retry.waypoints().first().toMap().value(QStringLiteral("id")).toLongLong();
    QVERIFY(retry.updateWaypoint(id, QStringLiteral("fixed.jpg"), {}, {}, {}));
    QVERIFY2(retry.finish(), qPrintable(retry.error()));
    QCOMPARE(tracks.rowCount(), 2);

    // A directory at the exact output path makes QSaveFile commit fail even
    // when the process has elevated permissions. Retrying retains the draft.
    const auto ioPath = directory.filePath(QStringLiteral("io-tracks"));
    const auto ioDb = directory.filePath(QStringLiteral("io.sqlite"));
    Tracks ioTracks(ioPath);
    TrackRecorder io(ioTracks, location, ioDb);
    io.start();
    QVERIFY(io.addWaypoint(coordinate, QStringLiteral("io%zz.jpg"), {}, {}));
    QString ioStem;
    QDate ioDate;
    {
        auto inspection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("io-waypoint-inspection"));
        inspection.setDatabaseName(ioDb);
        QVERIFY(inspection.open());
        QSqlQuery query(inspection);
        QVERIFY(query.exec(QStringLiteral("SELECT stem, time FROM waypoints LIMIT 1")));
        QVERIFY(query.next());
        ioStem = query.value(0).toString();
        ioDate = QDateTime::fromMSecsSinceEpoch(query.value(1).toLongLong()).toLocalTime().date();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("io-waypoint-inspection"));
    const auto ioName = ioStem + u'_' + ioDate.toString(Qt::ISODate) + QStringLiteral(".gpx");
    QVERIFY(QDir().mkpath(QDir(ioPath).filePath(ioName)));
    QVERIFY(!io.finish());
    QVERIFY(!io.error().isEmpty());
    QVERIFY(io.canSave());
    QCOMPARE(io.waypoints().size(), 1);
    QCOMPARE(ioTracks.rowCount(), 0);
    QVERIFY(QDir().rmdir(QDir(ioPath).filePath(ioName)));
    QVERIFY2(io.finish(), qPrintable(io.error()));
    QCOMPARE(ioTracks.rowCount(), 1);

    // A later-date I/O failure must retain both raw links for a stable retry.
    const auto datedPath = directory.filePath(QStringLiteral("dated-link-tracks"));
    const auto datedDb = directory.filePath(QStringLiteral("dated-link.sqlite"));
    Tracks datedTracks(datedPath);
    {
        TrackRecorder dated(datedTracks, location, datedDb);
        dated.start();
        QVERIFY(dated.addWaypoint(coordinate, QStringLiteral("first%zz.jpg"), {}, {}));
        QVERIFY(dated.addWaypoint(coordinate, QStringLiteral("second&.jpg"), {}, {}));
    }
    const auto firstTime = QDateTime(QDate(2025, 1, 10), QTime(12, 0), Qt::LocalTime);
    const auto secondTime = firstTime.addDays(1);
    QString datedStem;
    {
        auto inspection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("dated-link-inspection"));
        inspection.setDatabaseName(datedDb);
        QVERIFY(inspection.open());
        QSqlQuery query(inspection);
        QVERIFY(query.exec(QStringLiteral("SELECT id, stem FROM waypoints ORDER BY id")));
        QVERIFY(query.next());
        const auto firstId = query.value(0).toLongLong();
        datedStem = query.value(1).toString();
        QVERIFY(query.next());
        const auto secondId = query.value(0).toLongLong();
        QSqlQuery update(inspection);
        QVERIFY(update.prepare(QStringLiteral("UPDATE waypoints SET time = ? WHERE id = ?")));
        update.addBindValue(firstTime.toMSecsSinceEpoch());
        update.addBindValue(firstId);
        QVERIFY(update.exec());
        update.bindValue(0, secondTime.toMSecsSinceEpoch());
        update.bindValue(1, secondId);
        QVERIFY(update.exec());
    }
    QSqlDatabase::removeDatabase(QStringLiteral("dated-link-inspection"));
    const auto firstName = datedStem + u'_' + firstTime.date().toString(Qt::ISODate) + QStringLiteral(".gpx");
    const auto secondName = datedStem + u'_' + secondTime.date().toString(Qt::ISODate) + QStringLiteral(".gpx");
    QVERIFY(QDir().mkpath(QDir(datedPath).filePath(secondName)));
    {
        TrackRecorder dated(datedTracks, location, datedDb);
        QCOMPARE(dated.waypoints().size(), 2);
        QVERIFY(!dated.finish());
        QVERIFY(!dated.error().isEmpty());
        QCOMPARE(dated.state(), TrackRecorder::Paused);
        QCOMPARE(dated.waypoints().size(), 2);
        QVERIFY(dated.canSave());
    }
    QFile firstFile(QDir(datedPath).filePath(firstName));
    QVERIFY(firstFile.open(QIODevice::ReadOnly));
    QVERIFY(firstFile.readAll().contains("<link href=\"first%zz.jpg\""));
    firstFile.close();
    QVERIFY(QDir().rmdir(QDir(datedPath).filePath(secondName)));
    TrackRecorder dated(datedTracks, location, datedDb);
    QCOMPARE(dated.state(), TrackRecorder::Paused);
    QCOMPARE(dated.waypoints().size(), 2);
    QVERIFY(dated.canSave());
    QVERIFY2(dated.finish(), qPrintable(dated.error()));
    QCOMPARE(datedTracks.rowCount(), 2);
    QCOMPARE(QDir(datedPath).entryList({QStringLiteral("*.gpx")}, QDir::Files).size(), 2);
    QFile secondFile(QDir(datedPath).filePath(secondName));
    QVERIFY(secondFile.open(QIODevice::ReadOnly));
    QVERIFY(secondFile.readAll().contains("<link href=\"second&amp;.jpg\""));
    }
}
