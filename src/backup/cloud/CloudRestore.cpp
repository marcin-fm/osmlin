#include "CloudRestore.h"

#include "backup/CloudGpx.h"
#include "backup/PlaceBackup.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QSettings>

#include <utility>

CloudRestore::CloudRestore(QSettings &settings, QPointer<PlaceBackup> &backup, QString &error, QString &result,
                           std::function<QString()> syncKey)
    : m_settings(settings), m_backup(backup), m_error(error), m_result(result), m_syncKey(std::move(syncKey))
{
}

void CloudRestore::begin(const QVariantMap &row)
{
    m_row = row;
}

void CloudRestore::clearRow()
{
    m_row.clear();
}

void CloudRestore::clear()
{
    m_row.clear();
    m_download.clear();
}

void CloudRestore::saveDownload(QByteArray body)
{
    m_download = std::move(body);
}

QByteArray CloudRestore::takeDownload()
{
    return std::exchange(m_download, {});
}

void CloudRestore::recordManualRestore()
{
    m_settings.setValue(m_syncKey() + "/lastManualRestore", QDateTime::currentMSecsSinceEpoch());
    m_settings.sync();
    if (m_settings.status() != QSettings::NoError)
        m_error = QCoreApplication::translate("CloudBackup", "The restore succeeded, but its completion time could not be saved.");
}

void CloudRestore::complete(const QByteArray &body, const QByteArray &info, bool expectedInfo)
{
    const auto row = std::exchange(m_row, {});
    if (!m_backup) {
        m_error = QCoreApplication::translate("CloudBackup", "Local backup storage is no longer available.");
        return;
    }
    const auto name = row.value(QStringLiteral("name")).toString();
    const auto type = row.value(QStringLiteral("type")).toString();
    if (type == u"SEARCH_HISTORY" || type == u"NAVIGATION_HISTORY") {
        const bool navigation = type == u"NAVIGATION_HISTORY";
        const auto data = CloudGpx::decodeGzip(body, CloudGpx::downloadLimit);
        if (data.isEmpty())
            m_error = QCoreApplication::translate("CloudBackup", "The cloud download is not complete compressed history.");
        else if (!m_backup->importCloudHistory(data, navigation))
            m_error = m_backup->error();
        else {
            m_result = navigation ? QCoreApplication::translate("CloudBackup", "Merged navigation history from OsmAnd Cloud.")
                                  : QCoreApplication::translate("CloudBackup", "Merged search history from OsmAnd Cloud.");
            recordManualRestore();
        }
        return;
    }
    const auto appearance = expectedInfo ? CloudGpx::decodeAppearance(name, info) : std::nullopt;
    bool appearanceSaved = true;
    bool timeSaved = true;
    m_error = CloudGpx::restore(row.value(QStringLiteral("type")).toString(), name, body,
                                appearance.value_or(CloudGpx::Appearance{}), *m_backup, appearanceSaved,
                                row.value(QStringLiteral("sourceModified")).toLongLong(), timeSaved);
    if (m_error.isEmpty()) {
        m_result = expectedInfo && (!appearance || !appearanceSaved)
            ? QCoreApplication::translate("CloudBackup", "Restored the GPX track, but its appearance settings were unavailable.")
            : QCoreApplication::translate("CloudBackup", "Restored a local copy from OsmAnd Cloud.");
        if (!timeSaved)
            m_result += QCoreApplication::translate("CloudBackup", " The original modification time could not be preserved.");
        if (timeSaved && (!expectedInfo || (appearance && appearanceSaved)))
            recordManualRestore();
    }
}
