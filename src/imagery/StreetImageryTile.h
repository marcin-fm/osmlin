#pragma once

#include <QDateTime>
#include <QGeoCoordinate>
#include <QList>
#include <QString>

#include <optional>

namespace StreetImagery {

struct Picture
{
    QString id;
    QGeoCoordinate coordinate;
    QDateTime capturedAt;
    QDate capturedOn;
    std::optional<double> heading;
    QString sequenceId;
    QString accountId;
    bool panorama = false;
};

struct Sequence
{
    QList<QGeoCoordinate> path;
    QDate capturedOn;
    QString accountId;
    QDateTime capturedAt;
    std::optional<bool> panorama;
};

struct Tile
{
    QList<Picture> pictures;
    QList<Sequence> sequences;
};

inline constexpr int MaxTileBytes = 2 * 1024 * 1024;

}
