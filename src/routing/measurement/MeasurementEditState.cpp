#include <OsmAndCore/QtExtensions.h>

#include "MeasurementEditState.h"

#include <QGeoCoordinate>
#include <algorithm>
#include <utility>

namespace {
QGeoCoordinate coordinate(const QPointF &point)
{
    return QGeoCoordinate(point.y(), point.x());
}
}

void MeasurementEditState::snapshot()
{
    undoStates.append(state);
    state.serial = ++nextSerial;
    redoStates.clear();
}

void MeasurementEditState::installEdit(State next)
{
    next.matchedSegments.clear();
    next.savedSegments.clear();
    QList<QPair<qsizetype, qsizetype>> oldRanges;
    for (qsizetype first = 0; first < state.points.size();) {
        qsizetype end = first + 1;
        while (end < state.points.size() && !state.points.at(end).startsSegment)
            ++end;
        oldRanges.append({first, end});
        first = end;
    }
    const auto storedSegments = qMax(state.savedSegments.size(), state.matchedSegments.size());
    for (qsizetype first = 0; first < next.points.size();) {
        qsizetype end = first + 1;
        while (end < next.points.size() && !next.points.at(end).startsSegment)
            ++end;
        std::shared_ptr<const SavedSegment> retained;
        RouteProvider::Route retainedMatch;
        for (qsizetype segment = 0; segment < oldRanges.size() && segment < storedSegments; ++segment) {
            const auto [oldFirst, oldEnd] = oldRanges.at(segment);
            const auto saved = state.savedSegments.value(segment);
            const auto *matched = segment < state.matchedSegments.size()
                    && state.matchedSegments.at(segment).geometry
                ? &state.matchedSegments.at(segment) : nullptr;
            if ((!saved && !matched) || oldEnd - oldFirst != end - first)
                continue;
            bool same = true;
            for (qsizetype i = 0; i < end - first; ++i) {
                const auto &a = state.points.at(oldFirst + i);
                const auto &b = next.points.at(first + i);
                if (a.location != b.location || a.profile != b.profile || a.source != b.source) {
                    same = false;
                    break;
                }
            }
            if (same) {
                retained = saved;
                if (matched)
                    retainedMatch = *matched;
                break;
            }
        }
        next.savedSegments.append(retained);
        next.matchedSegments.append(std::move(retainedMatch));
        first = end;
    }
    next.serial = ++nextSerial;
    undoStates.append(std::move(state));
    state = std::move(next);
    redoStates.clear();
}

void MeasurementEditState::installLoaded(State next)
{
    state = std::move(next);
    state.serial = ++nextSerial;
    savedSerial = state.serial;
    undoStates.clear();
    redoStates.clear();
}

void MeasurementEditState::installRecalculated(const QList<qsizetype> &segments)
{
    snapshot();
    for (const auto segment : segments) {
        if (segment < state.savedSegments.size())
            state.savedSegments[segment].reset();
        if (segment < state.matchedSegments.size())
            state.matchedSegments[segment] = {};
    }
}

void MeasurementEditState::installApproximation(QList<RouteProvider::Route> &preview, const QString &profile)
{
    snapshot();
    state.matchedSegments.resize(preview.size());
    qsizetype segment = 0;
    for (qsizetype first = 0; first < state.points.size(); ++segment) {
        qsizetype end = first + 1;
        while (end < state.points.size() && !state.points.at(end).startsSegment)
            ++end;
        if (preview.at(segment).geometry) {
            state.matchedSegments[segment] = std::move(preview[segment]);
            if (segment < state.savedSegments.size())
                state.savedSegments[segment].reset();
            for (qsizetype i = first; i < end; ++i)
                state.points[i].profile = profile;
        }
        first = end;
    }
    state.profile = profile;
}

void MeasurementEditState::undo()
{
    redoStates.append(std::move(state));
    state = undoStates.takeLast();
}

void MeasurementEditState::redo()
{
    undoStates.append(std::move(state));
    state = redoStates.takeLast();
}

void MeasurementEditState::reset()
{
    state = {};
    nextSerial = 0;
    savedSerial = 0;
    source.reset();
    sourceName.clear();
    undoStates.clear();
    redoStates.clear();
}


bool MeasurementEditState::select(int index)
{
    if ((index != -1 && !contains(index)) || index == state.selected)
        return false;
    state.selected = index;
    return true;
}

bool MeasurementEditState::contains(int index) const
{
    return index >= 0 && index < state.points.size();
}

