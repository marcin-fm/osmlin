#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "settings/ApplicationProfiles.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

void TrackTargetTest::recoveryReplacementSession_data()
{
    QTest::addColumn<bool>("sameSettings");
    QTest::addColumn<bool>("onAcceptance");
    QTest::newRow("same-problem-cleared") << true << false;
    QTest::newRow("different-problem-cleared") << false << false;
    QTest::newRow("same-accepted") << true << true;
    QTest::newRow("different-accepted") << false << true;
}

void TrackTargetTest::recoveryReplacementSession()
{
    QFETCH(bool, sameSettings);
    QFETCH(bool, onAcceptance);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings original(directory.filePath(QStringLiteral("original.ini")), QSettings::IniFormat);
    QSettings replacement(directory.filePath(QStringLiteral("replacement.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                            {QStringLiteral("destination"), QPointF(0.02, 0.01)}};
    original.setValue(key, saved);
    replacement.setValue(key, saved);
    RoutePlanner planner;
    planner.setSettings(original);
    planner.restoreNavigation(nullptr, {});
    QVERIFY(planner.resumePending());
    QCOMPARE(planner.resumeProblem(), QStringLiteral("Waiting for your location."));

    QStringList events;
    bool reloaded = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        events.append(QStringLiteral("%1:%2:%3:%4")
                          .arg(planner.resumePending()).arg(planner.resumeProblem().isEmpty())
                          .arg(original.contains(key)).arg(replacement.contains(key)));
        if (!reloaded && planner.resumeProblem().isEmpty()
            && planner.resumePending() != onAcceptance) {
            reloaded = true;
            planner.setSettings(sameSettings ? original : replacement);
            events.append(QStringLiteral("reload-returned"));
        }
    });
    planner.restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(reloaded);
    const QStringList expected = onAcceptance
        ? QStringList{QStringLiteral("1:1:1:1"), QStringLiteral("0:1:1:1"),
                      QStringLiteral("1:1:1:1"), QStringLiteral("reload-returned")}
        : QStringList{QStringLiteral("1:1:1:1"), QStringLiteral("1:1:1:1"),
                      QStringLiteral("reload-returned")};
    QCOMPARE(events, expected);
    QVERIFY(planner.resumePending());
    QVERIFY(planner.resumeProblem().isEmpty());
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.guiding());
    QCOMPARE(original.value(key).toMap(), saved);
    QCOMPARE(replacement.value(key).toMap(), saved);
}

void TrackTargetTest::recoveryStopPreservesReplacementSession()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings original(directory.filePath(QStringLiteral("original.ini")), QSettings::IniFormat);
    QSettings replacement(directory.filePath(QStringLiteral("replacement.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                            {QStringLiteral("destination"), QPointF(0.02, 0.01)}};
    original.setValue(key, saved);
    replacement.setValue(key, saved);
    RoutePlanner planner;
    planner.setSettings(original);
    QStringList events;
    bool reloaded = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        events.append(QStringLiteral("%1:%2:%3:%4")
                          .arg(planner.resumePending()).arg(planner.resumeProblem().isEmpty())
                          .arg(original.contains(key)).arg(replacement.contains(key)));
        if (!reloaded && !planner.resumePending()) {
            reloaded = true;
            planner.setSettings(replacement);
            events.append(QStringLiteral("reload-returned"));
        }
    });
    planner.stopGuidance();
    QVERIFY(reloaded);
    QCOMPARE(events, QStringList({QStringLiteral("0:1:1:1"), QStringLiteral("1:1:1:1"),
                                  QStringLiteral("reload-returned")}));
    QVERIFY(planner.resumePending());
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QCOMPARE(original.value(key).toMap(), saved);
    QCOMPARE(replacement.value(key).toMap(), saved);
}

void TrackTargetTest::recoveryNestedAssessmentOwnsAttempt()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                            {QStringLiteral("destination"), QPointF(0.02, 0.01)}};
    settings.setValue(key, saved);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.restoreNavigation(nullptr, {});
    QVERIFY(planner.resumePending());
    const auto now = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo first(QGeoCoordinate(0, 0), now);
    const QGeoPositionInfo latest(QGeoCoordinate(0.003, 0.004), now);
    QStringList events;
    bool nested = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        events.append(QStringLiteral("%1:%2:%3")
                          .arg(planner.resumePending()).arg(planner.resumeProblem().isEmpty())
                          .arg(settings.contains(key)));
        if (!nested && planner.resumePending() && planner.resumeProblem().isEmpty()) {
            nested = true;
            planner.restoreNavigation(nullptr, latest);
            events.append(QStringLiteral("nested-returned"));
        }
    });
    planner.restoreNavigation(nullptr, first);
    QVERIFY(nested);
    QCOMPARE(events, QStringList({QStringLiteral("1:1:1"), QStringLiteral("0:1:1"),
                                  QStringLiteral("0:1:1"), QStringLiteral("nested-returned")}));
    QVERIFY(!planner.resumePending());
    QVERIFY(settings.contains(key));
    QTRY_VERIFY(planner.guiding());
    QCOMPARE(planner.routeStart(), latest.coordinate());
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.01, 0.02));
}

void TrackTargetTest::recoveryAcceptedDiscardSignalOrder()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    settings.setValue(key, QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                       {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.restoreNavigation(nullptr, {});
    QVERIFY(planner.resumePending());
    QStringList events;
    bool discarded = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        events.append(QStringLiteral("%1:%2:%3")
                          .arg(planner.resumePending()).arg(planner.resumeProblem().isEmpty())
                          .arg(settings.contains(key)));
        if (!planner.resumePending() && !discarded) {
            discarded = true;
            planner.discardSavedNavigation();
            events.append(QStringLiteral("discard-returned"));
        }
    });
    planner.restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(discarded);
    QCOMPARE(events, QStringList({QStringLiteral("1:1:1"), QStringLiteral("0:1:1"),
                                  QStringLiteral("discard-returned"), QStringLiteral("0:1:1")}));
    QVERIFY(!planner.resumePending());
    QVERIFY(settings.contains(key));
    QTRY_VERIFY(planner.guiding());
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.01, 0.02));
}

