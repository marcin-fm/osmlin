#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "MapViewTest.h"
#include "routing/RoutePlanner.h"
#include "settings/ApplicationProfiles.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

void MapViewTest::reloadsNavigationProfilePreferences()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(QStringLiteral("car"));
    planner.setShowArrivalTime(false);
    planner.setArrivalDistance(RoutePlanner::ArrivalEarly);
    QVERIFY(!planner.showArrivalTime());
    QCOMPARE(planner.arrivalDistance(), RoutePlanner::ArrivalEarly);

    settings.remove(QStringLiteral("navigation/showArrivalTime/car"));
    settings.remove(QStringLiteral("navigation/arrivalDistance/car"));
    settings.setValue(QStringLiteral("navigation/showArrivalTime/bicycle"), false);
    planner.setSettings(settings);
    QVERIFY(planner.showArrivalTime());
    QCOMPARE(planner.arrivalDistance(), RoutePlanner::ArrivalNormal);
    planner.setProfile(QStringLiteral("bicycle"));
    QVERIFY(!planner.showArrivalTime());
}

void MapViewTest::clearsUnavailableRoutingProfileSelection()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("profiles/available"), QStringList{QStringLiteral("car")});

    ApplicationProfiles profiles(settings);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setApplicationProfiles(&profiles);
    profiles.setActive(QStringLiteral("car"));

    QCOMPARE(planner.applicationRoutingProfiles().size(), 1);
    QCOMPARE(planner.applicationRoutingProfiles().first().toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("car"));
    planner.setSelectedApplicationProfile(QStringLiteral("car"));
    QCOMPARE(planner.selectedApplicationProfile(), QStringLiteral("car"));
    QCOMPARE(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString(), QStringLiteral("car"));

    QSignalSpy selectionChanges(&planner, &RoutePlanner::selectedApplicationProfileChanged);
    QVERIFY(profiles.setAvailable(QStringLiteral("car"), false));

    QVERIFY(planner.applicationRoutingProfiles().isEmpty());
    QVERIFY(planner.selectedApplicationProfile().isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("routing/selectedApplicationProfile")));
    QCOMPARE(selectionChanges.size(), 1);
}

void MapViewTest::ordersRoutingProfileSelectionSignals()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(QStringLiteral("truck"), true));
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setApplicationProfiles(&profiles);
    planner.setSelectedApplicationProfile(QStringLiteral("car"));

    QStringList events;
    connect(&planner, &RoutePlanner::selectedApplicationProfileChanged, &planner, [&] {
        events << QStringLiteral("selected:%1:%2:%3")
                      .arg(planner.selectedApplicationProfile(), planner.profile(),
                           settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString());
    });
    connect(&planner, &RoutePlanner::profileChanged, &planner, [&] {
        events << QStringLiteral("profile:%1:%2:%3")
                      .arg(planner.selectedApplicationProfile(), planner.profile(),
                           settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString());
    });
    connect(&planner, &RoutePlanner::applicationProfilesChanged, &planner, [&] {
        events << QStringLiteral("available:%1:%2").arg(planner.selectedApplicationProfile(), planner.profile());
    });

    planner.setSelectedApplicationProfile(QStringLiteral("truck"));
    QCOMPARE(events, (QStringList{QStringLiteral("profile:truck:truck:truck"),
                                  QStringLiteral("selected:truck:truck:truck")}));
    events.clear();
    planner.setProfile(QStringLiteral("car"));
    QCOMPARE(events, (QStringList{QStringLiteral("selected:car:truck:car"),
                                  QStringLiteral("profile:car:car:car")}));
    events.clear();
    profiles.setActive(QStringLiteral("truck"));
    QVERIFY(profiles.setAvailable(QStringLiteral("car"), false));
    QCOMPARE(events, (QStringList{QStringLiteral("profile:truck:truck:truck"),
                                  QStringLiteral("selected:truck:truck:truck"),
                                  QStringLiteral("available:truck:truck")}));
}

void MapViewTest::replacesRoutingApplicationProfiles()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles first(settings);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setApplicationProfiles(&first);
    planner.setSelectedApplicationProfile(QStringLiteral("car"));
    ApplicationProfiles replacement(settings);
    QStringList events;
    connect(&planner, &RoutePlanner::selectedApplicationProfileChanged, &planner, [&] {
        events << QStringLiteral("selected");
    });
    connect(&planner, &RoutePlanner::applicationProfilesChanged, &planner, [&] {
        events << QStringLiteral("available");
    });
    planner.setApplicationProfiles(&replacement);
    QCOMPARE(planner.selectedApplicationProfile(), QStringLiteral("car"));
    QCOMPARE(events, (QStringList{QStringLiteral("available")}));
    events.clear();
    QVERIFY(first.setAvailable(QStringLiteral("car"), false));
    QVERIFY(events.isEmpty());
    planner.setApplicationProfiles(nullptr);
    QCOMPARE(events, (QStringList{QStringLiteral("selected"), QStringLiteral("available")}));
    QCOMPARE(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString(), QStringLiteral("car"));
    events.clear();
    planner.setApplicationProfiles(&replacement);
    QCOMPARE(planner.selectedApplicationProfile(), QStringLiteral("car"));
    QCOMPARE(events, (QStringList{QStringLiteral("selected"), QStringLiteral("available")}));
    events.clear();
    replacement.setActive(QStringLiteral("bicycle"));
    QVERIFY(replacement.setAvailable(QStringLiteral("car"), false));
    QCOMPARE(planner.selectedApplicationProfile(), QStringLiteral("bicycle"));
    QCOMPARE(planner.profile(), QStringLiteral("bicycle"));
    QCOMPARE(events, (QStringList{QStringLiteral("selected"), QStringLiteral("available")}));
}

