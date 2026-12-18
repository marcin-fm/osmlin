#include "map/MapView.h"

bool MapViewPrivate::RulerDisplay::operator==(const RulerDisplay &other) const
{
    return start == other.start && end == other.end && meters == other.meters && night == other.night;
}

void MapView::setDistanceByTap(bool enabled)
{
    if (m_distanceByTap == enabled)
        return;
    m_distanceByTap = enabled;
    if (!enabled)
        clearRuler();
    emit distanceByTapSettingsChanged();
}

void MapView::setDistanceByTapLarge(bool large)
{
    if (m_distanceByTapLarge == large)
        return;
    m_distanceByTapLarge = large;
    emit distanceByTapSettingsChanged();
}

void MapView::measureTap(const QPointF &position)
{
    if (!m_distanceByTap || !m_mapAvailable)
        return;
    clearRuler();
    if (!m_location || !m_location->coordinate().isValid())
        return;
    startRulerInput(Input{Input::MeasureTap, position});
}

void MapView::measureTwoFingerTap(const QPointF &first, const QPointF &second)
{
    if (!m_mapAvailable)
        return;
    if (!m_distanceByTap) {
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
    m_rulerRequested = true;
    m_rulerTimer.start();
    update();
}

void MapView::clearRuler()
{
    if (!m_rulerRequested)
        return;
    m_rulerRequested = false;
    m_rulerTimer.stop();
    ++m_rulerRevision;
    m_inputs.removeIf([](const Input &input) {
        return input.type == Input::MeasureTap || input.type == Input::MeasureTwoFingerTap;
    });
    reportRuler({});
    update();
}

void MapView::reportRuler(const MapViewPrivate::RulerDisplay &display)
{
    if (m_rulerDisplay == display)
        return;
    m_rulerDisplay = display;
    emit rulerChanged();
}
