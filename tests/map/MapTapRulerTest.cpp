#include "map/ruler/MapTapRuler.h"

#include <QtTest>

bool MapViewPrivate::RulerDisplay::operator==(const MapViewPrivate::RulerDisplay &other) const
{
    return start == other.start && end == other.end && meters == other.meters && night == other.night;
}

class MapTapRulerTest : public QObject
{
    Q_OBJECT
private slots:
    void selectsTwoFingerTapAction();
    void reportsOnlyChangedSettings();
};

void MapTapRulerTest::selectsTwoFingerTapAction()
{
    MapTapRuler ruler;
    QCOMPARE(ruler.twoFingerTap(false), MapTapRuler::TapAction::Ignore);
    QCOMPARE(ruler.twoFingerTap(true), MapTapRuler::TapAction::ZoomOut);

    QVERIFY(ruler.setEnabled(true));
    QCOMPARE(ruler.twoFingerTap(true), MapTapRuler::TapAction::Measure);
    QCOMPARE(ruler.twoFingerTap(false), MapTapRuler::TapAction::Ignore);
}

void MapTapRulerTest::reportsOnlyChangedSettings()
{
    MapTapRuler ruler;
    QVERIFY(!ruler.setEnabled(false));
    QVERIFY(ruler.setEnabled(true));
    QVERIFY(!ruler.setEnabled(true));
    QVERIFY(ruler.enabled());

    QVERIFY(!ruler.setLarge(false));
    QVERIFY(ruler.setLarge(true));
    QVERIFY(!ruler.setLarge(true));
    QVERIFY(ruler.large());
}

QTEST_APPLESS_MAIN(MapTapRulerTest)
#include "MapTapRulerTest.moc"
