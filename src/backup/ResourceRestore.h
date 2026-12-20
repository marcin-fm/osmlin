#pragma once

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

class ResourceRestore
{
public:
    enum class BeginResult { Started, RecoveryRequired, Failed };
    ResourceRestore(QString journal, QString mapDirectory, QString styleDirectory);

    BeginResult begin(const QList<QPair<QString, QString>> &styles,
                      const QList<QPair<QString, QString>> &maps);
    bool installStyle(const QString &source, const QString &name);
    bool installMap(const QString &source, const QString &name);
    bool rollback();
    bool finishRollback();
    bool complete();

    static bool recover(const QString &journal, const QString &mapDirectory, const QString &styleDirectory);

private:
    bool install(const QString &source, const QString &directory, const QString &name, QStringList &installed);

    QString m_journal;
    QString m_mapDirectory;
    QString m_styleDirectory;
    QStringList m_installedMaps;
    QStringList m_installedStyles;
    bool m_journalActive = false;
};
