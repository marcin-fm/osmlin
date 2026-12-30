#include "map/render-support/PendingReveal.h"

#include <QtTest>

namespace {
MapRenderInput reveal(QPointF position, QRectF safe)
{
    MapRenderInput input{};
    input.type = MapRenderInput::RevealPlace;
    input.position = position;
    input.safeRect = safe;
    input.caption = QStringLiteral("copied payload");
    input.zoomDelta = 2.5;
    return input;
}

void comparePayload(const MapRenderInput &actual, const MapRenderInput &expected)
{
    QCOMPARE(actual.type, expected.type);
    QCOMPARE(actual.position, expected.position);
    QCOMPARE(actual.safeRect, expected.safeRect);
    QCOMPARE(actual.caption, expected.caption);
    QCOMPARE(actual.zoomDelta, expected.zoomDelta);
    QCOMPARE(actual.rotation, expected.rotation);
    QCOMPARE(actual.bounds, expected.bounds);
    QCOMPARE(actual.elevation, expected.elevation);
    QCOMPARE(actual.secondPosition, expected.secondPosition);
}
}

class PendingRevealTest : public QObject
{
    Q_OBJECT
private slots:
    void preScanAndNeutralInputs();
    void orderedTransitionsAndUpdates();
    void frameAndConsumptionSemantics();
};

void PendingRevealTest::preScanAndNeutralInputs()
{
    const auto a = reveal({1, 2}, {3, 4, 5, 6});
    const QList<MapRenderInput::Type> superseders = {
        MapRenderInput::Begin, MapRenderInput::Move, MapRenderInput::Zoom, MapRenderInput::ShowPlace,
        MapRenderInput::HidePlace, MapRenderInput::RevealPlace, MapRenderInput::ShowSelectionPin,
        MapRenderInput::ShowManeuver
    };
    for (const auto type : superseders) {
        PendingReveal state;
        QVERIFY(state.ordered(a));
        MapRenderInput input{};
        input.type = type;
        state.beginFrame({input});
        QVERIFY(!state.pending());
    }
    for (const auto type : {MapRenderInput::End,
                            MapRenderInput::FitBounds, MapRenderInput::PickPoi}) {
        PendingReveal state;
        QVERIFY(state.ordered(a));
        MapRenderInput input{};
        input.type = type;
        state.beginFrame({input});
        QVERIFY(state.pending());
        comparePayload(*state.pending(), a);
        state.finishConsumption();
        QVERIFY(!state.pending());
    }
}

void PendingRevealTest::orderedTransitionsAndUpdates()
{
    auto a = reveal({1, 2}, {3, 4, 5, 6});
    const auto original = a;
    const auto b = reveal({7, 8}, {9, 10, 11, 12});
    PendingReveal state;
    int updates = 0;
    updates += state.ordered(a);
    a.position = {50, 60};
    a.safeRect = {1, 1, 1, 1};
    a.caption = QStringLiteral("mutated");
    QVERIFY(state.pending());
    comparePayload(*state.pending(), original);
    updates += state.ordered(b);
    QCOMPARE(updates, 2);
    QVERIFY(state.pending());
    comparePayload(*state.pending(), b);
    for (const auto type : {MapRenderInput::End, MapRenderInput::FitBounds, MapRenderInput::PickPoi}) {
        MapRenderInput neutral{};
        neutral.type = type;
        QVERIFY(!state.ordered(neutral));
        QVERIFY(state.pending());
        comparePayload(*state.pending(), b);
    }

    for (const auto safe : {QRectF(), QRectF(1, 2, -3, 4), QRectF(1, 2, 3, -4)}) {
        QVERIFY(state.ordered(b));
        auto empty = reveal({0, 0}, safe);
        QVERIFY(!state.ordered(empty));
        QVERIFY(!state.pending());
    }
    for (const auto type : {MapRenderInput::Begin, MapRenderInput::Move, MapRenderInput::Zoom,
                            MapRenderInput::ShowPlace, MapRenderInput::ShowManeuver,
                            MapRenderInput::ShowSelectionPin, MapRenderInput::HidePlace}) {
        QVERIFY(state.ordered(b));
        MapRenderInput input{};
        input.type = type;
        QVERIFY(!state.ordered(input));
        QVERIFY(!state.pending());
    }
}

void PendingRevealTest::frameAndConsumptionSemantics()
{
    const auto a = reveal({1, 2}, {3, 4, 5, 6});
    const auto b = reveal({7, 8}, {9, 10, 11, 12});
    MapRenderInput pin{};
    pin.type = MapRenderInput::ShowSelectionPin;
    pin.position = b.position;
    PendingReveal state;
    QVERIFY(state.ordered(a));
    state.beginFrame({pin}); // Prior-frame A, B pin alone.
    QVERIFY(!state.pending());
    QVERIFY(state.ordered(a)); // Same batch: A then B pin, without B reveal.
    QVERIFY(!state.ordered(pin));
    QVERIFY(!state.pending());
    QVERIFY(!state.ordered(pin)); // Inverse ordering leaves A pending.
    QVERIFY(state.ordered(a));
    QVERIFY(state.pending());
    comparePayload(*state.pending(), a);
    QVERIFY(!state.ordered(pin));
    QVERIFY(state.ordered(b));
    state.beginFrame({});
    QVERIFY(state.pending());
    comparePayload(*state.pending(), b);
    state.finishConsumption();
    QVERIFY(!state.pending());
    state.beginFrame({});
    QVERIFY(!state.pending());

    // An unavailable frame does not call either method: pending survives.
    QVERIFY(state.ordered(a));
    QVERIFY(state.pending());
    comparePayload(*state.pending(), a);
    state.beginFrame({});
    QVERIFY(state.pending());
    comparePayload(*state.pending(), a);
    state.finishConsumption();
    QVERIFY(!state.pending());

    MapRenderInput maneuver{};
    maneuver.type = MapRenderInput::ShowManeuver;
    QVERIFY(state.ordered(a));
    state.beginFrame({maneuver});
    QVERIFY(!state.pending());
    QVERIFY(!state.ordered(maneuver));
    QVERIFY(!state.pending());
    QVERIFY(state.ordered(a)); // In the same batch, maneuver clears A.
    QVERIFY(!state.ordered(maneuver));
    QVERIFY(!state.pending());
}

QTEST_APPLESS_MAIN(PendingRevealTest)
#include "PendingRevealTest.moc"
