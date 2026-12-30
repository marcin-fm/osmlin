#pragma once

// Included after the map appearance test helpers in MapAppearanceTests.cpp.
static void verifyMapModeCycles(QQuickWindow *window, MapView *map,
                                ApplicationProfiles &profiles, QPointingDevice *touch)
{
    const auto tap = MapComboTouch::makeTap(window, touch);
    for (int cycle = 0; cycle < 4; ++cycle) {
        if (cycle) {
            QPointer<QObject> currentAction = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
            QVERIFY(currentAction && QMetaObject::invokeMethod(currentAction, "trigger"));
            QVERIFY(layersReady(window));
            QVERIFY(tap(QStringLiteral("openMapMode")));
            QVERIFY(tap(cycle == 2 ? QStringLiteral("mapMode1") : QStringLiteral("mapMode0")));
            QVERIFY(tap(cycle == 3 ? QStringLiteral("cancelMapMode") : QStringLiteral("applyMapMode")));
            QPointer<QObject> currentClose = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
            QVERIFY(currentClose && QMetaObject::invokeMethod(currentClose, "trigger"));
            QVERIFY(layersReady(window));
            QCOMPARE(map->palette(), cycle == 1 ? MapView::Day : MapView::Night);
        }
        QPointer<QQuickItem> ruler = sceneItem(window->contentItem(), QStringLiteral("tapDistanceRuler"));
        QVERIFY(ruler);
        const auto mapBounds = QRectF(map->mapToScene({0, 0}), QSizeF(map->width(), map->height()));
        QCOMPARE(QRectF(ruler->mapToScene({0, 0}), QSizeF(ruler->width(), ruler->height())), mapBounds);
        map->setDistanceByTap(true);
        const auto center = map->mapToScene(QPointF(map->width() / 2, map->height() / 2)).toPoint();
        const auto first = center - QPoint(72, 10);
        const auto second = center + QPoint(76, 24);
        QTest::touchEvent(window, touch).press(0, first, window).press(1, second, window);
        QTest::touchEvent(window, touch).release(0, first, window).release(1, second, window);
        QTRY_VERIFY(map->rulerDistance() > 0);
        QTRY_VERIFY(ruler && ruler->isVisible());
        QCOMPARE(QRectF(ruler->mapToScene({0, 0}), QSizeF(ruler->width(), ruler->height())), mapBounds);
        const auto rulerStart = ruler->mapToScene(ruler->property("start").toPointF());
        const auto rulerEnd = ruler->mapToScene(ruler->property("end").toPointF());
        const auto mapStart = map->mapToScene(map->rulerStart());
        const auto mapEnd = map->mapToScene(map->rulerEnd());
        QVERIFY(QLineF(rulerStart, mapStart).length() < 3);
        QVERIFY(QLineF(rulerEnd, mapEnd).length() < 3);
        QVERIFY((QLineF(rulerStart, first).length() < 3 && QLineF(rulerEnd, second).length() < 3)
                || (QLineF(rulerStart, second).length() < 3 && QLineF(rulerEnd, first).length() < 3));
        QVERIFY((QLineF(mapStart, first).length() < 3 && QLineF(mapEnd, second).length() < 3)
                || (QLineF(mapStart, second).length() < 3 && QLineF(mapEnd, first).length() < 3));
        const auto label = sceneItem(window->contentItem(), QStringLiteral("tapDistanceLabel"));
        QVERIFY(label && label->isVisible());
        QCOMPARE(label->property("text").toString(),
                 UnitFormatter::distance(map->rulerDistance(), profiles.distanceUnit()));
        QTRY_COMPARE_WITH_TIMEOUT(map->rulerDistance(), 0.0, 5000);
        map->setDistanceByTap(false);
        QPointer<QQuickItem> zoom = sceneItem(window->contentItem(), QStringLiteral("mapZoomIn"));
        QPointer<QQuickItem> hud = sceneItem(window->contentItem(), QStringLiteral("mapZoomPanel"));
        QVERIFY(zoom && hud && zoom->isVisible());
        const auto bounds = QRectF(zoom->mapToScene({0, 0}), QSizeF(zoom->width(), zoom->height()));
        auto crop = [&] {
            const auto frame = window->grabWindow();
            return frame.copy(QRectF(bounds.topLeft() * frame.devicePixelRatio(),
                                     bounds.size() * frame.devicePixelRatio()).toAlignedRect());
        };
        auto stableCrop = [&] {
            QImage previous;
            QImage result;
            QTest::qWaitFor([&] {
                const auto next = crop();
                if (!next.isNull() && next == previous) {
                    result = next;
                    return true;
                }
                previous = next;
                QTest::qWait(150);
                return false;
            }, 5000);
            return result;
        };
        const auto shown = stableCrop();
        QVERIFY(!shown.isNull());
        QVERIFY(hud);
        hud->setOpacity(0);
        const auto restoreOpacity = qScopeGuard([&] { if (hud) hud->setOpacity(1); });
        const auto hidden = stableCrop();
        QVERIFY(!hidden.isNull());
        QVERIFY(shown != hidden);
        QVERIFY(hud);
        hud->setOpacity(1);
        const auto shownAgain = stableCrop();
        QCOMPARE(shownAgain, shown);
        QVERIFY(zoom);
        QVERIFY(CheckedTouch::tapControl(window, touch, zoom));
        QTRY_COMPARE(map->zoom(), 17);
        map->zoomAt(QPointF(map->width() / 2, map->height() / 2), -1);
        QTRY_COMPARE(map->zoom(), 16);
    }
}
