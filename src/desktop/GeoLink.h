#pragma once

#include <QGeoCoordinate>
#include <QList>
#include <QPair>
#include <QString>
#include <QVariantMap>

#include <optional>

class QUrl;

// The point and address forms handled by Android's GeoIntentActivity.
struct GeoLink {
    QGeoCoordinate position;
    QString label;
    QString query;
    int zoom = 0;

    static std::optional<GeoLink> parse(const QString &uri);
    QVariantMap toTarget() const;
};

struct NavigationLink {
    QGeoCoordinate start;
    QGeoCoordinate end;
    QList<QGeoCoordinate> stops;
    QString profile;
    QList<QPair<QString, QString>> parameters;

    static bool matches(const QUrl &url);
    static std::optional<NavigationLink> parse(const QUrl &url);
};
