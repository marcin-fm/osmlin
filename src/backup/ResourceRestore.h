#pragma once

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <functional>

class ResourceRestore
{
public:
    struct Entry {
        QString source;
        QString path;
    };
    ResourceRestore(QString journal, QString mapDirectory, QString styleDirectory);

    QString restore(const QList<Entry> &styles, const QList<Entry> &maps,
                    const std::function<bool()> &rollbackOtherChanges);
    static bool recover(const QString &journal, const QString &mapDirectory, const QString &styleDirectory);

private:
    enum class BeginResult { Started, RecoveryRequired, Failed };
    BeginResult begin(const QList<QPair<QString, QString>> &styles,
                      const QList<QPair<QString, QString>> &maps);
    bool installStyle(const QString &source, const QString &name);
    bool installMap(const QString &source, const QString &name);
    bool rollback();
    bool finishRollback();
    bool complete();

    bool install(const QString &source, const QString &directory, const QString &name, QStringList &installed);

    QString m_journal;
    QString m_mapDirectory;
    QString m_styleDirectory;
    QStringList m_installedMaps;
    QStringList m_installedStyles;
    bool m_journalActive = false;
};
