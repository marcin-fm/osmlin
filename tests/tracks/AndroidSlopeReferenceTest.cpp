// Test-only transcription of OsmAnd-shared SlopeCalculator.kt and
// KMapUtils.kt. Deliberately retain Android's scan order and in-place updates:
// this slow oracle is for small fixtures, not production or scaling tests.
#include <QtTest>
#include <QPointF>
#include <algorithm>
#include <cmath>
#include <limits>
#include "tracks/TrackSlope.h"

namespace {
using Values = QList<double>;
using Points = QList<QPointF>; // longitude, latitude
const double missingElevation = std::numeric_limits<double>::quiet_NaN();

double distance(const QPointF &a, const QPointF &b)
{
    constexpr double rad = 3.14159265358979323846 / 180.0;
    const double dlat = (b.y() - a.y()) * rad;
    const double dlon = (b.x() - a.x()) * rad;
    const double sinHalfLat = std::sin(dlat / 2);
    const double sinHalfLon = std::sin(dlon / 2);
    const double h = sinHalfLat * sinHalfLat
        + std::cos(a.y() * rad) * std::cos(b.y() * rad) * sinHalfLon * sinHalfLon;
    return 2 * 6372800.0 * std::asin(std::sqrt(h));
}

Values corrected(const Points &points, Values elevations)
{
    for (qsizetype i = 0; i < elevations.size(); ++i) {
        if (!std::isnan(elevations[i]))
            continue;
        double leftDistance = 100, rightDistance = 100;
        double leftElevation = missingElevation, rightElevation = missingElevation;
        for (qsizetype left = i - 1; left > 0 && leftDistance <= 100; --left) {
            if (!std::isnan(elevations[left])) {
                const double d = distance(points[left], points[i]);
                if (d >= leftDistance)
                    break;
                leftDistance = d;
                leftElevation = elevations[left];
            }
        }
        for (qsizetype right = i + 1; right < elevations.size() && rightDistance <= 100; ++right) {
            if (!std::isnan(elevations[right])) {
                const double d = distance(points[right], points[i]);
                if (d >= rightDistance)
                    break;
                rightDistance = d;
                rightElevation = elevations[right];
            }
        }
        if (!std::isnan(leftElevation) && !std::isnan(rightElevation))
            elevations[i] = (leftElevation + rightElevation) / 2;
        else if (!std::isnan(rightElevation))
            elevations[i] = rightElevation;
        else if (!std::isnan(leftElevation))
            elevations[i] = leftElevation;
        else
            for (qsizetype right = i + 1; right < elevations.size(); ++right)
                if (!std::isnan(elevations[right])) {
                    elevations[i] = elevations[right];
                    break;
                }
    }
    return elevations;
}

Values slopes(const Points &points, Values elevations)
{
    // The Android caller supplies equal nonempty arrays.
    elevations = corrected(points, elevations);
    for (qsizetype i = 2; i + 2 < elevations.size(); ++i)
        elevations[i] = (elevations[i - 2] + elevations[i - 1] + elevations[i]
                         + elevations[i + 1] + elevations[i + 2]) / 5;
    Values distances(points.size(), 0), result(points.size(), missingElevation);
    for (qsizetype i = 1; i < points.size(); ++i)
        distances[i] = distances[i - 1] + distance(points[i - 1], points[i]);
    for (qsizetype i = 0; i < points.size(); ++i) {
        const double low = distances[i] - 75, high = distances[i] + 75;
        if (low < 0 || high > distances.last())
            continue;
        double lowElevation = missingElevation, highElevation = missingElevation;
        qsizetype lowIndex = -1, highIndex = -1;
        for (qsizetype j = i; j < points.size(); ++j) {
            if (distances[j] == high) { highElevation = elevations[j]; break; }
            if (distances[j] > high) { highIndex = j; break; }
        }
        for (qsizetype j = i; j >= 0; --j) {
            if (distances[j] == low) { lowElevation = elevations[j]; break; }
            if (distances[j] < low) { lowIndex = j; break; }
        }
        if (highIndex > 0) {
            const double t = (high - distances[highIndex - 1]) / (distances[highIndex] - distances[highIndex - 1]);
            highElevation = (1 - t) * elevations[highIndex - 1] + t * elevations[highIndex];
        }
        if (lowIndex >= 0) {
            const double t = (low - distances[lowIndex]) / (distances[lowIndex + 1] - distances[lowIndex]);
            lowElevation = (1 - t) * elevations[lowIndex] + t * elevations[lowIndex + 1];
        }
        result[i] = (highElevation - lowElevation) / (high - low);
    }
    return result;
}


}

class AndroidSlopeReferenceTest : public QObject
{
    Q_OBJECT
private slots:
    void correctionCases();
    void derivativeCases();
    void productionMatchesReference();
    void duplicateDerivativeEndpoints();
};