bool MeasurementEditState::insert(int index, const QPointF &point, bool afterSelectedPoint, const Commit &commit)
{
    if (!coordinate(point).isValid())
        return false;
    State next = state;
    const bool appending = index == next.points.size();
    const bool newSegment = appending && (next.startingSegment || next.trailingGap);
    const bool followsGap = index > 0 && index < next.points.size() && next.points.at(index).startsSegment;
    QString profile = next.profile;
    if (followsGap && index > 1)
        profile = next.points.at(index - 2).profile;
    else if (index > 0 && (!appending || (afterSelectedPoint && !newSegment)))
        profile = next.points.at(index - 1).profile;
    if (followsGap && index > 1)
        next.points[index - 1].profile = profile;
    if (index > 0 && appending && !newSegment)
        next.points.last().profile = profile;
    next.points.insert(index, Point{point, index == 0 || newSegment, {}, profile});
    if (index == 0 && next.points.size() > 1)
        next.points[1].startsSegment = false;
    next.selected = index;
    if (appending) {
        next.startingSegment = false;
        next.trailingGap = false;
    }
    commit(std::move(next));
    return true;
}

bool MeasurementEditState::append(const QPointF &point, const Commit &commit)
{
    return insert(state.points.size(), point, false, commit);
}

bool MeasurementEditState::addBefore(int index, const QPointF &point, const Commit &commit)
{
    if (!contains(index) || !coordinate(point).isValid())
        return false;
    State next = state;
    const bool startsSegment = next.points.at(index).startsSegment;
    next.points[index].startsSegment = false;
    // Android ADD_BEFORE inherits the selected following point's profile,
    // rather than the profile of the leg preceding that point.
    const bool followingIsGap = index + 1 < next.points.size()
        ? next.points.at(index + 1).startsSegment : next.trailingGap;
    const auto profile = followingIsGap ? QString() : next.points.at(index).profile;
    next.points.insert(index, Point{point, startsSegment, {}, profile});
    next.selected = index;
    commit(std::move(next));
    return true;
}

bool MeasurementEditState::addAfter(int index, const QPointF &point, const Commit &commit)
{
    return contains(index) && insert(index + 1, point, true, commit);
}

bool MeasurementEditState::movePoint(int index, const QPointF &point, const Commit &commit)
{
    if (!contains(index) || !coordinate(point).isValid() || state.points.at(index).location == point)
        return false;
    State next = state;
    next.points[index].location = point;
    next.selected = index;
    commit(std::move(next));
    return true;
}

bool MeasurementEditState::canReorderPoint(int from, int to) const
{
    return contains(from) && contains(to) && from != to;
}

bool MeasurementEditState::reorderPoint(int from, int to, const Commit &commit)
{
    if (!canReorderPoint(from, to))
        return false;
    State next = state;
    QList<bool> gapAfter;
    gapAfter.reserve(next.points.size());
    for (int i = 0; i < next.points.size(); ++i)
        gapAfter.append(i + 1 < next.points.size() ? next.points.at(i + 1).startsSegment
                                                   : next.trailingGap || next.startingSegment);
    next.points.move(from, to);
    gapAfter.move(from, to);
    for (int i = 0; i < next.points.size(); ++i)
        next.points[i].startsSegment = i == 0 || gapAfter.at(i - 1);
    next.trailingGap = gapAfter.last();
    next.startingSegment = false;
    next.selected = to;
    commit(std::move(next));
    return true;
}

bool MeasurementEditState::removePoint(int index, const Commit &commit)
{
    if (!contains(index))
        return false;
    State next = state;
    const bool startsSegment = next.points.at(index).startsSegment;
    const bool removedLast = index == next.points.size() - 1;
    const bool precedingGap = removedLast && startsSegment;
    next.points.removeAt(index);
    if (next.points.isEmpty())
        next.trailingGap = false;
    else if (removedLast)
        next.trailingGap = next.trailingGap || precedingGap;
    if (next.points.size() < 2)
        next.startingSegment = false;
    if (startsSegment && index < next.points.size())
        next.points[index].startsSegment = true;
    if (next.selected == index)
        next.selected = std::min<qsizetype>(index, next.points.size() - 1);
    else if (next.selected > index)
        --next.selected;
    commit(std::move(next));
    return true;
}

bool MeasurementEditState::startsSegment(int index) const
{
    return contains(index) && state.points.at(index).startsSegment;
}

int MeasurementEditState::adjacentBoundary(int index) const
{
    if (index > 0 && startsSegment(index))
        return index;
    return startsSegment(index + 1) ? index + 1 : -1;
}

bool MeasurementEditState::hasLegAt(int index, bool incoming) const
{
    if (!contains(index))
        return false;
    const int start = incoming ? index - 1 : index;
    return contains(start) && contains(start + 1) && !startsSegment(start + 1);
}

bool MeasurementEditState::canEditPoint(int index, PointOperation operation) const
{
    if (!contains(index))
        return false;
    switch (operation) {
    case PointOperation::TrimBefore:
        return hasLegAt(index, true);
    case PointOperation::TrimAfter:
        return hasLegAt(index, false);
    case PointOperation::SplitBefore:
        return hasLegAt(index, true) && hasLegAt(index - 1, true) && hasLegAt(index, false);
    case PointOperation::SplitAfter:
        return hasLegAt(index, true) && hasLegAt(index, false) && hasLegAt(index + 1, false);
    case PointOperation::JoinSegments:
        return adjacentBoundary(index) >= 0;
    case PointOperation::NewSegment:
        return index > 0 && index == state.points.size() - 1 && !state.startingSegment;
    }
    return false;
}

