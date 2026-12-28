#pragma once

#include <QFileInfo>
#include <QPointF>
#include <QStringList>
#include <QUrl>

#include <utility>

// GUI-owned requests. Only Snapshot crosses to the renderer, during synchronize().
class MapOpenRequests
{
public:
    struct Snapshot {
        uint generation = 0;
        QStringList files;
        QPointF center;
        float zoom = 0;
        bool discardPrevious = false;
    };

    uint generation() const { return m_request.generation; }
    bool loading() const { return generation() != m_reported; }
    bool canRestoreRaster() const { return !loading() && m_request.zoom <= 0; }

    bool synchronize(Snapshot &renderer) const
    {
        if (renderer.generation == generation())
            return false;
        renderer = m_request;
        return true;
    }

    enum class Change { Activate, Deactivate };

    bool prepareInstalledChange(const QUrl &file, Change change, const QList<QUrl> &opened,
                                const QPointF &center, float zoom)
    {
        const bool activate = change == Change::Activate;
        auto maps = requested(opened);
        if (activate) {
            if (!maps.contains(file))
                maps.append(file);
        } else if (maps.removeAll(file) == 0 && !opened.contains(file)) {
            return false;
        }

        if (loading())
            return prepare(maps, m_request.zoom, !activate || m_request.discardPrevious);
        return prepareRestore(maps, center, zoom, !activate);
    }

    bool prepareRestore(const QList<QUrl> &urls, const QPointF &center, float zoom, bool discardPrevious = false)
    {
        m_request.center = center;
        return prepare(urls, zoom, discardPrevious);
    }

    bool prepare(const QList<QUrl> &urls, float zoom, bool discardPrevious = false)
    {
        QStringList files;
        for (const auto &url : urls) {
            if (url.isLocalFile())
                files.append(QFileInfo(url.toLocalFile()).absoluteFilePath());
        }
        if (files.isEmpty() && !urls.isEmpty())
            return false;
        files.removeDuplicates();
        m_request.files = std::move(files);
        m_request.zoom = zoom;
        m_request.discardPrevious = discardPrevious;
        return true;
    }

    // Ruler clearing can emit signals between preparing the files and starting the load.
    bool start()
    {
        const bool alreadyLoading = loading();
        ++m_request.generation;
        return !alreadyLoading;
    }

    bool acknowledge()
    {
        const bool wasLoading = loading();
        m_reported = generation();
        return wasLoading;
    }

private:
    QList<QUrl> requested(const QList<QUrl> &opened) const
    {
        if (!loading())
            return opened;
        QList<QUrl> maps;
        for (const auto &path : m_request.files)
            maps.append(QUrl::fromLocalFile(path));
        return maps;
    }

    Snapshot m_request;
    uint m_reported = 0;
};