void AndroidSlopeReferenceTest::correctionCases()
{
    // Index zero is excluded as a left candidate; a distant right fallback wins.
    QCOMPARE(corrected({{0, 0}, {0.0001, 0}, {0.01, 0}}, {10, missingElevation, 30}), (Values{10, 30, 30}));
    // First missing value is (10+40)/2=25; the next uses that corrected
    // value: (25+40)/2=32.5, not (10+40)/2=25.
    QCOMPARE(corrected({{0, 0}, {0.0001, 0}, {0.0002, 0}, {0.0003, 0}, {0.0004, 0}},
                       {0, 10, missingElevation, missingElevation, 40}), (Values{0, 10, 25, 32.5, 40}));
    // Repeated coordinates still allow the first zero-distance candidate.
    QCOMPARE(corrected({{0, 0}, {0, 0}, {0, 0}, {0, 0}},
                       {0, 10, missingElevation, 30}), (Values{0, 10, 20, 30}));
    // Looking left from 0.0004: 0.0002 is first, 0.0001 is farther and
    // terminates the scan; 0.00039 is nearer but must not be considered.
    // The chosen elevations are 20 and 40, so the result is 30, not 60.
    QCOMPARE(corrected({{0, 0}, {0.00039, 0}, {0.0001, 0}, {0.0002, 0}, {0.0004, 0}, {0.0005, 0}},
                       {0, 80, 10, 20, missingElevation, 40}), (Values{0, 80, 10, 20, 30, 40}));
    const auto missing = corrected({{0, 0}, {0.001, 0}, {0.002, 0}}, {missingElevation, missingElevation, missingElevation});
    for (double value : missing)
        QVERIFY(std::isnan(value));
}

void AndroidSlopeReferenceTest::derivativeCases()
{
    const Points points{{0, 0}, {0.001, 0}, {0.002, 0}, {0.003, 0}, {0.004, 0}};
    const auto values = slopes(points, {0, 10, 20, 30, 40});
    QVERIFY(std::isnan(values.first()));
    QVERIFY(std::isnan(values.last()));
    QVERIFY(std::abs(values[2] - 10 / distance(points[0], points[1])) < 1e-10);
    const auto missing = slopes(points, {missingElevation, missingElevation, missingElevation, missingElevation, missingElevation});
    for (double value : missing)
        QVERIFY(std::isnan(value));
}

void AndroidSlopeReferenceTest::productionMatchesReference()
{
    std::atomic_bool cancel{false};
    for (int seed = 0; seed < 80; ++seed) {
        Points points;
        Values heights;
        for (int i = 0; i < 80; ++i) {
            // Repetitions, loops and long jumps, with runs of missing elevations.
            const int position = ((i / 3) * (seed % 7 + 1) + (i % 9 == 0 ? 20 : 0)) % 90;
            points.append({position * 0.00005, (seed % 3) * 0.00001});
            heights.append((i + seed) % 7 < 3 ? missingElevation : double((i * 13 + seed) % 70));
        }
        const auto expected = slopes(points, heights);
        const auto actual = TrackSlope::calculate(points, heights, cancel);
        QVERIFY(actual);
        QCOMPARE(actual->size(), expected.size());
        for (qsizetype i = 0; i < expected.size(); ++i) {
            if (std::isnan(expected[i])) QVERIFY(std::isnan(actual->at(i)));
            else QVERIFY(std::abs(actual->at(i) - expected[i]) < 1e-12);
        }
    }
    cancel.store(true);
    QVERIFY(!TrackSlope::calculate({{0, 0}}, {10}, cancel));
    cancel.store(false);
    QVERIFY(!TrackSlope::calculate({{0, 0}}, {}, cancel));
    QVERIFY(TrackSlope::calculate({}, {}, cancel)->isEmpty());
    // Every missing point sees a long run of increasingly close known
    // elevations. Android's unbounded scan is quadratic on this geometry.
    Points adversarial;
    Values elevations;
    for (int i = 0; i < 500; ++i) {
        adversarial.append({0, 0});
        elevations.append(missingElevation);
    }
    for (int i = 500; i > 0; --i) {
        adversarial.append({i * 0.000001, 0});
        elevations.append(i);
    }
    QVERIFY(!TrackSlope::calculate(adversarial, elevations, cancel));
}

void AndroidSlopeReferenceTest::duplicateDerivativeEndpoints()
{
    // Both ends of the 150 m window can coincide with runs of identical
    // positions. Android takes the last low and the first high match.
    const double degree75 = 75.0 / 6372800.0 * 180.0 / 3.14159265358979323846;
    const Points points{{0, 0}, {0, 0}, {degree75, 0},
                        {2 * degree75, 0}, {2 * degree75, 0},
                        {3 * degree75, 0}, {4 * degree75, 0}};
    const Values heights{0, 11, 40, 100, 160, 200, 300};
    std::atomic_bool cancel{false};
    const auto expected = slopes(points, heights);
    const auto actual = TrackSlope::calculate(points, heights, cancel);
    QVERIFY(actual);
    QCOMPARE(actual->size(), expected.size());
    for (qsizetype i = 0; i < expected.size(); ++i) {
        if (std::isnan(expected[i]))
            QVERIFY(std::isnan(actual->at(i)));
        else
            QVERIFY(std::abs(actual->at(i) - expected[i]) < 1e-12);
    }
}

QTEST_APPLESS_MAIN(AndroidSlopeReferenceTest)
#include "AndroidSlopeReferenceTest.moc"
