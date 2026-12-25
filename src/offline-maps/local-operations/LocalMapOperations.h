#pragma once

#include "offline-maps/LocalResourceOperation.h"

#include <QUrl>
#include <QVariantList>
#include <functional>
#include <memory>
#include <utility>

class LocalMapOperations
{
public:
    using LocalPath = std::function<QString(const QString &)>;
    using Guard = std::function<QString(const QUrl &)>;
    using GuardLookup = std::function<std::shared_ptr<Guard>()>;
    using Busy = std::function<bool()>;
    using Alive = std::function<bool()>;
    using Recovered = std::function<void(const LocalResourceOperation::Request &,
                                         LocalResourceOperation::Result)>;

    struct Result {
        QString error;
        bool rejected = false;
        QVariantList succeeded;
        QVariantList failures;
        QList<QUrl> changedActiveMaps;
        bool gpxChanged = false;
    };

    LocalMapOperations(QString directory, LocalPath localPath, GuardLookup guard,
                       Busy busy, Alive alive, Recovered recovered);
    Result change(const QString &name, bool backedUp, LocalResourceOperation::Operation operation);
    Result change(const QVariantList &items, LocalResourceOperation::Operation operation);

private:
    bool valid(const QString &name, bool backedUp,
               LocalResourceOperation::Operation operation) const;
    QString apply(const QString &name, bool backedUp,
                  LocalResourceOperation::Operation operation);
    QUrl activeUrl(const QString &name) const;

    const QString m_directory;
    LocalPath m_localPath;
    GuardLookup m_guard;
    Busy m_busy;
    Alive m_alive;
    Recovered m_recovered;
};
