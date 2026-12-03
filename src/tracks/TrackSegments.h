#pragma once

#include <QByteArray>

namespace TrackSegments {
bool remove(const QByteArray &source, QByteArray &destination, int selection, int expectedCount);
}
