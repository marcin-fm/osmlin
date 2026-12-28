#pragma once

#include "fixtures/WaypointGroup.h"
#include <QFile>
#include <QtTest>

namespace MapViewTestSupport {
inline void writeWaypointGroup(const QString &trackPath)
{
    QFile source(trackPath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(waypointGroupGpx), waypointGroupGpx.size());
}
}
