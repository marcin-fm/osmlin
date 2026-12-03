#include "tracks/TrackWaypoints.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    const auto path = directory.filePath("track.gpx");
    QFile file(path);
    const QByteArray source = R"(<gpx xmlns="http://www.topografix.com/GPX/1/1" xmlns:x="urn:extra"><wpt lat="1" lon="2"><type>Walk</type></wpt><extensions><points_groups><group name="Walk" hidden="true" x:custom="keep"><x:child>keep</x:child></group></points_groups><x:other>keep</x:other></extensions></gpx>)";
    if (!file.open(QIODevice::WriteOnly) || file.write(source) != source.size()) return 1;
    file.close();
    TrackWaypoints::Point before;
    before.location = QPointF(2, 1);
    before.category = "Walk";
    auto after = before;
    after.category = "Hike";
    after.color = "#123456";
    const QVariantMap appearance{{"color", "#123456"}, {"icon", "star"}};
    if (TrackWaypoints::writeBatch(path, {{0, before}}, {{0, after}}, "Walk", "Hike", true, appearance)
        != TrackWaypoints::Result::Saved) return 2;
    if (!file.open(QIODevice::ReadOnly)) return 3;
    const auto result = file.readAll();
    if (!result.contains("name=\"Hike\"") || !result.contains("hidden=\"true\"")
        || !result.contains("x:custom=\"keep\"") || !result.contains("<x:child>keep</x:child>")
        || !result.contains("<x:other>keep</x:other>") || !result.contains("icon=\"star\"")
        || !result.contains("color=\"#123456\"")) return 4;
    file.close();
    const QByteArray noGroups = R"(<gpx xmlns="http://www.topografix.com/GPX/1/1"><wpt lat="1" lon="2"><type>Walk</type></wpt></gpx>)";
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(noGroups) != noGroups.size()) return 5;
    file.close();
    if (TrackWaypoints::writeBatch(path, {{0, before}}, {{0, after}}, "Walk", "Hike", true, appearance)
        != TrackWaypoints::Result::Saved) return 6;
    if (!file.open(QIODevice::ReadOnly)) return 7;
    const auto created = file.readAll();
    if (!created.contains("points_groups") || !created.contains("name=\"Hike\"")
        || !created.contains("icon=\"star\"")) return 8;
    return 0;
}
