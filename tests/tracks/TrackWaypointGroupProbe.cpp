#include "tracks/library/GpxEdit.h"
#include "tracks/TrackWaypoints.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QXmlStreamReader>

namespace {
bool writeFixture(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(contents) == contents.size() && file.flush();
}

QByteArray readTrack(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool appearsBefore(const QByteArray &output, const QByteArray &first, const QByteArray &second)
{
    const auto firstIndex = output.indexOf(first);
    const auto secondIndex = output.indexOf(second);
    return firstIndex >= 0 && secondIndex >= 0 && firstIndex < secondIndex;
}

bool preservesOtherExtension(const QByteArray &output)
{
    QXmlStreamReader xml(output);
    int depth = 0;
    bool inExtensions = false;
    bool found = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            ++depth;
            if (depth == 2 && xml.name() == QLatin1String("extensions")
                && xml.namespaceUri() == QLatin1String("urn:gpx"))
                inExtensions = true;
            else if (depth == 3 && inExtensions && xml.name() == QLatin1String("other")
                     && xml.namespaceUri().isEmpty())
                found = true;
        } else if (xml.isEndElement()) {
            if (depth == 2)
                inExtensions = false;
            --depth;
        }
    }
    return found && !xml.hasError();
}
}

class TrackWaypointGroupTest : public QObject {
    Q_OBJECT
private slots:
    void plansGroupEditWithoutChangingUnselectedPoints();
    void preservesNamespacedExtensionsOnRename();
    void rejectsStaleGpxBeforeReplacement();
    void rejectsMalformedGroupTransactions();
    void renamesWithoutCreatingEmptyMetadata();
    void createsGroupWithoutExtensions();
    void serializesGroupsInContainers_data();
    void serializesGroupsInContainers();
};

void TrackWaypointGroupTest::rejectsMalformedGroupTransactions()
{
    using namespace TrackWaypoints;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("track.gpx");
    Point before;
    before.location = QPointF(2, 1);
    before.category = "Walk";
    auto after = before;
    after.category = "Hike";
    const GroupEdit edit{"Walk", "Hike", {}, {{0, {before, after}}}};
    const QByteArray start = R"(<gpx><wpt lat="1" lon="2"><type>Walk</type></wpt>)";
    for (const auto &invalid : {start + "<extensions/>",
                                "<!DOCTYPE gpx>" + start + "</gpx>",
                                start + "<extensions/><extensions/></gpx>",
                                start + "<extensions><points_groups/><points_groups/></extensions></gpx>",
                                start + R"(<extensions><points_groups><group name="Walk"/><group name="Walk"/></points_groups></extensions></gpx>)"}) {
        QVERIFY(writeFixture(path, invalid));
        QCOMPARE(writeGroupEdit(path, edit), Result::Failed);
        QCOMPARE(readTrack(path), invalid);
        QCOMPARE(setGroupHidden(path, "Walk", true), Result::Failed);
        QCOMPARE(readTrack(path), invalid);
    }
    const auto collision = start + R"(<extensions><points_groups><group name="Hike"/></points_groups></extensions></gpx>)";
    QVERIFY(writeFixture(path, collision));
    QCOMPARE(writeGroupEdit(path, edit), Result::Failed);
    QCOMPARE(readTrack(path), collision);
    auto missing = edit;
    missing.points.insert(1, {before, after});
    QCOMPARE(writeGroupEdit(path, missing), Result::Changed);
    QCOMPARE(readTrack(path), collision);
}

void TrackWaypointGroupTest::renamesWithoutCreatingEmptyMetadata()
{
    using namespace TrackWaypoints;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("track.gpx");
    QVERIFY(writeFixture(path, R"(<gpx><wpt lat="1" lon="2"><type>Walk</type></wpt></gpx>)"));
    Point before;
    before.location = QPointF(2, 1);
    before.category = "Walk";
    auto after = before;
    after.category = "Hike";
    QCOMPARE(writeGroupEdit(path, {"Walk", "Hike", {}, {{0, {before, after}}}}), Result::Saved);
    const auto renamed = readTrack(path);
    QVERIFY(renamed.contains("<type>Hike</type>"));
    QVERIFY(!renamed.contains("points_groups"));
    QCOMPARE(setGroupHidden(path, "Hike", false), Result::Saved);
    const auto visible = readTrack(path);
    QVERIFY(visible.contains("points_groups"));
    QVERIFY(visible.contains("name=\"Hike\""));
    QVERIFY(!visible.contains("hidden="));
}

