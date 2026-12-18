#pragma once
#include <QPointF>

namespace MapViewPrivate {
struct RulerDisplay {
    QPointF start;
    QPointF end;
    double meters = 0;
    bool night = false;
    bool operator==(const RulerDisplay &other) const;
};
}
