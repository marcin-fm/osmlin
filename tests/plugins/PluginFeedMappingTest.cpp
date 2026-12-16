#include "plugins/PluginFeedMapping.h"
#include "plugins/PluginFeedNumber.h"

#include <QJsonDocument>
#include <QtTest>

#include <limits>

class PluginFeedMappingTest : public QObject
{
    Q_OBJECT
private slots:
    void mapsNestedValues();
    void rejectsMalformedFeeds();
    void parsesPluginFeedNumbers();
};

void PluginFeedMappingTest::mapsNestedValues()
{
    const auto feed = QJsonDocument::fromJson(
        R"({"url":"https://example.org/feed","format":"JSON","items-path":"tracks",)"
        R"("mapping":{"filename":"x@file","nested":["@name",7,true,null]}})").object();
    QCOMPARE(PluginFeedMapping::downloadUrl(feed).toString(), QStringLiteral("https://example.org/feed"));
    const auto mapped = PluginFeedMapping::decode(R"({"tracks":[{"file":"walk.gpx","name":"Walk"}]})", feed);
    QVERIFY(mapped);
    QCOMPARE(QJsonDocument(*mapped).toJson(QJsonDocument::Compact),
             QByteArray(R"([{"filename":"walk.gpx","nested":["Walk",7,true,null]}])"));
}

void PluginFeedMappingTest::rejectsMalformedFeeds()
{
    auto feed = QJsonDocument::fromJson(
        R"({"url":"https://user@example.org/feed","format":"json",)"
        R"("items-path":"tracks","mapping":{"filename":"@file"}})").object();
    QVERIFY(PluginFeedMapping::downloadUrl(feed).isEmpty());
    feed.insert(QStringLiteral("url"), QStringLiteral("https://example.org/feed"));
    QCOMPARE(PluginFeedMapping::downloadUrl(feed).toString(), QStringLiteral("https://example.org/feed"));
    const auto valid = PluginFeedMapping::decode(R"({"tracks":[{"file":"walk.gpx"}]})", feed);
    QVERIFY(valid);
    QCOMPARE(QJsonDocument(*valid).toJson(QJsonDocument::Compact),
             QByteArray(R"([{"filename":"walk.gpx"}])"));
    QVERIFY(!PluginFeedMapping::decode(R"({"tracks":[{},1]})", feed));
    QVERIFY(!PluginFeedMapping::decode(R"({"tracks":{}})", feed));
    QVERIFY(!PluginFeedMapping::decode("{", feed));
    QJsonValue nested = 1;
    for (int i = 0; i < 7; ++i)
        nested = QJsonArray{nested};
    feed.insert(QStringLiteral("mapping"), QJsonObject{{QStringLiteral("nested"), nested}});
    QVERIFY(!PluginFeedMapping::downloadUrl(feed).isEmpty());
    QVERIFY(PluginFeedMapping::decode(R"({"tracks":[]})", feed));
    nested = QJsonArray{nested};
    feed.insert(QStringLiteral("mapping"), QJsonObject{{QStringLiteral("nested"), nested}});
    QVERIFY(!PluginFeedMapping::downloadUrl(feed).isEmpty());
    QVERIFY(!PluginFeedMapping::decode(R"({"tracks":[]})", feed));
}

void PluginFeedMappingTest::parsesPluginFeedNumbers()
{
    constexpr auto minimum = std::numeric_limits<qint64>::min();
    constexpr auto maximum = std::numeric_limits<qint64>::max();
    const auto document = QJsonDocument::fromJson(
        R"([123.75,-123.75,1.25e2,9007199254740993,9223372036854775807,-9223372036854775808,1e30,-1e30,)"
        R"("123","bad",null,true,"  -123.75 ","1.25e2","1e30","-1e30","1e9999","12x","9007199254740993",)"
        R"("NaN","-Infinity","+Infinity","0x1.8p2","17.9f","1e-9999","nan","0x1",)"
        R"("9223372036854775807","-9223372036854775808",-9007199254740993,"-0X1.8P+2D"])");
    QVERIFY(document.isArray());
    const auto values = document.array();
    const QList<qint64> expected{
        123, -123, 125, Q_INT64_C(9007199254740993), maximum, minimum, maximum, minimum,
        123, 0, 0, 0, -123, 125, maximum, minimum, maximum, 0, Q_INT64_C(9007199254740992),
        0, minimum, maximum, 6, 17, 0, 0, 0, maximum, minimum, Q_INT64_C(-9007199254740993), -6};
    QCOMPARE(values.size(), expected.size());
    for (qsizetype i = 0; i < values.size(); ++i)
        QCOMPARE(pluginFeedLong(values.at(i)), expected.at(i));
}

QTEST_APPLESS_MAIN(PluginFeedMappingTest)
#include "PluginFeedMappingTest.moc"
