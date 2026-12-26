#include "FavoriteGroupJournal.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>

#include <utility>

FavoriteGroupJournal::Changes FavoriteGroupJournal::decode(const QString &encoded)
{
    Changes result;
    const auto changes = QJsonDocument::fromJson(QByteArray::fromBase64(encoded.toLatin1())).array();
    for (const auto &value : changes) {
        const auto change = value.toArray();
        if (change.size() == 2 && change.at(0).isString()
            && (change.at(1).isString() || change.at(1).isNull())) {
            result.append({change.at(0).toString(),
                           change.at(1).isNull() ? QString() : change.at(1).toString()});
        }
    }
    return result;
}

QString FavoriteGroupJournal::append(const QString &encoded, const QString &oldName,
                                     const std::optional<QString> &newName)
{
    auto changes = QJsonDocument::fromJson(QByteArray::fromBase64(encoded.toLatin1())).array();
    changes.append(QJsonArray{oldName, newName ? QJsonValue(*newName) : QJsonValue()});
    return QString::fromLatin1(QJsonDocument(changes).toJson(QJsonDocument::Compact).toBase64());
}

FavoriteGroupJournal::Replay FavoriteGroupJournal::replay(QStringList groups, const Changes &changes,
                                                           int revision)
{
    const auto nextRevision = qBound(0, revision, int(changes.size()));
    for (int i = nextRevision; i < changes.size(); ++i) {
        const auto &change = changes.at(i);
        const auto index = groups.indexOf(change.first);
        if (index < 0)
            continue;
        if (change.second.isNull())
            groups.removeAt(index);
        else
            groups[index] = change.second;
    }
    return {std::move(groups), int(changes.size())};
}
