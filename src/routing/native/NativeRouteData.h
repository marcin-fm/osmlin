#pragma once

#include "routing/RouteProvider.h"

namespace NativeRouteData {

void writeOptions(QDataStream &stream, const RouteProvider::Options &options);
RouteProvider::Options readOptions(QDataStream &stream);
void writeRoute(QDataStream &stream, const RouteProvider::Route &route);
RouteProvider::Route readRoute(QDataStream &stream);

}
