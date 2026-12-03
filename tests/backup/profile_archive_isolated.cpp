#include "backup/ProfileArchive.h"
#include <QCoreApplication>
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
    return 0;
}
