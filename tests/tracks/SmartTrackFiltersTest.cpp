#include "tracks/filter/AndroidTrackFilters.h"
#include "tracks/filter/SmartTrackFolders.h"
#include "tracks/filter/TrackFilters.h"

#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

class SmartTrackFiltersTest : public QObject
{
    Q_OBJECT
private slots:
    void smartFilterRangeTypes_data();
    void smartFilterRangeTypes();
    void smartFilterNonRangeTypes_data();
    void smartFilterNonRangeTypes();
};

void SmartTrackFiltersTest::smartFilterRangeTypes_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<QString>("minimum");
    QTest::addColumn<QString>("maximum");
    QTest::addColumn<QString>("metric");
    const struct { const char *type; const char *min; const char *max; const char *metric; } rows[] = {
        {"LENGTH", "minDistance", "maxDistance", "distance"},
        {"DURATION", "minDuration", "maxDuration", "duration"},
        {"MAX_ALTITUDE", "minAltitude", "maxAltitude", "altitude"},
        {"TIME_IN_MOTION", "minMovingTime", "maxMovingTime", "movingTime"},
        {"AVERAGE_SPEED", "minAverageSpeed", "maxAverageSpeed", "averageSpeed"},
        {"MAX_SPEED", "minMaximumSpeed", "maxMaximumSpeed", "maximumSpeed"},
        {"UPHILL", "minUphill", "maxUphill", "uphill"},
        {"DOWNHILL", "minDownhill", "maxDownhill", "downhill"},
        {"AVERAGE_ALTITUDE", "minAverageAltitude", "maxAverageAltitude", "averageAltitude"},
        {"AVERAGE_SENSOR_SPEED", "minSensorSpeed", "maxSensorSpeed", "avgSensorSpeed"},
        {"MAX_SENSOR_SPEED", "minPeakSensorSpeed", "maxPeakSensorSpeed", "maxSensorSpeed"},
        {"AVERAGE_SENSOR_HEART_RATE", "minHeartRate", "maxHeartRate", "avgHeartRate"},
        {"MAX_SENSOR_HEART_RATE", "minPeakHeartRate", "maxPeakHeartRate", "maxHeartRate"},
        {"AVERAGE_SENSOR_CADENCE", "minCadence", "maxCadence", "avgCadence"},
        {"MAX_SENSOR_CADENCE", "minPeakCadence", "maxPeakCadence", "maxCadence"},
        {"AVERAGE_SENSOR_BICYCLE_POWER", "minPower", "maxPower", "avgPower"},
        {"MAX_SENSOR_BICYCLE_POWER", "minPeakPower", "maxPeakPower", "maxPower"},
        {"AVERAGE_SENSOR_TEMPERATURE", "minTemperature", "maxTemperature", "avgTemperature"},
        {"MAX_SENSOR_TEMPERATURE", "minPeakTemperature", "maxPeakTemperature", "maxTemperature"},
    };
    for (const auto &row : rows)
        QTest::newRow(row.type) << QString::fromLatin1(row.type) << QString::fromLatin1(row.min)
                               << QString::fromLatin1(row.max) << QString::fromLatin1(row.metric);
}

