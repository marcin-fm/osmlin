#pragma once

#include <QList>
#include <QPair>
#include <QString>

struct RouteInfoRange {
    int firstEdge;
    int endEdge;
    QList<QPair<QString, QString>> tags;
};
