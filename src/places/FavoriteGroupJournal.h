#pragma once

#include <QList>
#include <QPair>
#include <QStringList>

#include <optional>

class FavoriteGroupJournal
{
public:
    using Changes = QList<QPair<QString, QString>>;

    struct Replay
    {
        QStringList groups;
        int revision = 0;
    };

    static Changes decode(const QString &encoded);
    static QString append(const QString &encoded, const QString &oldName,
                          const std::optional<QString> &newName);
    static Replay replay(QStringList groups, const Changes &changes, int revision);
};
