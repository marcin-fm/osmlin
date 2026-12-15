#pragma once

#include <QPointer>

class MediaNotes;
class StreetImageryLayer;

namespace MapViewPrivate {

struct ImageryInput
{
    QPointer<StreetImageryLayer> layer;
    quint64 revision = 0;
};
}
