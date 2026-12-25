#include <OsmAndCore/QtExtensions.h>

#include "TrackFilterReentryTest.h"
#include "TrackFilterTestFixture.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace TrackFilterTestSupport;

void TrackFilterReentryTest::filterSaveFailureReentrantDeletion()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(root);
    QVERIFY(importFixture(directory, tracks));
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap original{{QStringLiteral("hdop"), 3.0}};
    QVERIFY(tracks.setGpsFilterSettings(file, original));
    const auto ini = root + QStringLiteral("/selection.ini");
    QVERIFY(QFile::rename(ini, ini + QStringLiteral(".parked")));
    QVERIFY(QDir().mkdir(ini));
    bool removed = false;
    connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        if (!removed && !tracks.error().isEmpty()) {
            removed = true;
            tracks.removeTrackFile(file);
        }
    });
    QVERIFY(!tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 1.0}}));
    QVERIFY(removed);
    QCOMPARE(tracks.count(), 0);
    QVERIFY(QDir().rmdir(ini));
    QVERIFY(QFile::rename(ini + QStringLiteral(".parked"), ini));
}

void TrackFilterReentryTest::filterSaveSuccessReentrantRelocation()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(root);
    QVERIFY(importFixture(directory, tracks));
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap filter{{QStringLiteral("hdop"), 3.0}};
    QVERIFY(!tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), -1.0}}));
    QString renamed;
    connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        if (tracks.error().isEmpty() && renamed.isEmpty())
            renamed = tracks.renameTrack(tracks.rowForFile(file), QStringLiteral("renamed"));
    });
    QVERIFY(tracks.setGpsFilterSettings(file, filter));
    QCOMPARE(renamed, QStringLiteral("renamed"));
    QCOMPARE(tracks.gpsFilterSettings(QStringLiteral("renamed.gpx")), filter);
    Tracks reopened(root);
    QCOMPARE(reopened.gpsFilterSettings(QStringLiteral("renamed.gpx")), filter);
}

void TrackFilterReentryTest::filterSaveFailureReentrantUpdate()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(root);
    QVERIFY(importFixture(directory, tracks));
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap original{{QStringLiteral("hdop"), 3.0}};
    const QVariantMap nestedFilter{{QStringLiteral("hdop"), 2.0}};
    QVERIFY(tracks.setGpsFilterSettings(file, original));
    const auto ini = root + QStringLiteral("/selection.ini");
    QVERIFY(QFile::rename(ini, ini + QStringLiteral(".parked")));
    QVERIFY(QDir().mkdir(ini));
    bool nested = false;
    bool nestedResult = false;
    connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        if (!nested && !tracks.error().isEmpty()) {
            nested = true;
            QVERIFY(QDir().rmdir(ini));
            QVERIFY(QFile::rename(ini + QStringLiteral(".parked"), ini));
            nestedResult = tracks.setGpsFilterSettings(file, nestedFilter);
        }
    });
    QVERIFY(!tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 1.0}}));
    QVERIFY(nested);
    QVERIFY(nestedResult);
    QCOMPARE(tracks.gpsFilterSettings(file), nestedFilter);
    Tracks reopened(root);
    QCOMPARE(reopened.gpsFilterSettings(file), nestedFilter);
}

void TrackFilterReentryTest::filterSaveSuccessReentrantUpdate()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(root);
    QVERIFY(importFixture(directory, tracks));
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap nestedFilter{{QStringLiteral("hdop"), 2.0}};
    QVERIFY(!tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), -1.0}}));
    int publications = 0;
    connect(&tracks, &Tracks::visibilityChanged, &tracks, [&] { ++publications; });
    bool nested = false;
    bool nestedResult = false;
    connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        if (!nested && tracks.error().isEmpty()) {
            nested = true;
            nestedResult = tracks.setGpsFilterSettings(file, nestedFilter);
        }
    });
    QVERIFY(tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 3.0}}));
    QVERIFY(nested);
    QVERIFY(nestedResult);
    QCOMPARE(publications, 1);
    QCOMPARE(tracks.gpsFilterSettings(file), nestedFilter);
    Tracks reopened(root);
    QCOMPARE(reopened.gpsFilterSettings(file), nestedFilter);
}

void TrackFilterReentryTest::filterSaveSuccessReentrantDestruction()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    auto tracks = std::make_unique<Tracks>(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(directory, *tracks));
    const auto file = QStringLiteral("morning.gpx");
    QVERIFY(!tracks->setGpsFilterSettings(file, {{QStringLiteral("hdop"), -1.0}}));
    auto *raw = tracks.get();
    connect(raw, &Tracks::errorChanged, raw, [&] {
        if (raw->error().isEmpty())
            tracks.reset();
    });
    QVERIFY(raw->setGpsFilterSettings(file, {{QStringLiteral("hdop"), 3.0}}));
    QVERIFY(!tracks);
}