bool MeasurementEditState::editPoint(int index, PointOperation operation, const Commit &commit)
{
    if (!canEditPoint(index, operation))
        return false;

    State next = state;
    switch (operation) {
    case PointOperation::TrimBefore:
        next.points.remove(0, index);
        next.points.first().startsSegment = true;
        break;
    case PointOperation::TrimAfter:
        if (index + 1 < next.points.size())
            next.trailingGap = false;
        next.points.resize(index + 1);
        break;
    case PointOperation::SplitBefore:
        next.points[index].startsSegment = true;
        break;
    case PointOperation::SplitAfter:
        next.points[index + 1].startsSegment = true;
        break;
    case PointOperation::JoinSegments: {
        const int boundary = adjacentBoundary(index);
        next.points[boundary].startsSegment = false;
        next.points[boundary - 1].profile.clear();
        break;
    }
    case PointOperation::NewSegment:
        break;
    }
    next.startingSegment = operation == PointOperation::NewSegment;
    next.selected = -1;
    commit(std::move(next));
    return true;
}

bool MeasurementEditState::reverse(const std::function<QString(const QString &)> &resolveProfile, const Commit &commit)
{
    if (state.points.size() < 2)
        return false;
    State next = state;
    std::reverse(next.points.begin(), next.points.end());
    // Android copies each preceding point's profile, including a gap, to
    // the reversed point. The old first point retains its own terminal state.
    QList<bool> reversedGaps;
    reversedGaps.reserve(next.points.size());
    for (qsizetype i = 0; i < next.points.size(); ++i) {
        const auto originalIndex = next.points.size() - i - 1;
        const bool gap = originalIndex > 0
            ? state.points.at(originalIndex).startsSegment
            : state.points.at(1).startsSegment;
        reversedGaps.append(gap);
        auto &point = next.points[i];
        point.startsSegment = i == 0 || reversedGaps.at(i - 1);
        point.profile = originalIndex > 0
            ? state.points.at(originalIndex - 1).profile : state.points.first().profile;
    }
    next.trailingGap = reversedGaps.last();
    next.startingSegment = false;
    // Android takes the editing mode from the final reversed point.
    // A gap or a profile without an offline router falls back to straight lines.
    const auto &lastProfile = next.points.constLast().profile;
    next.profile = !next.trailingGap && RouteProvider::usesOfflineRouter(resolveProfile(lastProfile))
        ? lastProfile : QString();
    if (next.selected >= 0)
        next.selected = next.points.size() - 1 - next.selected;
    commit(std::move(next));
    return true;
}

bool MeasurementEditState::setRoutingProfile(const QString &profile, ProfileScope scope, bool restricted,
                                             const std::function<QString(const QString &)> &resolveProfile,
                                             const Commit &commit)
{
    if ((!profile.isEmpty() && !RouteProvider::usesOfflineRouter(resolveProfile(profile)))
        || scope < ProfileScope::NewPoints || scope > ProfileScope::OutgoingLeg)
        return false;
    if (restricted && scope != ProfileScope::NewPoints && scope != ProfileScope::EntireRoute)
        return false;
    if (scope == ProfileScope::BeforePoint && !hasLegAt(state.selected, true))
        return false;
    if (scope == ProfileScope::AfterPoint && !hasLegAt(state.selected, false))
        return false;
    const bool singleLeg = scope == ProfileScope::IncomingLeg || scope == ProfileScope::OutgoingLeg;
    if (singleLeg && !hasLegAt(state.selected, scope == ProfileScope::IncomingLeg))
        return false;

    State next = state;
    const auto first = scope == ProfileScope::IncomingLeg ? next.selected - 1
        : scope == ProfileScope::AfterPoint || scope == ProfileScope::OutgoingLeg ? next.selected : 0;
    const auto end = singleLeg ? first + 1 : scope == ProfileScope::NewPoints ? 0
        : scope == ProfileScope::BeforePoint ? next.selected : next.points.size();
    bool changed = false;
    for (qsizetype i = first; i < end; ++i) {
        const bool gap = i + 1 < next.points.size()
            ? next.points.at(i + 1).startsSegment : next.trailingGap || next.startingSegment;
        if (gap)
            continue;
        changed |= next.points.at(i).profile != profile;
        next.points[i].profile = profile;
    }

    next.profile = profile;
    if (scope != ProfileScope::NewPoints && !next.points.isEmpty()
        && !next.trailingGap && !next.startingSegment) {
        const auto &lastProfile = next.points.constLast().profile;
        next.profile = RouteProvider::usesOfflineRouter(resolveProfile(lastProfile))
            ? lastProfile : QString();
    }
    if (changed || next.profile != state.profile) {
        commit(std::move(next));
        return true;
    }
    return false;
}

bool MeasurementEditState::clear(const Commit &commit)
{
    if (state.points.isEmpty())
        return false;
    commit({{}, -1, state.profile});
    return true;
}
