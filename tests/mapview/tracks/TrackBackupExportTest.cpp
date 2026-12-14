#include "TrackBackupExportTest.h"
#include "tracks/Tracks.h"

#include <QFile>
#include <QMap>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtTest>

namespace {
const QString customNamespace = QStringLiteral("urn:custom");
const QString gpxNamespace = QStringLiteral("http://www.topografix.com/GPX/1/1");
const QString osmandNamespace =
    QStringLiteral("https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx");
const QByteArray fixtureWithForeignColor = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1" xmlns:custom="urn:custom">
  <metadata><extensions><custom:data custom:kind="example"><![CDATA[A < B]]></custom:data></extensions></metadata>
  <extensions><custom:color>foreign-violet</custom:color></extensions>
  <trk><trkseg><trkpt lat="56" lon="24"/><trkpt lat="56.01" lon="24.01"/></trkseg></trk>
</gpx>)";

using ElementValues = QMap<QString, QStringList>;

QString elementKey(const QString &namespaceUri, const QString &name)
{
    return namespaceUri + QChar(u'\n') + name;
}

ElementValues readAppearanceElements(const QByteArray &contents, bool *wellFormed)
{
    QXmlStreamReader reader(contents);
    ElementValues elements;
    int depth = 0;
    bool rootExtensions = false;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement()) {
            if (depth == 1 && reader.namespaceUri() == gpxNamespace && reader.name() == u"extensions") {
                rootExtensions = true;
            } else if (depth == 2 && rootExtensions) {
                const auto namespaceUri = reader.namespaceUri().toString();
                const auto name = reader.name().toString();
                if ((namespaceUri == customNamespace && name == QStringLiteral("color"))
                    || (namespaceUri == osmandNamespace
                        && (name == QStringLiteral("color") || name == QStringLiteral("width")
                            || name == QStringLiteral("show_arrows")))) {
                    elements[elementKey(namespaceUri, name)].append(
                        reader.readElementText(QXmlStreamReader::ErrorOnUnexpectedElement));
                    // readElementText consumed the end tag before we incremented depth.
                    continue;
                }
            }
            ++depth;
        } else if (reader.isEndElement()) {
            --depth;
            if (depth == 1 && reader.namespaceUri() == gpxNamespace && reader.name() == u"extensions")
                rootExtensions = false;
        }
    }
    *wellFormed = !reader.hasError();
    return elements;
}

bool hasSingleElementValue(const ElementValues &elements, const QString &namespaceUri,
                           const QString &name, const QString &value)
{
    return elements.value(elementKey(namespaceUri, name)) == QStringList{value};
}

bool writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
}

void TrackBackupExportTest::backsUpTrackWithOnlyBasicAppearanceOverrides()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.gpx"));
    QVERIFY(writeFile(source, fixtureWithForeignColor));

    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY2(tracks.importGpx(QUrl::fromLocalFile(source)), qPrintable(tracks.error()));
    QCOMPARE(tracks.rowForFile(QStringLiteral("source.gpx")), 0);
    QVERIFY2(tracks.setAppearance(0, QStringLiteral("#80665544"), QStringLiteral("12")),
             qPrintable(tracks.error()));

    const auto backup = QUrl::fromLocalFile(directory.filePath(QStringLiteral("backup.gpx")));
    QVERIFY2(tracks.exportBackupGpx(QStringLiteral("source.gpx"), backup), qPrintable(tracks.error()));
    QCOMPARE(readFile(backup.toLocalFile()), fixtureWithForeignColor);
}

void TrackBackupExportTest::backsUpTrackWithOtherEffectiveAppearanceOverride()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.gpx"));
    QVERIFY(writeFile(source, fixtureWithForeignColor));

    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY2(tracks.importGpx(QUrl::fromLocalFile(source)), qPrintable(tracks.error()));
    QCOMPARE(tracks.rowForFile(QStringLiteral("source.gpx")), 0);
    QVERIFY2(tracks.setAppearance(0, QStringLiteral("#80665544"), QStringLiteral("12")),
             qPrintable(tracks.error()));
    QVERIFY2(tracks.setBatchAppearance({QStringLiteral("source.gpx")},
                                       {{QStringLiteral("showArrows"), true}}),
             qPrintable(tracks.error()));

    const auto backup = QUrl::fromLocalFile(directory.filePath(QStringLiteral("backup.gpx")));
    const auto ordinary = QUrl::fromLocalFile(directory.filePath(QStringLiteral("ordinary.gpx")));
    QVERIFY2(tracks.exportBackupGpx(QStringLiteral("source.gpx"), backup), qPrintable(tracks.error()));
    QVERIFY2(tracks.exportGpx(QStringLiteral("source.gpx"), ordinary), qPrintable(tracks.error()));

    const auto backupContents = readFile(backup.toLocalFile());
    QVERIFY(backupContents.contains("xmlns:custom=\"urn:custom\""));
    QVERIFY(backupContents.contains("<custom:data custom:kind=\"example\">"));
    QVERIFY(backupContents.contains("<![CDATA[A < B]]>"));
    bool backupWellFormed = false;
    const auto backupElements = readAppearanceElements(backupContents, &backupWellFormed);
    QVERIFY(backupWellFormed);
    QVERIFY(hasSingleElementValue(backupElements, customNamespace, QStringLiteral("color"),
                                  QStringLiteral("foreign-violet")));
    QVERIFY(hasSingleElementValue(backupElements, osmandNamespace, QStringLiteral("show_arrows"),
                                  QStringLiteral("true")));
    QVERIFY(!backupElements.contains(elementKey(osmandNamespace, QStringLiteral("color"))));
    QVERIFY(!backupElements.contains(elementKey(osmandNamespace, QStringLiteral("width"))));

    const auto ordinaryContents = readFile(ordinary.toLocalFile());
    bool ordinaryWellFormed = false;
    const auto ordinaryElements = readAppearanceElements(ordinaryContents, &ordinaryWellFormed);
    QVERIFY(ordinaryWellFormed);
    QVERIFY(hasSingleElementValue(ordinaryElements, customNamespace, QStringLiteral("color"),
                                  QStringLiteral("foreign-violet")));
    QVERIFY(hasSingleElementValue(ordinaryElements, osmandNamespace, QStringLiteral("show_arrows"),
                                  QStringLiteral("true")));
    QVERIFY(hasSingleElementValue(ordinaryElements, osmandNamespace, QStringLiteral("color"),
                                  QStringLiteral("#80665544")));
    QVERIFY(hasSingleElementValue(ordinaryElements, osmandNamespace, QStringLiteral("width"),
                                  QStringLiteral("12")));
}
