#include <OsmAndCore/QtExtensions.h>

#include "RegionBoundaryDownload.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryFile>

#include <OsmAndCore/WorldRegion.h>
#include <OsmAndCore/WorldRegions.h>

RegionBoundaryDownload::RegionBoundaryDownload(QObject *parent)
    : QObject(parent)
{
    m_network.setTransferTimeout(30000);
}

void RegionBoundaryDownload::start(const QUrl &url, const QString &destination)
{
    if (m_reply)
        return;
    m_data.clear();
    m_error.clear();
    m_cancelled = false;
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    m_reply = m_network.get(request);
    auto *reply = m_reply;
    connect(reply, &QIODevice::readyRead, this, [this, reply] {
        constexpr qsizetype limit = 32 * 1024 * 1024;
        if (reply->bytesAvailable() > limit - m_data.size()) {
            m_error = QCoreApplication::translate("MapDownloads", "Region data exceeds the download size limit.");
            reply->abort();
            return;
        }
        m_data += reply->readAll();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, destination] {
        finish(reply, destination);
    });
    emit changed();
}

void RegionBoundaryDownload::cancel()
{
    if (!m_reply || m_finalizing)
        return;
    m_cancelled = true;
    m_reply->abort();
}

void RegionBoundaryDownload::finish(QNetworkReply *reply, const QString &destination)
{
    if (m_reply != reply)
        return;
    if (!m_cancelled && m_error.isEmpty() && reply->error() != QNetworkReply::NoError)
        m_error = reply->errorString();
    constexpr qsizetype maxSize = 32 * 1024 * 1024;
    if (!m_cancelled && m_error.isEmpty()) {
        const auto remaining = reply->readAll();
        if (remaining.size() > maxSize - m_data.size())
            m_error = QCoreApplication::translate("MapDownloads", "Region data exceeds the download size limit.");
        else
            m_data += remaining;
    }

    if (!m_cancelled && m_error.isEmpty()) {
        const auto directory = QFileInfo(destination).absolutePath();
        QTemporaryFile staged(QDir(directory).filePath(".regions-XXXXXX"));
        if (!QDir().mkpath(directory) || !staged.open()
            || staged.write(m_data) != m_data.size() || !staged.flush()) {
            m_error = QCoreApplication::translate("MapDownloads", "Could not stage region data.");
        } else {
            QList<std::shared_ptr<const OsmAnd::WorldRegion>> regions;
            const bool parsed = OsmAnd::WorldRegions(staged.fileName()).loadWorldRegions(&regions);
            bool usable = false;
            for (const auto &region : regions) {
                if (!region->regionMap || region->downloadName.trimmed().isEmpty())
                    continue;
                if (region->polygon.size() >= 3) {
                    usable = true;
                    break;
                }
                for (const auto &polygon : region->additionalPolygons) {
                    if (polygon.size() >= 3) {
                        usable = true;
                        break;
                    }
                }
                if (usable)
                    break;
            }
            if (!parsed || !usable) {
                m_error = QCoreApplication::translate("MapDownloads", "Downloaded region data is invalid.");
            } else {
                QSaveFile output(destination);
                if (!output.open(QIODevice::WriteOnly)
                    || output.write(m_data) != m_data.size() || !output.commit())
                    m_error = QCoreApplication::translate("MapDownloads", "Could not install region data.");
            }
        }
    }

    const bool installed = !m_cancelled && m_error.isEmpty();
    if (m_cancelled)
        m_error.clear();
    m_finalizing = true;
    QPointer<RegionBoundaryDownload> guard(this);
    if (installed) {
        emit this->installed();
        if (!guard)
            return;
    }
    m_data.clear();
    m_reply = nullptr;
    reply->deleteLater();
    m_cancelled = false;
    m_finalizing = false;
    emit changed();
}
