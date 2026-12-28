#include "map/MapView.h"
#include "location/MapLocation.h"

bool MapViewPrivate::RulerDisplay::operator==(const RulerDisplay &other) const
{
    return start == other.start && end == other.end && meters == other.meters && night == other.night;
}

void MapView::setDistanceByTap(bool enabled)
{
    if (!m_tapRuler.setEnabled(enabled))
        return;
    if (!enabled)
        clearRuler();
    emit distanceByTapSettingsChanged();
}

void MapView::setDistanceByTapLarge(bool large)
{
    if (!m_tapRuler.setLarge(large))
        return;
    emit distanceByTapSettingsChanged();
}

void MapView::measureTap(const QPointF &position)
{
    if (!m_tapRuler.enabled() || !m_mapAvailable)
        return;
    clearRuler();
    if (!m_location || !m_location->coordinate().isValid())
        return;
    startRulerInput(Input{Input::MeasureTap, position});
}

void MapView::measureTwoFingerTap(const QPointF &first, const QPointF &second)
{
    const auto action = m_tapRuler.twoFingerTap(m_mapAvailable);
    if (action == MapTapRuler::TapAction::Ignore)
        return;
    if (action == MapTapRuler::TapAction::ZoomOut) {
        zoomAt({width() / 2, height() / 2}, -1);
        return;
    }
    clearRuler();
    Input input{Input::MeasureTwoFingerTap, first};
    input.secondPosition = second;
    startRulerInput(input);
}

void MapView::startRulerInput(const Input &input)
{
    m_inputs.append(input);
    m_tapRuler.begin();
    update();
}

void MapView::clearRuler()
{
    if (!m_tapRuler.active())
        return;
    m_tapRuler.clear();
    m_inputs.removeIf([](const Input &input) {
        return input.type == Input::MeasureTap || input.type == Input::MeasureTwoFingerTap;
    });
    update();
}

void MapView::reportRuler(unsigned revision, const MapViewPrivate::RulerDisplay &display)
{
    m_tapRuler.publish(revision, display);
}
