#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "MeasurementSegmentTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "routing/measurement/MeasureRoute.h"
#include "routing/RouteGeometry.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtMath>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>
#include <routePlannerFrontEnd.h>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void MeasurementSegmentTest::tracksSavedRevisionAcrossUndoBranch()
{
    MeasureRoute branched;
    QVERIFY(branched.append({20, 50}));
    QVERIFY(branched.append({21, 50}));
    QVERIFY(branched.append({22, 50}));
    branched.markSaved();
    QVERIFY(!branched.modified());
    QVERIFY(branched.undo());
    QVERIFY(branched.undo());
    QVERIFY(branched.modified());
    QVERIFY(branched.redo());
    QVERIFY(branched.modified());
    QVERIFY(branched.redo());
    QVERIFY(!branched.modified());
    QVERIFY(branched.undo());
    QVERIFY(branched.undo());
    QVERIFY(branched.append({23, 50}));
    QVERIFY(branched.append({24, 50}));
    QVERIFY(branched.modified());
    QVERIFY(!branched.canRedo());
    QVERIFY(branched.undo());
    QVERIFY(branched.undo());
    QVERIFY(branched.modified());
    QVERIFY(branched.redo());
    QVERIFY(branched.redo());
    QVERIFY(branched.modified());
    branched.markSaved();
    QVERIFY(!branched.modified());
    QVERIFY(branched.undo());
    QVERIFY(branched.modified());
    QVERIFY(branched.redo());
    QVERIFY(!branched.modified());
}

void MapViewTest::editsMeasuredRoute()
{
    MeasureRoute route;
    const QPointF a(24, 57);
    const QPointF b(25, 57);
    const QPointF middle(24.5, 57);
    QVERIFY(!route.append({200, 57}));
    QVERIFY(!route.addBefore(0, a));
    QVERIFY(!route.canUndo());
    QVERIFY(route.append(a));
    // Programmatic editing still accepts coincident points.
    QVERIFY(route.append(a));
    QVERIFY(route.undo());
    QVERIFY(route.append(b));
    QVERIFY(route.distanceMeters() > 60000 && route.distanceMeters() < 61000);
    QVERIFY(route.addBefore(1, middle));
    QCOMPARE(route.selectedIndex(), 1);
    QVERIFY(route.movePoint(1, {24.5, 58}));
    QVERIFY(route.distanceMeters() > 200000);
    QVERIFY(route.undo());
    QCOMPARE(route.points().at(1).toPointF(), middle);
    QVERIFY(route.redo());
    QCOMPARE(route.points().at(1).toPointF(), QPointF(24.5, 58));
    QVERIFY(route.reverse());
    QCOMPARE(route.points().first().toPointF(), b);
    QVERIFY(route.removePoint(1));
    QVERIFY(route.addAfter(1, middle));
    QCOMPARE(route.points().last().toPointF(), middle);
    QVERIFY(route.clear());
    QVERIFY(route.undo());
    QCOMPARE(route.points().size(), 3);
    QVERIFY(route.append(b));
    QVERIFY(!route.canRedo());
    route.reset();
    QCOMPARE(route.selectedIndex(), -1);
    QVERIFY(route.points().isEmpty());
    QVERIFY(!route.canUndo() && !route.canRedo());
    QVERIFY(!route.setRoutingProfile(QStringLiteral("public_transport"), MeasureRoute::EntireRoute));
    QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::BeforePoint));
    QVERIFY(route.append(a));
    QVERIFY(route.append(middle));
    QVERIFY(route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    QVERIFY(!route.hasRoutedLegs());
    QVERIFY(route.append(b));
    QVERIFY(route.hasRoutedLegs());
    QVERIFY(!route.routingError().isEmpty());
    QVERIFY(!route.toGpx());
    route.setSelectedIndex(1);
    QVERIFY(route.setRoutingProfile({}, MeasureRoute::AfterPoint));
    QVERIFY(!route.hasRoutedLegs());
    QVERIFY(route.routingError().isEmpty());
    QVERIFY(route.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::BeforePoint));
    QVERIFY(route.hasRoutedLegs());
    QVERIFY(route.undo());
    QVERIFY(!route.hasRoutedLegs());
    QVERIFY(route.redo());
    QVERIFY(route.hasRoutedLegs());
}