void TrackWaypointGroupTest::plansGroupEditWithoutChangingUnselectedPoints()
{
    using namespace TrackWaypoints;
    const QVariantMap point{{QStringLiteral("index"), 4}, {QStringLiteral("category"), QStringLiteral("Walk")},
                            {QStringLiteral("name"), QStringLiteral("River")},
                            {QStringLiteral("color"), QStringLiteral("#112233")}};
    GroupEdit edit;
    QCOMPARE(planGroupEdit(QStringLiteral("Walk"), {{QStringLiteral("category"), QStringLiteral(" Hike ")},
             {QStringLiteral("color"), QStringLiteral("#abcdef")}},
             {QStringLiteral("Walk")}, {point}, edit), GroupPlanResult::Ready);
    QCOMPARE(edit.name, QStringLiteral("Hike"));
    QCOMPARE(edit.points.size(), 1);
    QCOMPARE(edit.points.value(4).original.color, QStringLiteral("#112233"));
    QCOMPARE(edit.points.value(4).replacement.color, QStringLiteral("#abcdef"));
    QCOMPARE(planGroupEdit(QStringLiteral("Walk"), {{QStringLiteral("category"), QStringLiteral("Hike")}},
                           {QStringLiteral("Walk"), QStringLiteral("Hike")}, {point}, edit),
             GroupPlanResult::DuplicateName);
    QCOMPARE(planGroupEdit(QStringLiteral("Walk"), {{QStringLiteral("color"), QStringLiteral("bad-color")}},
                           {QStringLiteral("Walk")}, {point}, edit), GroupPlanResult::InvalidColor);
    QCOMPARE(planGroupEdit(QStringLiteral("Walk"), {{QStringLiteral("color"), QStringLiteral("#abcdef")},
             {QStringLiteral("updatePointsAppearance"), false}}, {QStringLiteral("Walk")}, {point}, edit),
             GroupPlanResult::Ready);
    QCOMPARE(edit.points.value(4).replacement.color, QStringLiteral("#112233"));
}

void TrackWaypointGroupTest::rejectsStaleGpxBeforeReplacement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("track.gpx");
    const QByteArray original = "<gpx><!--" + QByteArray(150000, 'a') + "--></gpx>";
    auto modified = original;
    modified[100000] = 'b';
    const QByteArray replacement("<gpx/>");
    for (const auto &changed : {original.chopped(1), original + " ", modified}) {
        QVERIFY(writeFixture(path, changed));
        QCOMPARE(GpxEdit::replace(path, original, replacement), GpxEdit::Result::Changed);
        QCOMPARE(readTrack(path), changed);
    }
    QVERIFY(writeFixture(path, original));
    QCOMPARE(GpxEdit::replace(path, original, replacement), GpxEdit::Result::Saved);
    QCOMPARE(readTrack(path), replacement);
}

void TrackWaypointGroupTest::preservesNamespacedExtensionsOnRename()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("track.gpx");
    const QByteArray source = R"(<gpx xmlns="http://www.topografix.com/GPX/1/1" xmlns:x="urn:extra"><wpt lat="1" lon="2"><type>Walk</type></wpt><extensions><points_groups><group name="Walk" hidden="true" x:custom="keep"><x:child>keep</x:child></group></points_groups><x:other>keep</x:other></extensions></gpx>)";
    QVERIFY(writeFixture(path, source));
    TrackWaypoints::Point before;
    before.location = QPointF(2, 1);
    before.category = "Walk";
    auto after = before;
    after.category = "Hike";
    after.color = "#123456";
    const QVariantMap appearance{{"color", "#123456"}, {"icon", "star"}};
    const TrackWaypoints::GroupEdit missingPoint{
        "Walk", "Hike", appearance, {{0, {before, after}}, {1, {before, after}}}};
    QCOMPARE(TrackWaypoints::writeGroupEdit(path, missingPoint), TrackWaypoints::Result::Changed);
    QCOMPARE(readTrack(path), source);
    auto stale = before;
    stale.name = "Previous name";
    QCOMPARE(TrackWaypoints::writeGroupEdit(path, {"Walk", "Hike", appearance, {{0, {stale, after}}}}),
             TrackWaypoints::Result::Changed);
    QCOMPARE(readTrack(path), source);
    QCOMPARE(TrackWaypoints::writeGroupEdit(path, {"Walk", "Hike", appearance, {{0, {before, after}}}}),
             TrackWaypoints::Result::Saved);
    const auto result = readTrack(path);
    QVERIFY(result.contains("name=\"Hike\""));
    QVERIFY(result.contains("hidden=\"true\""));
    QVERIFY(result.contains("x:custom=\"keep\""));
    QVERIFY(result.contains("<x:child>keep</x:child>"));
    QVERIFY(result.contains("<x:other>keep</x:other>"));
    QVERIFY(result.contains("icon=\"star\""));
    QVERIFY(result.contains("color=\"#123456\""));
}

