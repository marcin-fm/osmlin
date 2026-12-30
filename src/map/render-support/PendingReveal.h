#pragma once

#include "MapRenderInput.h"

#include <QList>
#include <algorithm>
#include <optional>

// Renderer-owned state. A prior frame's reveal is handled before this frame's inputs.
class PendingReveal {
public:
    void beginFrame(const QList<MapRenderInput> &inputs)
    {
        const bool supersedes = std::any_of(inputs.cbegin(), inputs.cend(), [](const auto &input) {
            return input.type == MapRenderInput::Begin || input.type == MapRenderInput::Move
                || input.type == MapRenderInput::Zoom || input.type == MapRenderInput::DoubleTapZoom
                || input.type == MapRenderInput::ShowPlace
                || input.type == MapRenderInput::HidePlace || input.type == MapRenderInput::RevealPlace
                || input.type == MapRenderInput::ShowManeuver
                || input.type == MapRenderInput::ShowSelectionPin;
        });
        if (supersedes)
            m_pending.reset();
    }

    const MapRenderInput *pending() const { return m_pending ? &*m_pending : nullptr; }
    void finishConsumption() { m_pending.reset(); }

    // Called at the corresponding original switch position. True requests a frame.
    bool ordered(const MapRenderInput &input)
    {
        switch (input.type) {
        case MapRenderInput::Begin:
        case MapRenderInput::Move:
        case MapRenderInput::Zoom:
        case MapRenderInput::DoubleTapZoom:
        case MapRenderInput::ShowManeuver:
        case MapRenderInput::ShowPlace:
        case MapRenderInput::ShowSelectionPin:
        case MapRenderInput::HidePlace:
            m_pending.reset();
            break;
        case MapRenderInput::RevealPlace:
            if (input.safeRect.isEmpty())
                m_pending.reset();
            else {
                m_pending = input;
                return true;
            }
            break;
        default:
            break;
        }
        return false;
    }

private:
    std::optional<MapRenderInput> m_pending;
};