void MapViewTest::preservesMeasurementProfilesWhenReversing()
{
    const QPointF a(24, 57);
    const QPointF b(25, 57);
    const QPointF middle(24.5, 57);

    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        const auto customCar = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Custom car"));
        QVERIFY(!customCar.isEmpty());
        MeasureRoute reversed;
        reversed.setApplicationProfiles(&profiles);
        QVERIFY(reversed.setRoutingProfile(customCar, MeasureRoute::NewPoints));
        QVERIFY(reversed.append(a));
        QVERIFY(reversed.append(middle));
        QVERIFY(reversed.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::NewPoints));
        QVERIFY(reversed.reverse());
        QCOMPARE(reversed.routingProfile(), customCar);
        QVERIFY(reversed.undo());
        QCOMPARE(reversed.routingProfile(), QStringLiteral("bicycle"));
        QVERIFY(reversed.redo());
        QCOMPARE(reversed.routingProfile(), customCar);

        MeasureRoute reversedGap;
        for (int i = 0; i < 6; ++i)
            QVERIFY(reversedGap.append({24 + i * .01, 57}));
        QVERIFY(reversedGap.editPoint(2, MeasureRoute::SplitAfter));
        QVERIFY(reversedGap.removePoint(2));
        QVERIFY(reversedGap.removePoint(1));
        QVERIFY(reversedGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
        QVERIFY(reversedGap.reverse());
        QCOMPARE(reversedGap.routingProfile(), QString());
        QVERIFY(reversedGap.append(b));
        QCOMPARE(reversedGap.paths().size(), 3);
        QVERIFY(!reversedGap.hasRoutedLegs());
    }
    // Appending after reversal uses the original first point's profile.
    for (const auto &firstProfile : {QString(), QStringLiteral("car")}) {
        const auto otherProfile = firstProfile.isEmpty() ? QStringLiteral("car") : QString();
        MeasureRoute reversedAppend;
        if (!firstProfile.isEmpty())
            QVERIFY(reversedAppend.setRoutingProfile(firstProfile, MeasureRoute::NewPoints));
        QVERIFY(reversedAppend.append(a));
        QVERIFY(reversedAppend.append(middle));
        QVERIFY(reversedAppend.setRoutingProfile(otherProfile, MeasureRoute::NewPoints));
        QVERIFY(reversedAppend.append(b));
        QVERIFY(reversedAppend.reverse());
        QCOMPARE(reversedAppend.routingProfile(), firstProfile);
        QVERIFY(reversedAppend.undo());
        QCOMPARE(reversedAppend.routingProfile(), otherProfile);
        QVERIFY(reversedAppend.redo());
        QCOMPARE(reversedAppend.routingProfile(), firstProfile);
        QVERIFY(reversedAppend.append({23.5, 57}));
        reversedAppend.setSelectedIndex(2);
        QVERIFY(!reversedAppend.setRoutingProfile(firstProfile, MeasureRoute::OutgoingLeg));
        QVERIFY(reversedAppend.setRoutingProfile(otherProfile, MeasureRoute::OutgoingLeg));
    }
}

void MeasurementSegmentTest::restoresUnknownModeWhenUndoingReversal()
{
    const QPointF a(24, 57);
    const QPointF middle(24.5, 57);
    // Unknown imported route modes fall back after reversal, while undo
    // restores the imported editing mode.
    OsmAnd::GpxDocument unknownDocument;
    auto unknownRoute = std::make_shared<OsmAnd::GpxDocument::Route>();
    for (const auto &location : {a, middle}) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {location.y(), location.x()};
        auto profile = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
        profile->name = QStringLiteral("profile");
        profile->value = QStringLiteral("missing_custom_profile");
        point->addExtension(profile);
        unknownRoute->points.append(point);
    }
    unknownDocument.routes.append(unknownRoute);
    MeasureRoute reversedUnknown;
    QVERIFY(reversedUnknown.load(unknownDocument, -1, 0));
    QCOMPARE(reversedUnknown.routingProfile(), QStringLiteral("missing_custom_profile"));
    QVERIFY(reversedUnknown.reverse());
    QCOMPARE(reversedUnknown.routingProfile(), QString());
    QVERIFY(reversedUnknown.undo());
    QCOMPARE(reversedUnknown.routingProfile(), QStringLiteral("missing_custom_profile"));
    QVERIFY(reversedUnknown.redo());
    QCOMPARE(reversedUnknown.routingProfile(), QString());
}
