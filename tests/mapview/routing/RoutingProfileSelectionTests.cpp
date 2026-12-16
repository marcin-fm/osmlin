#include "MapViewTest.h"
#include "routing/RoutePlanner.h"
#include "settings/ApplicationProfiles.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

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
