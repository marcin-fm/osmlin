#include "tracks/AndroidTrackFilters.h"
#include "tracks/TrackFilters.h"
#include <QCoreApplication>
#include <QJsonObject>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QJsonArray input{QJsonObject{{"filterType", "DATE_CREATION"},
        {"valueFrom", qint64(1388586638305)}, {"valueTo", qint64(1420036231189)}}};
    const auto criteria = AndroidTrackFilters::decode(input);
    if (!criteria || AndroidTrackFilters::encode(*criteria) != input) return 1;
    TrackFilters::Track track;
    track.hasCreationTime = true;
    track.creationTime = 1388586638304;
    if (TrackFilters::matches(*criteria, track)) return 2;
    ++track.creationTime;
    if (!TrackFilters::matches(*criteria, track)) return 3;
    track.creationTime = 1420036231189;
    if (!TrackFilters::matches(*criteria, track)) return 4;
    ++track.creationTime;
    if (TrackFilters::matches(*criteria, track)) return 5;
    if (TrackFilters::normalize({{"fromMillis", 1.5}})) return 6;
    if (TrackFilters::normalize({{"fromMillis", 2}, {"toMillis", 1}})) return 7;
    return 0;
}
