#include "mapview/imagery/StreetImageryTest.h"
#include "imagery/StreetImageryTileFixtures.h"

#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "map/MapView.h"
#include "imagery/StreetImageryLayer.h"
#include "mapview/imagery/StreetImageryTileServer.h"
#include "imagery/PanoramaxTile.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"

#include <proto/vector_tile.pb.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>
#include <ctime>
#include <limits>

using namespace MapViewTestSupport;

namespace {
class PacificTimeZone
{
public:
    PacificTimeZone()
    {
        qputenv("TZ", "America/Los_Angeles");
        tzset();
    }

    ~PacificTimeZone()
    {
        if (previous.isNull())
            qunsetenv("TZ");
        else
            qputenv("TZ", previous);
        tzset();
    }

private:
    const QByteArray previous = qgetenv("TZ");
};
}

void StreetImageryTest::keepsPanoramaxCalendarDay()
{
    const PacificTimeZone timezone;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QGeoRectangle bounds({-0.0005, 0.0005}, {-0.001, 0.001});
    StreetImageryTileServer dateServer(sampleTile(nullptr));
    QVERIFY(dateServer.listen(QHostAddress::LocalHost));
    QSettings dateSettings(directory.filePath(QStringLiteral("date-only.ini")), QSettings::IniFormat);
    ApplicationProfiles dateProfiles(dateSettings);
    StreetImageryLayer dateLayer(dateSettings, &dateProfiles, dateServer.endpoint());
    dateLayer.setViewport(bounds, 17);
    dateLayer.setShowOnMap(true);
    dateLayer.setEnabled(true);
    QTRY_COMPARE(dateLayer.features().pictures.size(), 1);
    for (const QByteArray zone : {QByteArray("America/Los_Angeles"), QByteArray("Pacific/Kiritimati")}) {
        qputenv("TZ", zone);
        tzset();
        QVERIFY(dateLayer.setFilters(QDate(2024, 7, 18), QDate(2024, 7, 18), false));
        QCOMPARE(dateLayer.features().pictures.size(), 1);
        QVERIFY(dateLayer.setFilters(QDate(2024, 7, 17), QDate(2024, 7, 17), false));
        QVERIFY(dateLayer.features().pictures.isEmpty());
        QVERIFY(dateLayer.setFilters(QDate(2024, 7, 19), QDate(2024, 7, 19), false));
        QVERIFY(dateLayer.features().pictures.isEmpty());
    }
    qputenv("TZ", "America/Los_Angeles");
    tzset();

    QVERIFY(dateLayer.setFilters({}, {}, false));
    const auto datedDetails = dateLayer.pictureDetails(QStringLiteral("sample-image"));
    QVERIFY(datedDetails.value(QStringLiteral("hasCaptureDate")).toBool());
    QVERIFY(datedDetails.value(QStringLiteral("capturedAt")).toDateTime().isValid());
    dateServer.setTile(sampleTile(nullptr, "2024-07-18", nullptr, nullptr, true));
    dateLayer.clearCache();
    QVERIFY(dateLayer.features().pictures.isEmpty());
    QTRY_COMPARE(dateLayer.features().pictures.size(), 1);
    const auto details = dateLayer.pictureDetails(QStringLiteral("sample-image"));
    QVERIFY(details.contains(QStringLiteral("hasCaptureDate")));
    QVERIFY(!details.value(QStringLiteral("hasCaptureDate")).toBool());
    QVERIFY(!details.value(QStringLiteral("capturedAt")).toDateTime().isValid());
}

void StreetImageryTest::filtersPanoramaxSequenceTimestamps()
{
    const PacificTimeZone timezone;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QGeoRectangle bounds({-0.0005, 0.0005}, {-0.001, 0.001});
    for (const auto &fixture : QList<QPair<QByteArray, int>>{
             {"2024-07-18 05:00:00Z", 17}, {"invalid", 0}}) {
        StreetImageryTileServer sequenceServer(sampleTile(nullptr, "2024-07-19", fixture.first.constData()));
        QVERIFY(sequenceServer.listen(QHostAddress::LocalHost));
        QSettings sequenceSettings(directory.filePath(QStringLiteral("sequence-ts-%1.ini").arg(QString::fromLatin1(fixture.first.toHex()))),
                                   QSettings::IniFormat);
        ApplicationProfiles sequenceProfiles(sequenceSettings);
        StreetImageryLayer sequenceLayer(sequenceSettings, &sequenceProfiles, sequenceServer.endpoint());
        sequenceLayer.setViewport(bounds, 17);
        sequenceLayer.setShowOnMap(true);
        sequenceLayer.setEnabled(true);
        QTRY_COMPARE(sequenceLayer.features().sequences.size(), 2);
        for (const int day : {17, 18, 19}) {
            QVERIFY(sequenceLayer.setFilters(QDate(2024, 7, day), QDate(2024, 7, day), false));
            QCOMPARE(sequenceLayer.features().sequences.size(), fixture.second == day ? 2 : 0);
        }
        QVERIFY(sequenceLayer.setFilters({}, {}, false));
        QCOMPARE(sequenceLayer.features().sequences.size(), 2);
    }
}

