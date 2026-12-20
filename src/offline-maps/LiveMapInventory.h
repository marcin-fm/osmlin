#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

class QDir;

class LiveMapInventory
{
public:
    struct Change {
        QList<QUrl> removed;
        QList<QUrl> installed;
    };

    Change refresh(const QDir &mapsDirectory);
    QList<QUrl> files() const;
    qint64 timestampFor(const QString &baseMap, const QString &region,
                        const QDir &mapsDirectory) const;

private:
    QHash<QUrl, qint64> m_files;
};
