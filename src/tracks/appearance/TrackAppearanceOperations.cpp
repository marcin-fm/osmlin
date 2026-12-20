#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"
#include "TrackAppearancePolicy.h"
#include "TrackPaletteFiles.h"

#include <QDir>
#include <QSet>

#include <utility>

QVariantMap Tracks::appearance(int row) const
{
    if (row < 0 || row >= rowCount())
        return {};
    auto appearance = m_tracks.at(row).appearance;
    if (appearance.contains(QStringLiteral("coloring")))
        appearance.remove(QStringLiteral("unsupportedColoring"));
    return appearance;
}

QVariantList Tracks::gradientPalettes(const QString &coloring) const
{
    QVariantList result{QVariantMap{{"name", tr("Default")}, {"value", QString()}}};
    const auto directory = QDir(m_directory).filePath(QStringLiteral("../color-palette"));
    for (const auto &key : TrackPaletteFiles::names(directory, coloring))
        result.append(QVariantMap{{"name", key}, {"value", key}});
    return result;
}

bool Tracks::isValidWidth(const QString &width)
{
    return TrackAppearancePolicy::validWidth(width);
}

bool Tracks::setAppearance(int row, const QString &color, const QString &width)
{
    return setGradientAppearance(row, color, width, {});
}

bool Tracks::setAppearanceForIdentity(const QString &identity, const QVariantMap &changes)
{
    const int row = rowForIdentity(identity);
    if (row < 0 || rowForFile(m_tracks.at(row).file) != row) {
        setError(tr("The selected track no longer exists."));
        return false;
    }
    return setBatchAppearance({m_tracks.at(row).file}, changes);
}

bool Tracks::setBatchAppearance(const QStringList &files, const QVariantMap &changes)
{
    const auto validation = TrackAppearancePolicy::validateBatch(changes);
    if (validation.error != TrackAppearancePolicy::BatchError::None) {
        setError(validation.error == TrackAppearancePolicy::BatchError::Interval
                     ? tr("Choose a valid track interval.")
                     : tr("Choose a supported track appearance."));
        return false;
    }
    QSet<int> rows;
    for (const auto &file : files) {
        const int row = rowForFile(file);
        if (row < 0) {
            setError(tr("A selected track no longer exists."));
            return false;
        }
        rows.insert(row);
    }
    auto appearanceChanges = changes;
    appearanceChanges.remove(QStringLiteral("split"));
    struct Snapshot {
        int row;
        QVariantMap appearance;
        QVariantMap split;
    };
    QList<Snapshot> previous;
    bool visible = false;
    for (const int row : rows) {
        auto &track = m_tracks[row];
        previous.append(Snapshot{row, track.appearance, track.splitOverride});
        track.appearance.insert(appearanceChanges);
        if (!validation.split.isEmpty())
            track.splitOverride = validation.split;
        visible |= track.shown && track.appearance != previous.constLast().appearance;
    }
    saveSettings();
    if (!m_error.isEmpty()) {
        for (const auto &saved : std::as_const(previous)) {
            m_tracks[saved.row].appearance = saved.appearance;
            m_tracks[saved.row].splitOverride = saved.split;
        }
        return false;
    }
    if (visible)
        emit visibilityChanged();
    for (const auto &saved : std::as_const(previous)) {
        const auto &track = m_tracks.at(saved.row);
        if (track.appearance != saved.appearance || track.splitOverride != saved.split) {
            emit backupSettingsChanged();
            break;
        }
    }
    return true;
}

bool Tracks::setGradientAppearance(int row, const QString &color, const QString &width, const QString &coloring)
{
    if (row < 0 || row >= rowCount())
        return false;
    if (!TrackAppearancePolicy::validColor(color)) {
        setError(tr("Choose a supported track color."));
        return false;
    }
    if (!isValidWidth(width)) {
        setError(tr("Choose a supported track width."));
        return false;
    }
    if (!TrackAppearancePolicy::gradientColoring(coloring)) {
        setError(tr("Choose a supported track coloring."));
        return false;
    }

    auto &track = m_tracks[row];
    const auto previous = track.appearance;
    track.appearance.insert(QStringLiteral("color"), color);
    track.appearance.insert(QStringLiteral("width"), width);
    track.appearance.insert(QStringLiteral("coloring"), coloring);
    saveSettings();
    if (!m_error.isEmpty()) {
        track.appearance = previous;
        return false;
    }
    if (track.shown)
        emit visibilityChanged();
    if (track.appearance != previous)
        emit backupSettingsChanged();
    return true;
}
