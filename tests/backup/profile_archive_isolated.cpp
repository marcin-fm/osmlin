#include "backup/ProfileArchive.h"
#include "backup/OsfArchive.h"
#include <QBuffer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

namespace {
ProfileArchive::Profile originalProfile()
{
    return {QStringLiteral("car_1"), QStringLiteral("Car copy"),
        QStringLiteral("car"), QStringLiteral("car"),
        QJsonObject{{"unsupported", QJsonObject{{"nested", true}}}, {"rotate_map", "2"}},
        QJsonObject{{"futureMode", 42}}, QJsonObject{{"futureItem", true}}};
}

void ownerRows()
{
    QTest::addColumn<QJsonValue>("owner");
    QTest::newRow("number") << QJsonValue(7);
    QTest::newRow("object") << QJsonValue(QJsonObject{});
    QTest::newRow("array") << QJsonValue(QJsonArray{});
    QTest::newRow("null") << QJsonValue(QJsonValue::Null);
}

void writeArchive(const QString &path, const QJsonArray &items,
                  const QList<QPair<QString, QByteArray>> &bodies = {})
{
    QByteArray manifest = QJsonDocument(QJsonObject{{"version", OsfArchive::manifestVersion},
                                                   {"items", items}}).toJson();
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly | QIODevice::Truncate), qPrintable(file.errorString()));
    auto writer = OsfArchive::openZipWriter(file);
    QVERIFY(writer);
    QBuffer manifestInput(&manifest);
    QVERIFY(manifestInput.open(QIODevice::ReadOnly));
    QVERIFY(OsfArchive::writeEntry(writer.get(), OsfArchive::manifestName, manifestInput));
    for (const auto &body : bodies) {
        QByteArray bytes = body.second;
        QBuffer input(&bytes);
        QVERIFY(input.open(QIODevice::ReadOnly));
        QVERIFY2(OsfArchive::writeEntry(writer.get(), body.first, input), qPrintable(body.first));
    }
    QCOMPARE(archive_write_close(writer.get()), ARCHIVE_OK);
    writer.reset();
    file.close();
}
}

class ProfileArchiveTest : public QObject
{
    Q_OBJECT
private slots:
    void roundTripsProfileAndRejectsMissingArchive();
    void inlinePreferencesOverrideBody();
    void rejectsMalformedOwner_data() { ownerRows(); }
    void rejectsMalformedOwner();
    void filtersOwnersAndRejectsMalformedMixedArchive_data() { ownerRows(); }
    void filtersOwnersAndRejectsMalformedMixedArchive();
};

void ProfileArchiveTest::roundTripsProfileAndRejectsMissingArchive()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto original = originalProfile();
    const auto path = dir.filePath(QStringLiteral("profile.osf"));
    QVERIFY(ProfileArchive::write(path, original));
    const auto result = ProfileArchive::read(path);
    QVERIFY(result);
    QCOMPARE(result->size(), 1);
    QCOMPARE(result->first().preferences, original.preferences);
    QCOMPARE(result->first().modeMetadata.value("futureMode"), QJsonValue(42));
    QVERIFY(result->first().itemMetadata.value("futureItem").toBool());
    QVERIFY(!ProfileArchive::read(dir.filePath(QStringLiteral("missing.osf"))));
}

void ProfileArchiveTest::inlinePreferencesOverrideBody()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto item = ProfileArchive::manifestItem(originalProfile());
    item.insert("prefs", QJsonObject{{"overlap", "inline"}, {"inlineOnly", true}});
    const auto path = dir.filePath(QStringLiteral("mixed.osf"));
    writeArchive(path, QJsonArray{item}, {{QStringLiteral("profile_car_1.json"), R"({"overlap":"body","bodyOnly":true})"}});
    if (QTest::currentTestFailed())
        return;
    const auto mixed = ProfileArchive::read(path);
    QVERIFY(mixed);
    QCOMPARE(mixed->size(), 1);
    QCOMPARE(mixed->first().preferences.value("overlap"), QJsonValue("inline"));
    QVERIFY(mixed->first().preferences.value("inlineOnly").toBool());
    QVERIFY(mixed->first().preferences.value("bodyOnly").toBool());
}

void ProfileArchiveTest::rejectsMalformedOwner()
{
    QFETCH(QJsonValue, owner);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto item = ProfileArchive::manifestItem(originalProfile());
    item.insert("pluginId", owner);
    const auto path = dir.filePath(QStringLiteral("invalid.osf"));
    writeArchive(path, QJsonArray{item});
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!ProfileArchive::read(path));
    QVERIFY(!ProfileArchive::read(path, QStringLiteral("plugin")));
}

void ProfileArchiveTest::filtersOwnersAndRejectsMalformedMixedArchive()
{
    QFETCH(QJsonValue, owner);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto original = originalProfile();
    auto pluginProfile = original;
    pluginProfile.id = QStringLiteral("boat_2");
    auto pluginItem = ProfileArchive::manifestItem(pluginProfile);
    pluginItem.insert("pluginId", QStringLiteral("plugin"));
    const auto validItem = ProfileArchive::manifestItem(original);
    const auto path = dir.filePath(QStringLiteral("mixed-owner.osf"));
    const QList<QPair<QString, QByteArray>> bodies{
        {QStringLiteral("profile_car_1.json"), R"({"source":"car"})"},
        {QStringLiteral("profile_boat_2.json"), R"({"source":"boat"})"}};
    writeArchive(path, QJsonArray{validItem, pluginItem}, bodies);
    if (QTest::currentTestFailed())
        return;
    const auto ownerless = ProfileArchive::read(path);
    const auto plugin = ProfileArchive::read(path, QStringLiteral("plugin"));
    QVERIFY(ownerless);
    QCOMPARE(ownerless->size(), 1);
    QCOMPARE(ownerless->first().id, original.id);
    QCOMPARE(ownerless->first().preferences.value("source"), QJsonValue("car"));
    QVERIFY(plugin);
    QCOMPARE(plugin->size(), 1);
    QCOMPARE(plugin->first().id, pluginProfile.id);
    QCOMPARE(plugin->first().preferences.value("source"), QJsonValue("boat"));
    auto malformed = pluginItem;
    malformed.insert("pluginId", owner);
    writeArchive(path, QJsonArray{validItem, malformed}, bodies);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!ProfileArchive::read(path));
    QVERIFY(!ProfileArchive::read(path, QStringLiteral("plugin")));
}

QTEST_GUILESS_MAIN(ProfileArchiveTest)
#include "profile_archive_isolated.moc"
