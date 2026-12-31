#pragma once

#include "StorageRecoveryCandidate.h"

// In-memory review state only. It neither grants filesystem access nor commits
// settings; the eventual transaction must independently revalidate selections.
class StorageRecoveryReview
{
public:
    enum class Location { Data, Media };

    void select(Location location, const StorageRecoverySelection &selection)
    {
        invalidate();
        (location == Location::Data ? m_data : m_media) = selection;
    }

    void cancel()
    {
        m_data = {};
        m_media = {};
        invalidate();
    }

    bool confirm(Location location, const StorageRecoverySelection &current)
    {
        const auto &selected = location == Location::Data ? m_data : m_media;
        if (!recoverySelectionUnchanged(selected, current)) {
            invalidate();
            return false;
        }
        m_reviewed = false;
        (location == Location::Data ? m_dataConfirmed : m_mediaConfirmed) = true;
        return true;
    }

    bool review(const StorageRecoverySelection &data, const StorageRecoverySelection &media)
    {
        if (!m_dataConfirmed || !m_mediaConfirmed
            || !recoverySelectionUnchanged(m_data, data)
            || !recoverySelectionUnchanged(m_media, media)
            || recoveryPathsOverlap(data.candidate.path, media.candidate.path)) {
            invalidate();
            return false;
        }
        m_reviewed = true;
        return true;
    }

    bool reviewed() const { return m_reviewed; }

private:
    void invalidate() { m_dataConfirmed = m_mediaConfirmed = m_reviewed = false; }
    StorageRecoverySelection m_data;
    StorageRecoverySelection m_media;
    bool m_dataConfirmed = false;
    bool m_mediaConfirmed = false;
    bool m_reviewed = false;
};
