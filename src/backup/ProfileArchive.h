#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

#include <optional>

namespace ProfileArchive {
inline constexpr int MaxProfileIdLength = 128;
inline constexpr int MaxProfileNameLength = 256;

struct Profile {
    QString id;
    QString name;
    QString parent;
    QString routingProfile;
    QJsonObject preferences;
    QJsonObject modeMetadata;
    QJsonObject itemMetadata;
};

std::optional<QList<Profile>> read(const QString &path, const QString &pluginId = {});
QJsonObject manifestItem(const Profile &profile);
bool write(const QString &path, const Profile &profile);
}
