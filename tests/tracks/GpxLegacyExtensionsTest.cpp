#include <OsmAndCore/GpxDocument.h>

#include <QBuffer>
#include <QByteArray>
#include <QtTest>

class GpxLegacyExtensionsTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesLegacyOsmAndNamespace();
    void preservesUnknownNamespacedExtensions();
};

void GpxLegacyExtensionsTest::parsesLegacyOsmAndNamespace()
{
    const QByteArray xml = R"xml(
        <gpx version="1.1" creator="legacy-test"
             xmlns="http://www.topografix.com/GPX/1/1"
             xmlns:osmand="https://osmand.net">
          <trk><trkseg><trkpt lat="56.1" lon="24.2">
            <extensions><osmand:speed>4.5</osmand:speed></extensions>
          </trkpt></trkseg></trk>
        </gpx>)xml";
    QBuffer input;
    input.setData(xml);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto document = OsmAnd::GpxDocument::loadFrom(input);
    QVERIFY(document);
    QCOMPARE(document->tracks.size(), 1);
    QCOMPARE(document->tracks.first()->segments.size(), 1);
    const auto point = document->tracks.first()->segments.first()->points.first();
    QCOMPARE(point->speed, 4.5);
    QCOMPARE(point->getValues().value(QStringLiteral("speed")).toString(), QStringLiteral("4.5"));
}

void GpxLegacyExtensionsTest::preservesUnknownNamespacedExtensions()
{
    const QByteArray xml = R"xml(
        <gpx version="1.1" creator="legacy-test"
             xmlns="http://www.topografix.com/GPX/1/1"
             xmlns:vendor="https://example.test/gpx">
          <trk><extensions><vendor:legacyFlag>opaque</vendor:legacyFlag></extensions>
            <trkseg><trkpt lat="56.1" lon="24.2">
              <extensions><vendor:custom>value</vendor:custom></extensions>
            </trkpt></trkseg>
          </trk>
        </gpx>)xml";
    QBuffer input;
    input.setData(xml);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto document = OsmAnd::GpxDocument::loadFrom(input);
    QVERIFY(document);
    QVERIFY(!document->tracks.isEmpty());
    const auto track = document->tracks.first();
    QVERIFY(track->extensions.size() > 0);
    QCOMPARE(track->extensions.first()->prefix, QStringLiteral("vendor"));
    QCOMPARE(track->extensions.first()->namespaceUri, QStringLiteral("https://example.test/gpx"));
    QCOMPARE(track->extensions.first()->name, QStringLiteral("legacyflag"));
    QCOMPARE(track->extensions.first()->value, QStringLiteral("opaque"));
    const auto point = track->segments.first()->points.first();
    QCOMPARE(point->extensions.first()->prefix, QStringLiteral("vendor"));
    QCOMPARE(point->extensions.first()->name, QStringLiteral("custom"));
    QCOMPARE(point->extensions.first()->value, QStringLiteral("value"));

    QBuffer output;
    QVERIFY(output.open(QIODevice::WriteOnly));
    QVERIFY(document->saveTo(output, QStringLiteral("memory.gpx"), QStringLiteral("legacy-test")));
    output.close();
    QBuffer reparsedInput;
    reparsedInput.setData(output.data());
    QVERIFY(reparsedInput.open(QIODevice::ReadOnly));
    const auto reparsed = OsmAnd::GpxDocument::loadFrom(reparsedInput);
    QVERIFY(reparsed);
    const auto roundTrippedTrack = reparsed->tracks.first();
    QCOMPARE(roundTrippedTrack->extensions.first()->prefix, QStringLiteral("vendor"));
    QCOMPARE(roundTrippedTrack->extensions.first()->namespaceUri, QStringLiteral("https://example.test/gpx"));
    QCOMPARE(roundTrippedTrack->extensions.first()->name, QStringLiteral("legacyflag"));
    QCOMPARE(roundTrippedTrack->extensions.first()->value, QStringLiteral("opaque"));
    const auto roundTrippedPoint = roundTrippedTrack->segments.first()->points.first();
    QCOMPARE(roundTrippedPoint->extensions.first()->prefix, QStringLiteral("vendor"));
    QCOMPARE(roundTrippedPoint->extensions.first()->value, QStringLiteral("value"));
}

QTEST_APPLESS_MAIN(GpxLegacyExtensionsTest)
#include "GpxLegacyExtensionsTest.moc"
