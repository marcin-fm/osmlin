#include <OsmAndCore/QtExtensions.h>

#include "offline-maps/MapDownloads.h"
#include "offline-maps/LocalResourceOperation.h"

#include <QPointer>
#include <utility>

void MapDownloads::changeLocalMap(const QString &name, bool backedUp, LocalOperation operation)
{
    if (!m_activity.isEmpty() || downloadConfirmationPending())
        return;

    QPointer<MapDownloads> guard(this);
    const auto result = localMapOperations().change(name, backedUp,
        static_cast<LocalResourceOperation::Operation>(operation));
    if (!guard || result.rejected)
        return;
    m_error = result.error;
    if (m_error.isEmpty()) {
        publishLocalOperations(result.changedActiveMaps, operation, result.gpxChanged);
        if (!guard)
            return;
    }
    emit stateChanged();
}

LocalMapOperations MapDownloads::localMapOperations()
{
    QPointer<MapDownloads> guard(this);
    return LocalMapOperations(m_directory,
        [this](const QString &name) {
            return localPath({{}, {}, name, 0, 0, 0, MapCatalog::fileType(name)});
        },
        [this] { return m_localOperationGuard; },
        [this] { return !m_activity.isEmpty() || downloadConfirmationPending(); },
        [guard] { return !guard.isNull(); },
        [this, guard](const LocalResourceOperation::Request &request, LocalResourceOperation::Result result) {
            if (result.recovery == LocalResourceOperation::Recovered) {
                emit localOperationsRefreshing();
                if (!guard) return;
                if (request.operation == LocalResourceOperation::Restore)
                    emit mapInstalled(QUrl::fromLocalFile(request.activePath));
                else if (!request.backedUp)
                    emit mapRemoved(QUrl::fromLocalFile(request.activePath));
                if (!guard) return;
                emit gpxMetadataChanged();
            } else if (result.recovery == LocalResourceOperation::MetadataOnly) {
                emit gpxMetadataChanged();
            }
            if (!guard) return;
            if (result.error.isEmpty() && request.operation == LocalResourceOperation::Delete
                && m_downloadCatalog.hasPlugins() && request.type == MapCatalog::Type::Voice)
                rebuildCatalog();
        });
}

void MapDownloads::setLocalOperationGuard(std::function<QString(const QUrl &)> guard)
{
    m_localOperationGuard = guard ? std::make_shared<LocalMapOperations::Guard>(std::move(guard)) : nullptr;
}

void MapDownloads::setWeatherReplacementHooks(std::function<StagedValidator(const QUrl &)> begin,
                                               std::function<void(bool)> finish)
{
    m_beginWeatherReplacement = std::move(begin);
    m_finishWeatherReplacement = std::move(finish);
}

void MapDownloads::publishLocalOperations(const QList<QUrl> &changedActiveMaps, LocalOperation operation, bool gpxChanged)
{
    QPointer<MapDownloads> guard(this);
    checkInstalledMaps();
    if (!guard) return;
    if (gpxChanged) {
        emit localOperationsRefreshing();
        if (!guard) return;
    }
    for (const auto &url : changedActiveMaps) {
        if (operation == Restore)
            emit mapInstalled(url);
        else
            emit mapRemoved(url);
        if (!guard) return;
    }
    if (gpxChanged) {
        emit gpxMetadataChanged();
        if (!guard) return;
    }
    refreshLiveMaps();
}

QVariantMap MapDownloads::changeLocalMaps(const QVariantList &items, LocalOperation operation)
{
    QPointer<MapDownloads> guard(this);
    const auto result = localMapOperations().change(items,
        static_cast<LocalResourceOperation::Operation>(operation));
    if (guard && !result.succeeded.isEmpty()) {
        m_error.clear();
        publishLocalOperations(result.changedActiveMaps, operation, result.gpxChanged);
        if (guard)
            emit stateChanged();
    }
    return {{QStringLiteral("succeeded"), result.succeeded}, {QStringLiteral("failures"), result.failures}};
}
