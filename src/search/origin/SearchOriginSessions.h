#pragma once

#include <QObject>
#include <QPointF>
#include <QList>

#include <functional>

class SearchOriginSessions : public QObject
{
public:
    struct Origin {
        QPointF point;
        bool mapCenter = true;
        bool operator==(const Origin &other) const { return point == other.point && mapCenter == other.mapCenter; }
    };

    using Fallback = std::function<QPointF()>;
    using Changed = std::function<void(const Origin &, const Origin &)>;

    SearchOriginSessions(Fallback fallback, Changed changed);
    Origin active() const;
    void begin(QObject *owner, const QPointF &point, bool mapCenter);
    void update(QObject *owner, const QPointF &point, bool mapCenter);

private:
    struct Session {
        QObject *owner;
        Origin origin;
    };
    void remove(QObject *owner);
    void notify(const Origin &previous);

    Fallback m_fallback;
    Changed m_changed;
    QList<Session> m_sessions;
};