void StreetImageryTest::filtersPanoramaxSequenceOffsets()
{
    const PacificTimeZone timezone;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QGeoRectangle bounds({-0.0005, 0.0005}, {-0.001, 0.001});
    for (const auto &fixture : QList<QPair<QByteArray, int>>{
             {"2024-07-18+02:00", 18}, {"2024-07-18-0530", 18},
             {"2024-07-18 05:00:00Z", 17}, {"invalid", 0}}) {
        StreetImageryTileServer sequenceServer(sampleTile(nullptr, fixture.first.constData()));
        QVERIFY(sequenceServer.listen(QHostAddress::LocalHost));
        QSettings sequenceSettings(directory.filePath(QStringLiteral("sequence-%1.ini").arg(QString::fromLatin1(fixture.first.toHex()))),
                                   QSettings::IniFormat);
        ApplicationProfiles sequenceProfiles(sequenceSettings);
        StreetImageryLayer sequenceLayer(sequenceSettings, &sequenceProfiles, sequenceServer.endpoint());
        sequenceLayer.setViewport(bounds, 17);
        sequenceLayer.setShowOnMap(true);
        sequenceLayer.setEnabled(true);
        QTRY_COMPARE(sequenceLayer.features().sequences.size(), 2);
        for (const QByteArray zone : {QByteArray("America/Los_Angeles"), QByteArray("Pacific/Kiritimati")}) {
            qputenv("TZ", zone);
            tzset();
            const int expected = fixture.second == 17 && zone == "Pacific/Kiritimati" ? 18 : fixture.second;
            for (const int day : {17, 18, 19}) {
                QVERIFY(sequenceLayer.setFilters(QDate(2024, 7, day), QDate(2024, 7, day), false));
                QCOMPARE(sequenceLayer.features().sequences.size(), expected == day ? 2 : 0);
            }
        }
    }
}

void StreetImageryTest::usesPanoramaxWinterOffset()
{
    const PacificTimeZone timezone;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QGeoRectangle bounds({-0.0005, 0.0005}, {-0.001, 0.001});
    // The local date uses the daylight-saving offset at the capture instant,
    // not the current offset.
    StreetImageryTileServer winterServer(sampleTile("2024-01-18 07:30:00+00"));
    QVERIFY(winterServer.listen(QHostAddress::LocalHost));
    QSettings winterSettings(directory.filePath(QStringLiteral("winter.ini")), QSettings::IniFormat);
    ApplicationProfiles winterProfiles(winterSettings);
    StreetImageryLayer winter(winterSettings, &winterProfiles, winterServer.endpoint());
    winter.setViewport(bounds, 17);
    winter.setShowOnMap(true);
    winter.setEnabled(true);
    QTRY_COMPARE(winter.features().pictures.size(), 1);
    QVERIFY(winter.setFilters(QDate(2024, 1, 17), QDate(2024, 1, 17), false));
    QCOMPARE(winter.features().pictures.size(), 1);
    QVERIFY(winter.setFilters(QDate(2024, 1, 18), QDate(2024, 1, 18), false));
    QVERIFY(winter.features().pictures.isEmpty());
}

void StreetImageryTest::filtersInvalidPanoramaxDates()
{
    const PacificTimeZone timezone;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QGeoRectangle bounds({-0.0005, 0.0005}, {-0.001, 0.001});
    StreetImageryTileServer invalidServer(sampleTile("not-a-date"));
    QVERIFY(invalidServer.listen(QHostAddress::LocalHost));
    QSettings invalidSettings(directory.filePath(QStringLiteral("invalid.ini")), QSettings::IniFormat);
    ApplicationProfiles invalidProfiles(invalidSettings);
    StreetImageryLayer invalid(invalidSettings, &invalidProfiles, invalidServer.endpoint());
    invalid.setViewport(bounds, 17);
    invalid.setShowOnMap(true);
    invalid.setEnabled(true);
    QTRY_COMPARE(invalid.features().pictures.size(), 1);
    QVERIFY(invalid.setFilters(QDate(2024, 1, 1), {}, false));
    QVERIFY(invalid.features().pictures.isEmpty());
    QVERIFY(invalid.setFilters({}, QDate(2024, 1, 1), false));
    QVERIFY(invalid.features().pictures.isEmpty());
    QVERIFY(invalid.setFilters({}, {}, false));
    QCOMPARE(invalid.features().pictures.size(), 1);
}