void TrackWaypointGroupTest::createsGroupWithoutExtensions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("track.gpx");
    const QByteArray source = R"(<gpx xmlns="http://www.topografix.com/GPX/1/1"><wpt lat="1" lon="2"><type>Walk</type></wpt></gpx>)";
    QVERIFY(writeFixture(path, source));
    TrackWaypoints::Point before;
    before.location = QPointF(2, 1);
    before.category = "Walk";
    auto after = before;
    after.category = "Hike";
    after.color = "#123456";
    const QVariantMap appearance{{"color", "#123456"}, {"icon", "star"}};
    QCOMPARE(TrackWaypoints::writeGroupEdit(path, {"Walk", "Hike", appearance, {{0, {before, after}}}}),
             TrackWaypoints::Result::Saved);
    const auto created = readTrack(path);
    QVERIFY(created.contains("points_groups"));
    QVERIFY(created.contains("name=\"Hike\""));
    QVERIFY(created.contains("icon=\"star\""));
}

void TrackWaypointGroupTest::serializesGroupsInContainers_data()
{
    QTest::addColumn<QByteArray>("container");
    QTest::newRow("no-extensions") << QByteArray();
    QTest::newRow("other-extension") << QByteArray("<g:extensions><other/></g:extensions>");
    QTest::newRow("existing-group") << QByteArray("<g:extensions><points_groups><group name=\"Other\"/></points_groups></g:extensions>");
}

void TrackWaypointGroupTest::serializesGroupsInContainers()
{
    QFETCH(QByteArray, container);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("groups.gpx"));
    const QByteArray uri = "https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx";
    const QByteArray start = "<g:gpx xmlns:g=\"urn:gpx\"><g:wpt lat=\"1\" lon=\"2\">"
                             "<g:type>Old</g:type></g:wpt>";
    const auto fixture = start + container + "</g:gpx>";
    TrackWaypoints::Point before;
    before.location = QPointF(2, 1);
    before.category = QStringLiteral("Old");
    auto after = before;
    after.category = QStringLiteral("New");
    QVERIFY(writeFixture(path, fixture));
    QCOMPARE(TrackWaypoints::setGroupHidden(path, QStringLiteral("N&\""), true), TrackWaypoints::Result::Saved);
    auto output = readTrack(path);
    const QByteArray hidden = "<osmand:group xmlns:osmand=\"" + uri
        + "\" name=\"N&amp;&quot;\" hidden=\"true\"/>";
    QVERIFY2(output.contains(hidden), output.constData());
    QVERIFY(!container.contains("<other/>") || preservesOtherExtension(output));
    QVERIFY(appearsBefore(output, "<g:wpt", hidden));
    if (container.contains("Other"))
        QVERIFY(appearsBefore(output, "name=\"Other\"", hidden));
    QCOMPARE(TrackWaypoints::setGroupHidden(path, QStringLiteral("N&\""), false), TrackWaypoints::Result::Saved);
    output = readTrack(path);
    QVERIFY(!output.contains("hidden=\"true\""));
    QVERIFY(output.contains("name=\"N&amp;&quot;\""));
    QVERIFY(!container.contains("<other/>") || preservesOtherExtension(output));

    QVERIFY(writeFixture(path, fixture));
    const QVariantMap appearance{{QStringLiteral("icon"), QStringLiteral("star&moon")},
                                 {QStringLiteral("color"), QStringLiteral("#123456")},
                                 {QStringLiteral("background"), QString()}};
    QCOMPARE(TrackWaypoints::writeGroupEdit(path, {"Old", "N&\"", appearance, {{0, {before, after}}}}),
             TrackWaypoints::Result::Saved);
    output = readTrack(path);
    const QByteArray styled = "<osmand:group xmlns:osmand=\"" + uri
        + "\" name=\"N&amp;&quot;\" color=\"#123456\" icon=\"star&amp;moon\"/>";
    QVERIFY2(output.contains(styled), output.constData());
    QVERIFY(!container.contains("<other/>") || preservesOtherExtension(output));
    QVERIFY(appearsBefore(output, "<g:type>New</g:type>", styled));
    if (container.contains("Other"))
        QVERIFY(appearsBefore(output, "name=\"Other\"", styled));
    QCOMPARE(TrackWaypoints::setGroupHidden(path, QStringLiteral("N&\""), true), TrackWaypoints::Result::Saved);
    output = readTrack(path);
    QVERIFY(output.contains("color=\"#123456\" icon=\"star&amp;moon\" hidden=\"true\""));
    QVERIFY(!container.contains("<other/>") || preservesOtherExtension(output));
}

QTEST_GUILESS_MAIN(TrackWaypointGroupTest)
#include "TrackWaypointGroupProbe.moc"
