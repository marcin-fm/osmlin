#include "plugins/PluginFeedMapping.h"

#include <QJsonDocument>
#include <QtTest>

class PluginFeedMappingTest : public QObject
{
    Q_OBJECT
private slots:
    void mapsNestedValues();
    void rejectsMalformedFeeds();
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

QTEST_APPLESS_MAIN(PluginFeedMappingTest)
#include "PluginFeedMappingTest.moc"