void SmartTrackFiltersTest::smartFilterRangeTypes()
{
    QFETCH(QString, type);
    QFETCH(QString, minimum);
    QFETCH(QString, maximum);
    QFETCH(QString, metric);
    const QVariantMap values{{minimum, 10.0}, {maximum, 20.0}};
    const auto criteria = TrackFilters::normalize(values);
    QVERIFY(criteria);
    const auto encoded = AndroidTrackFilters::encode(*criteria);
    QCOMPARE(encoded.size(), 1);
    QCOMPARE(encoded.first().toObject().value("filterType").toString(), type);
    QCOMPARE(AndroidTrackFilters::decode(encoded), criteria);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("folders.json");
    SmartTrackFolders folders(path);
    QVERIFY(folders.save({}, "range", *criteria));
    SmartTrackFolders reopened(path);
    QCOMPARE(reopened.criteria("range"), *criteria);
    QVERIFY(reopened.save("range", "range", {{minimum, 15.0}}));
    SmartTrackFolders edited(path);
    QCOMPARE(edited.criteria("range"), (QVariantMap{{minimum, 15.0}}));
    TrackFilters::Track track;
    const auto setValue = [&](double value) {
        if (metric == "distance") track.distance = value;
        else if (metric == "duration") track.duration = value;
        else if (metric == "altitude") track.maximumAltitude = value;
        else track.metrics.insert(metric, value);
    };
    setValue(10);
    QVERIFY(TrackFilters::matches(*criteria, track));
    setValue(20);
    QVERIFY(TrackFilters::matches(*criteria, track));
    setValue(9);
    QVERIFY(!TrackFilters::matches(*criteria, track));
    setValue(21);
    QVERIFY(!TrackFilters::matches(*criteria, track));
    if (metric == "altitude") {
        track.hasMaximumAltitude = false;
        QVERIFY(!TrackFilters::matches(*criteria, track));
        const auto defaults = TrackFilters::normalize({{minimum, -100}, {maximum, -100}});
        QVERIFY(defaults);
        QVERIFY(TrackFilters::matches(*defaults, track));
    } else if (metric != "distance" && metric != "duration") {
        track.metrics.remove(metric);
        QVERIFY(!TrackFilters::matches(*criteria, track));
        const auto defaults = TrackFilters::normalize({{maximum, 0}});
        QVERIFY(defaults);
        QVERIFY(TrackFilters::matches(*defaults, track));
    }
    const auto lowerOnly = TrackFilters::normalize({{minimum, 10}});
    const auto upperOnly = TrackFilters::normalize({{maximum, 20}});
    QVERIFY(lowerOnly && upperOnly);
    QCOMPARE(AndroidTrackFilters::decode(AndroidTrackFilters::encode(*lowerOnly)), lowerOnly);
    QCOMPARE(AndroidTrackFilters::decode(AndroidTrackFilters::encode(*upperOnly)), upperOnly);
    if (metric == "altitude") track.hasMaximumAltitude = true;
    setValue(1000);
    QVERIFY(TrackFilters::matches(*lowerOnly, track));
    setValue(0);
    QVERIFY(TrackFilters::matches(*upperOnly, track));
}

void SmartTrackFiltersTest::smartFilterNonRangeTypes_data()
{
    QTest::addColumn<QString>("type");
    for (const char *type : {"NAME", "DATE_CREATION", "FOLDER", "CITY", "ACTIVITY", "COLOR", "WIDTH", "OTHER"})
        QTest::newRow(type) << QString::fromLatin1(type);
}

void SmartTrackFiltersTest::smartFilterNonRangeTypes()
{
    QFETCH(QString, type);
    TrackFilters::Track track;
    QVariantMap values;
    if (type == "NAME") { values = {{"name", "RIDE"}}; track.name = "Morning ride"; }
    else if (type == "DATE_CREATION") {
        values = {{"fromMillis", qint64(1000)}, {"toMillis", qint64(2000)}};
        track.hasCreationTime = true; track.creationTime = 1000;
    } else if (type == "FOLDER") {
        values = {{"folders", QStringList{"Trips", "Other"}}}; track.fileName = "Trips/sub/ride.gpx";
    } else if (type == "CITY") { values = {{"cities", QStringList{"Riga", "Paris"}}}; track.city = "Riga"; }
    else if (type == "ACTIVITY") { values = {{"activities", QStringList{"cycling", "walking"}}}; track.activity = "cycling"; }
    else if (type == "COLOR") { values = {{"colors", QStringList{"#FF0000", ""}}}; track.color = "#FF0000"; }
    else if (type == "WIDTH") { values = {{"widths", QStringList{"thin", "wide"}}}; track.width = "thin"; }
    else { values = {{"visible", true}, {"waypoints", true}, {"vehicleMetrics", true}};
        track.visible = track.hasWaypoints = track.hasVehicleMetrics = true; }
    const auto criteria = TrackFilters::normalize(values);
    QVERIFY(criteria);
    const auto encoded = AndroidTrackFilters::encode(*criteria);
    QCOMPARE(encoded.size(), 1);
    QCOMPARE(encoded.first().toObject().value("filterType").toString(), type);
    QCOMPARE(AndroidTrackFilters::decode(encoded), criteria);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("folders.json");
    SmartTrackFolders folders(path);
    QVERIFY(folders.save({}, "selection", *criteria));
    SmartTrackFolders reopened(path);
    QCOMPARE(reopened.criteria("selection"), *criteria);
    QVERIFY(TrackFilters::matches(*criteria, track));
    if (type == "NAME") track.name.clear();
    else if (type == "DATE_CREATION") {
        track.creationTime = 2000;
        QVERIFY(TrackFilters::matches(*criteria, track));
        track.creationTime = 2001;
    } else if (type == "FOLDER") track.fileName = "Different/ride.gpx";
    else if (type == "CITY") track.cityKnown = false;
    else if (type == "ACTIVITY") track.activity.clear();
    else if (type == "COLOR") track.color = "#00FF00";
    else if (type == "WIDTH") track.width.clear();
    else track.hasWaypoints = false;
    QVERIFY(!TrackFilters::matches(*criteria, track));
}

QTEST_GUILESS_MAIN(SmartTrackFiltersTest)
#include "SmartTrackFiltersTest.moc"
