#include "backup/ProfileArchive.h"
#include "backup/OsfArchive.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    if (!dir.isValid())
        return 1;
    ProfileArchive::Profile original{QStringLiteral("car_1"), QStringLiteral("Car copy"),
        QStringLiteral("car"), QStringLiteral("car"),
        QJsonObject{{"unsupported", QJsonObject{{"nested", true}}}, {"rotate_map", "2"}},
        QJsonObject{{"futureMode", 42}}, QJsonObject{{"futureItem", true}}};
    const auto path = dir.filePath(QStringLiteral("profile.osf"));
    if (!ProfileArchive::write(path, original))
        return 2;
    const auto result = ProfileArchive::read(path);
    if (!result || result->size() != 1 || result->first().preferences != original.preferences
        || result->first().modeMetadata.value("futureMode") != 42
        || !result->first().itemMetadata.value("futureItem").toBool())
        return 3;
    if (ProfileArchive::read(dir.filePath(QStringLiteral("missing.osf"))))
        return 4;
    auto item = ProfileArchive::manifestItem(original);
    item.insert("prefs", QJsonObject{{"overlap", "inline"}, {"inlineOnly", true}});
    auto manifest = QJsonDocument(QJsonObject{{"version", OsfArchive::manifestVersion},
                                             {"items", QJsonArray{item}}}).toJson();
    QByteArray body(R"({"overlap":"body","bodyOnly":true})");
    const auto mixedPath = dir.filePath(QStringLiteral("mixed.osf"));
    QFile file(mixedPath);
    if (!file.open(QIODevice::WriteOnly))
        return 5;
    auto writer = OsfArchive::openZipWriter(file);
    QBuffer manifestInput(&manifest), bodyInput(&body);
    if (!manifestInput.open(QIODevice::ReadOnly) || !bodyInput.open(QIODevice::ReadOnly)
        || !writer || !OsfArchive::writeEntry(writer.get(), OsfArchive::manifestName, manifestInput)
        || !OsfArchive::writeEntry(writer.get(), QStringLiteral("profile_car_1.json"), bodyInput)
        || archive_write_close(writer.get()) != ARCHIVE_OK)
        return 6;
    writer.reset();
    file.close();
    const auto mixed = ProfileArchive::read(mixedPath);
    if (!mixed || mixed->size() != 1
        || mixed->first().preferences.value("overlap") != QJsonValue("inline")
        || !mixed->first().preferences.value("inlineOnly").toBool()
        || !mixed->first().preferences.value("bodyOnly").toBool())
        return 7;
    for (const QJsonValue &owner : {QJsonValue(7), QJsonValue(QJsonObject{}),
                                    QJsonValue(QJsonArray{}), QJsonValue(QJsonValue::Null)}) {
        auto item = ProfileArchive::manifestItem(original);
        item.insert("pluginId", owner);
        auto manifest = QJsonDocument(QJsonObject{{"version", OsfArchive::manifestVersion},
                                                  {"items", QJsonArray{item}}}).toJson();
        QFile file(dir.filePath(QStringLiteral("invalid.osf")));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return 5;
        auto writer = OsfArchive::openZipWriter(file);
        QBuffer input(&manifest);
        if (!input.open(QIODevice::ReadOnly) || !writer
            || !OsfArchive::writeEntry(writer.get(), OsfArchive::manifestName, input)
            || archive_write_close(writer.get()) != ARCHIVE_OK)
            return 6;
        writer.reset();
        file.close();
        if (ProfileArchive::read(file.fileName()) || ProfileArchive::read(file.fileName(), QStringLiteral("plugin")))
            return 7;
    }

    auto pluginProfile = original;
    pluginProfile.id = QStringLiteral("boat_2");
    auto pluginItem = ProfileArchive::manifestItem(pluginProfile);
    pluginItem.insert("pluginId", QStringLiteral("plugin"));
    const auto validItem = ProfileArchive::manifestItem(original);
    const QByteArray firstBody(R"({"source":"car"})");
    const QByteArray secondBody(R"({"source":"boat"})");
    const auto mixedOwnerPath = dir.filePath(QStringLiteral("mixed-owner.osf"));
    const auto writeMixedOwners = [&](const QJsonObject &second) {
        QByteArray manifestBytes = QJsonDocument(QJsonObject{{"version", OsfArchive::manifestVersion},
            {"items", QJsonArray{validItem, second}}}).toJson();
        QByteArray carBytes = firstBody;
        QByteArray boatBytes = secondBody;
        QFile archive(mixedOwnerPath);
        if (!archive.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        auto zip = OsfArchive::openZipWriter(archive);
        QBuffer manifestBuffer(&manifestBytes), carBuffer(&carBytes), boatBuffer(&boatBytes);
        if (!zip || !manifestBuffer.open(QIODevice::ReadOnly) || !carBuffer.open(QIODevice::ReadOnly)
            || !boatBuffer.open(QIODevice::ReadOnly)
            || !OsfArchive::writeEntry(zip.get(), OsfArchive::manifestName, manifestBuffer)
            || !OsfArchive::writeEntry(zip.get(), QStringLiteral("profile_car_1.json"), carBuffer)
            || !OsfArchive::writeEntry(zip.get(), QStringLiteral("profile_boat_2.json"), boatBuffer)
            || archive_write_close(zip.get()) != ARCHIVE_OK)
            return false;
        zip.reset();
        archive.close();
        return true;
    };
    for (const QJsonValue &owner : {QJsonValue(7), QJsonValue(QJsonObject{}),
                                    QJsonValue(QJsonArray{}), QJsonValue(QJsonValue::Null)}) {
        if (!writeMixedOwners(pluginItem))
            return 8;
        const auto ownerless = ProfileArchive::read(mixedOwnerPath);
        const auto plugin = ProfileArchive::read(mixedOwnerPath, QStringLiteral("plugin"));
        if (!ownerless || ownerless->size() != 1 || ownerless->first().id != original.id
            || ownerless->first().preferences.value("source") != QJsonValue("car")
            || !plugin || plugin->size() != 1 || plugin->first().id != pluginProfile.id
            || plugin->first().preferences.value("source") != QJsonValue("boat"))
            return 9;
        auto malformed = pluginItem;
        malformed.insert("pluginId", owner);
        if (!writeMixedOwners(malformed))
            return 10;
        if (ProfileArchive::read(mixedOwnerPath)
            || ProfileArchive::read(mixedOwnerPath, QStringLiteral("plugin")))
            return 11;
    }
    return 0;
}
