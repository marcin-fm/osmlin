#pragma once

#include <QQuickFramebufferObject>

class MapView;

QQuickFramebufferObject::Renderer *createMapViewRenderer(MapView *view);
