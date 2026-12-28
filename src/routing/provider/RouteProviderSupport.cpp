#include <OsmAndCore/QtExtensions.h>
#include "RouteProviderInternal.h"
#include <routeSegmentResult.h>
#include <QCoreApplication>
#include <QGeoCoordinate>

using Gpx = OsmAnd::GpxDocument;
namespace RouteProviderInternal {
// Mirrors RouteCalculationResult.toString, without appending the core's lane debug encoding.
QString instruction(TurnType &turn)
{
    const auto text = [](const char *message) { return QCoreApplication::translate("RouteProvider", message); };
    if (turn.isRoundAbout())
        return text(QT_TR_NOOP("Take exit %1")).arg(turn.getExitOut());
    switch (turn.getValue()) {
    case TurnType::C: return text(QT_TR_NOOP("Go ahead"));
    case TurnType::TSLL: return text(QT_TR_NOOP("Turn slightly left"));
    case TurnType::TL: return text(QT_TR_NOOP("Turn left"));
    case TurnType::TSHL: return text(QT_TR_NOOP("Turn sharply left"));
    case TurnType::TSLR: return text(QT_TR_NOOP("Turn slightly right"));
    case TurnType::TR: return text(QT_TR_NOOP("Turn right"));
    case TurnType::TSHR: return text(QT_TR_NOOP("Turn sharply right"));
    case TurnType::TU:
    case TurnType::TRU: return text(QT_TR_NOOP("Make a U-turn"));
    case TurnType::KL: return text(QT_TR_NOOP("Keep left"));
    case TurnType::KR: return text(QT_TR_NOOP("Keep right"));
    default: return {};
    }
}

QList<RouteProvider::Lane> laneDirections(const std::vector<int> &encoded)
{
    QList<RouteProvider::Lane> lanes;
    for (const int lane : encoded) {
        RouteProvider::Lane directions;
        directions.recommended = lane % 2 == 1;
        const auto appendTurn = [&directions](int turn) {
            directions.turns.append(QString::fromStdString(TurnType::valueOf(turn, false).toXmlString()));
        };
        const auto primary = TurnType::getPrimaryTurn(lane);
        appendTurn(primary ? primary : TurnType::C);
        if (const auto secondary = TurnType::getSecondaryTurn(lane))
            appendTurn(secondary);
        if (const auto tertiary = TurnType::getTertiaryTurn(lane))
            appendTurn(tertiary);
        lanes.append(std::move(directions));
    }
    return lanes;
}

QList<QPointF> gpxPoints(const QList<OsmAnd::Ref<Gpx::WptPt>> &source, QList<qsizetype> *indices,
                         const RouteProvider::WorkerProgress &progress)
{
    QList<QPointF> result;
    for (const auto &point : source) {
        if (progress && progress->cancelled)
            return {};
        if (!point) {
            if (indices)
                indices->append(-1);
            continue;
        }
        const auto &position = point->position;
        const QPointF coordinate(position.longitude, position.latitude);
        const bool valid = QGeoCoordinate(coordinate.y(), coordinate.x()).isValid();
        if (valid && (result.isEmpty() || result.constLast() != coordinate))
            result.append(coordinate);
        if (indices)
            indices->append(valid ? result.size() - 1 : -1);
    }
    return result;
}

}