void MapViewTest::reentersRoutingProfileSelection()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(QStringLiteral("truck"), true));
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setApplicationProfiles(&profiles);
    planner.setSelectedApplicationProfile(QStringLiteral("car"));
    QStringList events;
    connect(&planner, &RoutePlanner::selectedApplicationProfileChanged, &planner, [&] {
        events << QStringLiteral("selected:%1:%2").arg(planner.selectedApplicationProfile(), planner.profile());
    });
    connect(&planner, &RoutePlanner::profileChanged, &planner, [&] {
        events << QStringLiteral("profile:%1:%2").arg(planner.selectedApplicationProfile(), planner.profile());
        if (planner.profile() == QStringLiteral("truck"))
            planner.setProfile(QStringLiteral("car"));
    });
    planner.setSelectedApplicationProfile(QStringLiteral("truck"));
    QCOMPARE(events, (QStringList{QStringLiteral("profile:truck:truck"),
                                  QStringLiteral("selected:car:truck"),
                                  QStringLiteral("profile:car:car"),
                                  QStringLiteral("selected:car:car")}));
    QCOMPARE(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString(), QStringLiteral("car"));
}

void MapViewTest::reconcilesTrackRoutingProfileSelection()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("profiles/available"),
                      QStringList{QStringLiteral("car"), QStringLiteral("public_transport")});
    ApplicationProfiles profiles(settings);
    profiles.setActive(QStringLiteral("public_transport"));
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setApplicationProfiles(&profiles);

    auto document = std::make_shared<OsmAnd::GpxDocument>();
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (double longitude : {0.0, 0.01}) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    QVERIFY(planner.followTrack({document}, {}));
    QVERIFY(planner.followingTrack());

    settings.setValue(QStringLiteral("routing/selectedApplicationProfile"), QStringLiteral("public_transport"));
    planner.setSettings(settings);
    QCOMPARE(planner.selectedApplicationProfile(), QStringLiteral("car"));
    QCOMPARE(planner.profile(), QStringLiteral("car"));
    QCOMPARE(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString(), QStringLiteral("car"));

    QStringList events;
    connect(&planner, &RoutePlanner::selectedApplicationProfileChanged, &planner, [&] {
        events << QStringLiteral("selected:%1").arg(planner.profile());
    });
    connect(&planner, &RoutePlanner::applicationProfilesChanged, &planner, [&] {
        events << QStringLiteral("available:%1").arg(planner.profile());
    });
    QVERIFY(profiles.setAvailable(QStringLiteral("car"), false));
    QVERIFY(planner.selectedApplicationProfile().isEmpty());
    QCOMPARE(planner.profile(), QStringLiteral("car"));
    QVERIFY(!settings.contains(QStringLiteral("routing/selectedApplicationProfile")));
    QCOMPARE(events, (QStringList{QStringLiteral("selected:car"), QStringLiteral("available:car")}));
    planner.setSelectedApplicationProfile(QStringLiteral("public_transport"));
    planner.setProfile(QStringLiteral("public_transport"));
    QVERIFY(planner.selectedApplicationProfile().isEmpty());
    QCOMPARE(planner.profile(), QStringLiteral("car"));
    QCOMPARE(events.size(), 2);
    {
        const QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
        settings.setValue(QStringLiteral("routing/gpxRecalculateReverse"), false);
        settings.setValue(QStringLiteral("profiles/available"),
                          QStringList{QStringLiteral("car"), QStringLiteral("public_transport")});
        ApplicationProfiles profiles(settings);
        profiles.setActive(QStringLiteral("public_transport"));
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setApplicationProfiles(&profiles);

        planner.setTrackRecalculateReverse(true);
        bool changedPolicyDuringProfileSignal = false;
        connect(&planner, &RoutePlanner::profileChanged, &planner, [&] {
            if (!changedPolicyDuringProfileSignal && planner.profile() == QStringLiteral("pedestrian")) {
                changedPolicyDuringProfileSignal = true;
                planner.setTrackRecalculateReverse(false);
            }
        });

        auto document = std::make_shared<OsmAnd::GpxDocument>();
        auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
        auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
        for (double longitude : {0.0, 0.01}) {
            auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            point->position = {0, longitude};
            segment->points.append(point);
        }
        track->segments.append(segment);
        document->tracks.append(track);

        QVERIFY(planner.followTrack({document}, {}));
        QVERIFY(changedPolicyDuringProfileSignal);
        QVERIFY(planner.trackSelection().recalculateReverseRoute);

        settings.setValue(QStringLiteral("routing/gpxRecalculateReverse"), false);
        planner.setSettings(settings);
        QVERIFY(planner.trackSelection().recalculateReverseRoute);
    }
}
