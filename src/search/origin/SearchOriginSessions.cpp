#include "SearchOriginSessions.h"

#include <algorithm>
#include <utility>

SearchOriginSessions::SearchOriginSessions(Fallback fallback, Changed changed)
    : m_fallback(std::move(fallback)), m_changed(std::move(changed))
{
}

SearchOriginSessions::Origin SearchOriginSessions::active() const
{
    return m_sessions.isEmpty() ? Origin{m_fallback(), true} : m_sessions.last().origin;
}

void SearchOriginSessions::begin(QObject *owner, const QPointF &point, bool mapCenter)
{
    if (!owner || std::any_of(m_sessions.cbegin(), m_sessions.cend(),
            [owner](const auto &session) { return session.owner == owner; }))
        return;
    const auto previous = active();
    connect(owner, &QObject::destroyed, this, [this, owner] { remove(owner); });
    m_sessions.append({owner, {point, mapCenter}});
    notify(previous);
}

void SearchOriginSessions::update(QObject *owner, const QPointF &point, bool mapCenter)
{
    if (m_sessions.isEmpty() || m_sessions.last().owner != owner)
        return;
    const auto previous = active();
    m_sessions.last().origin = {point, mapCenter};
    notify(previous);
}

void SearchOriginSessions::remove(QObject *owner)
{
    const auto previous = active();
    if (m_sessions.removeIf([owner](const auto &session) { return session.owner == owner; }))
        notify(previous);
}

void SearchOriginSessions::notify(const Origin &previous)
{
    const auto current = active();
    if (!(previous == current))
        m_changed(previous, current);
}
