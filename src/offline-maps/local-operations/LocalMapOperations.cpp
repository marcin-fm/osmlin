#include "LocalMapOperations.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

LocalMapOperations::LocalMapOperations(QString directory, LocalPath localPath, GuardLookup guard,
                                       Busy busy, Alive alive, Recovered recovered)
    : m_directory(std::move(directory)), m_localPath(std::move(localPath)),
      m_guard(std::move(guard)), m_busy(std::move(busy)), m_alive(std::move(alive)),
      m_recovered(std::move(recovered))
{
}

bool LocalMapOperations::valid(const QString &name, bool backedUp,
                               LocalResourceOperation::Operation operation) const
{
    using Operation = LocalResourceOperation::Operation;
    return QFileInfo(name).fileName() == name
        && (name.endsWith(QLatin1String(".obf"), Qt::CaseInsensitive)
            || name.endsWith(QLatin1String(".stardb"), Qt::CaseInsensitive)
            || name.endsWith(QLatin1String(".otf"), Qt::CaseInsensitive)
            || name.endsWith(QLatin1String(".tif"), Qt::CaseInsensitive)
            || name.endsWith(QLatin1String(".gpx"), Qt::CaseInsensitive)
            || name.endsWith(QLatin1String(".tifsqlite"), Qt::CaseInsensitive)
            || name.endsWith(QLatin1String("_0.voice.zip"), Qt::CaseInsensitive)
            || name.endsWith(QLatin1String(".sqlitedb"), Qt::CaseInsensitive))
        && (operation == Operation::Delete
            || operation == (backedUp ? Operation::Restore : Operation::Backup));
}

QUrl LocalMapOperations::activeUrl(const QString &name) const
{
    return QUrl::fromLocalFile(m_localPath(name));
}

QString LocalMapOperations::apply(const QString &name, bool backedUp,
                                  LocalResourceOperation::Operation operation)
{
    const auto type = MapCatalog::fileType(name);
    const auto request = [this, &name, backedUp, operation, type] {
        return LocalResourceOperation::Request{name, backedUp, operation, type,
                                                m_directory, m_localPath(name)};
    };
    const auto preflightError = LocalResourceOperation::journalPreflight(request());
    if (!preflightError.isEmpty())
        return preflightError;
    const auto guard = m_guard();
    if (!backedUp && guard && *guard) {
        const auto error = (*guard)(activeUrl(name));
        if (!m_alive() || !error.isEmpty())
            return error;
    }
    const auto current = request();
    const auto result = LocalResourceOperation::execute(current);
    if (m_recovered)
        m_recovered(current, result);
    return result.error;
}

LocalMapOperations::Result LocalMapOperations::change(
    const QString &name, bool backedUp, LocalResourceOperation::Operation operation)
{
    Result result;
    if (m_busy() || !valid(name, backedUp, operation)) {
        result.rejected = true;
        return result;
    }
    result.error = apply(name, backedUp, operation);
    if (!m_alive())
        return result;
    if (result.error.isEmpty()) {
        if (operation == LocalResourceOperation::Restore || !backedUp)
            result.changedActiveMaps.append(activeUrl(name));
        result.gpxChanged = MapCatalog::fileType(name) == MapCatalog::Type::Gpx;
    }
    return result;
}

LocalMapOperations::Result LocalMapOperations::change(
    const QVariantList &items, LocalResourceOperation::Operation operation)
{
    using Operation = LocalResourceOperation::Operation;
    Result result;
    for (const auto &item : items) {
        const auto map = item.toMap();
        const auto name = map.value(QStringLiteral("name")).toString();
        const auto backedUp = map.value(QStringLiteral("backedUp")).toBool();
        QString error;
        if (m_busy())
            error = QCoreApplication::translate("MapDownloads", "Another map operation is in progress.");
        else if (!valid(name, backedUp, operation))
            error = QCoreApplication::translate("MapDownloads", "Invalid map or operation.");
        else
            error = apply(name, backedUp, operation);
        if (!m_alive())
            break;
        if (!error.isEmpty()) {
            result.failures.append(QVariantMap{{QStringLiteral("name"), name},
                                               {QStringLiteral("backedUp"), backedUp},
                                               {QStringLiteral("error"), error}});
            continue;
        }
        result.succeeded.append(item);
        result.gpxChanged |= MapCatalog::fileType(name) == MapCatalog::Type::Gpx;
        if (operation == Operation::Restore || !backedUp)
            result.changedActiveMaps.append(activeUrl(name));
    }
    return result;
}