void TrackTargetTest::recoveryStopDuringAssessment()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    settings.setValue(key, QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                       {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.restoreNavigation(nullptr, {});
    QVERIFY(planner.resumePending());
    QStringList events;
    bool stopped = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        events.append(QStringLiteral("%1:%2:%3")
                          .arg(planner.resumePending()).arg(planner.resumeProblem().isEmpty())
                          .arg(settings.contains(key)));
        if (!stopped && planner.resumePending() && planner.resumeProblem().isEmpty()) {
            stopped = true;
            planner.stopGuidance();
            events.append(QStringLiteral("stop-returned"));
        }
    });
    planner.restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(stopped);
    QCOMPARE(events, QStringList({QStringLiteral("1:1:1"), QStringLiteral("0:1:1"),
                                  QStringLiteral("stop-returned")}));
    QVERIFY(!planner.resumePending());
    QVERIFY(!settings.contains(key));
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.guiding());
}

void TrackTargetTest::recoveryNestedSettingsReplacement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings first(directory.filePath(QStringLiteral("first.ini")), QSettings::IniFormat);
    QSettings second(directory.filePath(QStringLiteral("second.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                            {QStringLiteral("destination"), QPointF(0.02, 0.01)}};
    second.setValue(key, saved);
    second.setValue(QStringLiteral("routing/gpxPassWholeRoute"), true);
    RoutePlanner planner;
    QStringList events;
    bool replaced = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        events.append(QStringLiteral("%1:%2:%3")
                          .arg(planner.resumePending()).arg(planner.resumeProblem().isEmpty())
                          .arg(second.contains(key)));
        if (!replaced) {
            replaced = true;
            planner.setSettings(second);
            events.append(QStringLiteral("nested-returned"));
        }
    });
    planner.setSettings(first);
    QVERIFY(replaced);
    QCOMPARE(events, QStringList({QStringLiteral("0:1:1"), QStringLiteral("1:1:1"),
                                  QStringLiteral("nested-returned")}));
    QVERIFY(planner.resumePending());
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QCOMPARE(second.value(key).toMap(), saved);
    QVERIFY(!first.contains(key));
    QVERIFY(planner.trackFromBeginning());
}

void TrackTargetTest::recoveryNestedRetryGate_data()
{
    QTest::addColumn<int>("scenario");
    QTest::newRow("blocked-ordinary") << 0;
    QTest::newRow("blocked-explicit") << 1;
    QTest::newRow("waiting-valid-fix") << 2;
    QTest::newRow("retry-cleared-nested-ordinary") << 3;
}

void TrackTargetTest::recoveryNestedRetryGate()
{
    QFETCH(int, scenario);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap valid{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                            {QStringLiteral("destination"), QPointF(0.02, 0.01)}};
    const QVariantMap invalid{{QStringLiteral("profile"), QStringLiteral("invalid")},
                              {QStringLiteral("destination"), QPointF(0.02, 0.01)}};
    settings.setValue(key, scenario == 2 ? valid : invalid);
    RoutePlanner planner;
    planner.setSettings(settings);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    if (scenario == 3) {
        planner.restoreNavigation(nullptr, fix);
        QVERIFY(!planner.resumeProblem().isEmpty());
        settings.setValue(key, valid);
    }
    QStringList events;
    bool nested = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        events.append(QStringLiteral("%1:%2:%3")
                          .arg(planner.resumePending()).arg(planner.resumeProblem().isEmpty())
                          .arg(settings.contains(key)));
        if (!nested && planner.resumePending()
            && (scenario == 3 ? planner.resumeProblem().isEmpty() : !planner.resumeProblem().isEmpty())) {
            nested = true;
            settings.setValue(key, valid);
            if (scenario == 1)
                planner.resumeSavedNavigation();
            else
                planner.restoreNavigation(nullptr, fix);
            events.append(QStringLiteral("nested-returned"));
        }
    });
    if (scenario == 2)
        planner.restoreNavigation(nullptr, {});
    else if (scenario == 3)
        planner.resumeSavedNavigation();
    else
        planner.restoreNavigation(nullptr, fix);
    QVERIFY(nested);
    if (scenario == 0) {
        QCOMPARE(events, QStringList({QStringLiteral("1:0:1"), QStringLiteral("1:1:1"),
                                      QStringLiteral("nested-returned")}));
        QVERIFY(planner.resumePending());
        QCOMPARE(planner.state(), RoutePlanner::Idle);
        QVERIFY(!planner.guiding());
        QCOMPARE(settings.value(key).toMap(), valid);
        planner.resumeSavedNavigation();
    } else {
        const QStringList expected = scenario == 3
            ? QStringList{QStringLiteral("1:1:1"), QStringLiteral("0:1:1"),
                          QStringLiteral("0:1:1"), QStringLiteral("nested-returned")}
            : QStringList{QStringLiteral("1:0:1"), QStringLiteral("1:1:1"),
                          QStringLiteral("0:1:1"), QStringLiteral("0:1:1"),
                          QStringLiteral("nested-returned")};
        QCOMPARE(events, expected);
    }
    QVERIFY(!planner.resumePending());
    QVERIFY(settings.contains(key));
    QTRY_VERIFY(planner.guiding());
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.01, 0.02));
}
