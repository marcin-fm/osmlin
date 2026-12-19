#pragma once

#include <QList>
#include <QRectF>
#include <QString>

#include <atomic>
#include <memory>

namespace OsmAnd {
class IQueryController;
class IWebClient;
class WeatherTileResourcesManager;
}

class WeatherForecastStorage final
{
public:
    struct Forecast {
        std::shared_ptr<OsmAnd::WeatherTileResourcesManager> resources;
        QString path;
        QList<qint64> times;
        bool ecmwf = false;
        int requestedTimes = 0;
    };

    static Forecast load(const QString &path, bool ecmwf,
                         const std::shared_ptr<const OsmAnd::IWebClient> &importWebClient = {});
    static std::shared_ptr<const OsmAnd::IWebClient> createWebClient();
    static Forecast fetch(const QList<QRectF> &bounds, bool ecmwf, const QString &directory,
                         const std::shared_ptr<const OsmAnd::IWebClient> &webClient,
                          const std::shared_ptr<std::atomic_bool> &canceled, qint64 startedAt);
    static bool retainFutureFrames(const QString &destination, const QString &previous,
                                   bool ecmwf, qint64 now);
};
