#pragma once

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace BackupMetadata {

inline bool read(const QString &path, QJsonObject &metadata, bool missingIsEmpty, qint64 maxBytes)
{
    if (missingIsEmpty && (path.isEmpty() || !QFileInfo::exists(path)))
        return true;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes)
        return false;
    const auto json = QJsonDocument::fromJson(file.readAll());
    if (!json.isObject())
        return false;
    metadata = json.object();
    return true;
}

inline bool write(const QString &path, const QJsonObject &metadata, qint64 maxBytes)
{
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    const auto data = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
    if (data.size() > maxBytes)
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

inline QString fileDigest(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) ? QString::fromLatin1(hash.result().toHex()) : QString();
}

}
