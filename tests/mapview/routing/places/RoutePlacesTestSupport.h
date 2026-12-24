#pragma once

#include <OsmAndCore/QtExtensions.h>

#include "places/Favorites.h"
#include "routing/places/RoutePlaces.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProximity.h"
#include "settings/ApplicationProfiles.h"

#include <OsmAndCore/GpxDocument.h>
#include <QPointF>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVariant>
#include <QtTest>

#include <initializer_list>
#include <memory>

namespace RoutePlacesTestSupport {

inline void appendEquatorialTrack(const std::shared_ptr<OsmAnd::GpxDocument::Track> &track,
                           const std::shared_ptr<OsmAnd::GpxDocument::TrkSegment> &segment,
                           std::initializer_list<double> longitudes)
{
    for (double longitude : longitudes) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
}

inline void verifyDismissalSurvivesUnchangedVisibility(RoutePlaces &places, void (RoutePlaces::*setVisibility)(bool),
                                                const QString &title)
{
    places.dismiss(0);
    QVERIFY(places.places().isEmpty());
    QSignalSpy options(&places, &RoutePlaces::optionsChanged);
    (places.*setVisibility)(true);
    QVERIFY(places.places().isEmpty());
    QCOMPARE(options.size(), 0);
    (places.*setVisibility)(false);
    (places.*setVisibility)(true);
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(), title);
}

struct RoutePlacesFixture
{
    explicit RoutePlacesFixture(QTemporaryDir &directory, const QString &profile = {})
        : settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat)
        , favorites(directory.filePath(QStringLiteral("favorites.gpx")))
        , profiles(settings)
        , places(settings, profiles, favorites)
    {
        planner.setSettings(settings);
        if (!profile.isEmpty())
            planner.setProfile(profile);
        places.setPlanner(&planner);
    }

    void setEquatorialTrack(std::initializer_list<double> longitudes)
    {
        appendEquatorialTrack(track, segment, longitudes);
        document->tracks.append(track);
    }

    void addRestAndFarWaypoints()
    {
        for (const auto &value : QList<QPair<QString, QPointF>>{
                 {QStringLiteral("Rest"), {0.005, 0.0001}},
                 {QStringLiteral("Far"), {0.005, 0.1}}}) {
            auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            point->name = value.first;
            point->position = {value.second.y(), value.second.x()};
            document->points.append(point);
        }
    }

    bool setCafeAndRestRoute()
    {
        places.setShowFavorites(true);
        if (!favorites.add(QStringLiteral("Cafe"), {}, {0.005, -0.0001}))
            return false;
        setEquatorialTrack({0.0, 0.01, 0.02});
        auto waypoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        waypoint->name = QStringLiteral("Rest");
        waypoint->position = {0.001, 0.005};
        document->points.append(waypoint);
        return true;
    }

    QSettings settings;
    Favorites favorites;
    ApplicationProfiles profiles;
    RoutePlaces places;
    RoutePlanner planner;
    std::shared_ptr<OsmAnd::GpxDocument> document = std::make_shared<OsmAnd::GpxDocument>();
    std::shared_ptr<OsmAnd::GpxDocument::Track> track = std::make_shared<OsmAnd::GpxDocument::Track>();
    std::shared_ptr<OsmAnd::GpxDocument::TrkSegment> segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
};

} // namespace RoutePlacesTestSupport
