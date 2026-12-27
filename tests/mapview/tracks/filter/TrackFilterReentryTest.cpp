#include <OsmAndCore/QtExtensions.h>

#include "TrackFilterReentryTest.h"
#include "TrackFilterTestFixture.h"
#include "tracks/rendering/TrackDisplayCoordinator.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <stdexcept>
#include <utility>

using namespace TrackFilterTestSupport;

void TrackFilterReentryTest::filterSaveFailureRestoresBeforeErrorWithoutPublishing()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(root);
    QVERIFY(importFixture(directory, tracks));
    const QString file = QStringLiteral("morning.gpx");
    const QVariantMap original{{QStringLiteral("hdop"), 3.0}};
    QVERIFY(tracks.setGpsFilterSettings(file, original));
    QTRY_VERIFY(!tracks.m_display->filterForTesting().running());

    const auto ini = root + QStringLiteral("/selection.ini");
    QVERIFY(QFile::rename(ini, ini + QStringLiteral(".parked")));
    QVERIFY(QDir().mkdir(ini));
    int publications = 0;
    QVariantMap observed;
    connect(&tracks, &Tracks::visibilityChanged, &tracks, [&] { ++publications; });
    connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        if (!tracks.error().isEmpty())
            observed = tracks.gpsFilterSettings(file);
    });
    QVERIFY(!tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 1.0}}));
    QCOMPARE(observed, original);
    QCOMPARE(tracks.gpsFilterSettings(file), original);
    QCOMPARE(publications, 0);
    QVERIFY(!tracks.m_display->filterForTesting().running());
    QVERIFY(QDir().rmdir(ini));
    QVERIFY(QFile::rename(ini + QStringLiteral(".parked"), ini));
    Tracks reopened(root);
    QCOMPARE(reopened.gpsFilterSettings(file), original);
}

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

void TrackFilterReentryTest::nestedTrackDisplayPublicationRetainsGuard()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QStringList events;
    bool nested = false;
    connect(&tracks, &Tracks::visibilityChanged, &tracks, [&] {
        events.append(tracks.m_display->publishing() ? QStringLiteral("active") : QStringLiteral("inactive"));
        if (!std::exchange(nested, true)) {
            tracks.m_display->publishVisibility();
            events.append(tracks.m_display->publishing() ? QStringLiteral("outer-active")
                                                         : QStringLiteral("outer-inactive"));
        }
    });
    tracks.m_display->publishVisibility();
    QCOMPARE(events, (QStringList{QStringLiteral("active"), QStringLiteral("active"),
                                  QStringLiteral("outer-active")}));
    QVERIFY(!tracks.m_display->publishing());
}

void TrackFilterReentryTest::filteredDisplayPublicationAllowsOwnerDestruction()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    auto tracks = std::make_unique<Tracks>(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(directory, *tracks));
    const QString file = QStringLiteral("morning.gpx");
    QVERIFY(tracks->setGpsFilterSettings(file, {{QStringLiteral("hdop"), 3.0}}));
    QTRY_VERIFY(!tracks->m_display->filterForTesting().running());
    QVERIFY(!tracks->m_display->filterForTesting().results().isEmpty());
    auto *raw = tracks.get();
    QObject observer;
    bool notified = false;
    connect(raw, &Tracks::visibilityChanged, &observer, [&] {
        notified = true;
        tracks.reset();
    });
    QVERIFY(raw->setGpsFilterSettings(file, {{QStringLiteral("hdop"), 1.0}}));
    QVERIFY(notified);
    QVERIFY(!tracks);
}

void TrackFilterReentryTest::nestedFilterCommitDuringDisplayRefresh()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(root);
    QVERIFY(importFixture(directory, tracks));
    const QString file = QStringLiteral("morning.gpx");
    const QVariantMap nestedFilter{{QStringLiteral("hdop"), 2.0}};
    QVERIFY(tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 3.0}}));
    QTRY_VERIFY(!tracks.m_display->filterForTesting().running());
    QVERIFY(!tracks.m_display->filterForTesting().results().isEmpty());
    QStringList events;
    bool nested = false;
    bool nestedResult = false;
    connect(&tracks, &Tracks::visibilityChanged, &tracks, [&] {
        events.append(nested ? QStringLiteral("nested") : QStringLiteral("outer-refresh"));
        if (!std::exchange(nested, true))
            nestedResult = tracks.setGpsFilterSettings(file, nestedFilter);
    });
    QVERIFY(tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 1.0}}));
    QVERIFY(nestedResult);
    QCOMPARE(events, (QStringList{QStringLiteral("outer-refresh"), QStringLiteral("nested")}));
    QCOMPARE(tracks.gpsFilterSettings(file), nestedFilter);
    Tracks reopened(root);
    QCOMPARE(reopened.gpsFilterSettings(file), nestedFilter);
}

void TrackFilterReentryTest::publicationGuardRestoredAfterException()
{
    TrackDisplayCoordinator display(QString(), [] { return TrackDisplayCoordinator::Snapshot{}; },
                                    [] { throw std::runtime_error("observer"); });
    QVERIFY_EXCEPTION_THROWN(display.publishVisibility(), std::runtime_error);
    QVERIFY(!display.publishing());
}

void TrackFilterReentryTest::nestedPublicationDoesNotSuppressAppearanceRefresh()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(directory, tracks));
    const QString file = QStringLiteral("morning.gpx");
    const int row = tracks.rowForFile(file);
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    bool outer = false;
    bool changed = false;
    bool changeResult = false;
    int publications = 0;
    connect(&tracks, &Tracks::visibilityChanged, &tracks, [&] {
        ++publications;
        if (!std::exchange(outer, true)) {
            tracks.m_display->publishVisibility();
            changed = true;
            changeResult = tracks.setGradientAppearance(row, {}, QStringLiteral("bold"), QStringLiteral("slope"));
        }
    });
    tracks.m_display->publishVisibility();
    QVERIFY(changed);
    QVERIFY(changeResult);
    QCOMPARE(publications, 3);
    QTRY_VERIFY(!tracks.m_display->slopeForTesting().running()
                && tracks.m_display->slopeForTesting().results().contains(file));
    const auto slopes = tracks.m_display->slopeForTesting().results().value(file);
    QVERIFY(!slopes.segments.isEmpty());
    QVERIFY(!slopes.segments.first().isEmpty());
}
