#include "CloudRemoteFiles.h"

#include "CloudInventory.h"
#include "../CloudGpx.h"
#include "../CloudBackup.h"
#include "../PlaceBackup.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>

bool CloudRemoteFiles::canRestore(const QVariantMap &version, bool signedIn, bool hasBackup,
                                  bool searchHistory, bool navigationHistory) const
{
    const auto type = version.value(QStringLiteral("type")).toString();
    const auto name = version.value(QStringLiteral("name")).toString();
    return hasBackup && signedIn
        && (((type == u"GPX" || type == u"FAVOURITES") && CloudGpx::validPath(name))
            || (type == u"SEARCH_HISTORY" && name == u"search_history.json" && searchHistory)
            || (type == u"NAVIGATION_HISTORY" && name == u"navigation_history.json" && navigationHistory))
        && !version.value(QStringLiteral("deleted")).toBool();
}

QVariantMap CloudRemoteFiles::deleteVersion(const QVariantMap &version, bool signedIn) const
{
    if (!signedIn)
        return {};
    const auto row = m_inventory.knownVersion(version);
    return row.isEmpty() || row.value(QStringLiteral("deleted")).toBool() ? QVariantMap{} : row;
}

QVariantMap CloudRemoteFiles::restoreFromTrash(const QVariantMap &version, bool signedIn) const
{
    const auto row = m_inventory.knownVersion(version);
    if (!signedIn || row.isEmpty() || !row.value(QStringLiteral("deleted")).toBool()
        || !row.value(QStringLiteral("current")).toBool() || row.value(QStringLiteral("metadata")).toBool()
        || !m_inventory.hasEarlierLiveVersion(row))
        return {};
    return row;
}

QVariantMap CloudRemoteFiles::moveToTrash(const QVariantMap &version, bool signedIn) const
{
    const auto row = m_inventory.knownVersion(version);
    if (!signedIn || row.isEmpty() || row.value(QStringLiteral("deleted")).toBool()
        || row.value(QStringLiteral("metadata")).toBool() || !m_inventory.isLatestLiveVersion(row))
        return {};
    return row;
}

QString CloudRemoteFiles::trashInfoName(const QVariantMap &row) const
{
    return m_inventory.latestAppearanceVersion(row) > 0
        ? row.value(QStringLiteral("name")).toString() + QStringLiteral(".info") : QString();
}

QString CloudRemoteFiles::deletionAge(qint64 deletedAt, qint64 now)
{
    if (deletedAt <= 0)
        return {};

    constexpr auto secondsPerHour = 3600;
    constexpr auto secondsPerDay = 24 * secondsPerHour;
    const auto seconds = now > deletedAt ? (now - deletedAt) / 1000 : 0;
    const auto date = QDateTime::fromMSecsSinceEpoch(deletedAt);
    const QLocale locale;
    if (seconds > 2 * secondsPerDay)
        return locale.toString(date, QStringLiteral("MMM d, HH:mm"));
    if (seconds > secondsPerDay)
        return QCoreApplication::translate("CloudBackup", "Yesterday, %1").arg(locale.toString(date.time(), QStringLiteral("HH:mm")));

    const auto hours = seconds / secondsPerHour;
    const auto minutes = (seconds / 60) % 60;
    if (hours > 0 && minutes > 0)
        return QCoreApplication::translate("CloudBackup", "%1 hr %2 min ago").arg(locale.toString(hours), locale.toString(minutes));
    if (hours > 0)
        return QCoreApplication::translate("CloudBackup", "%1 hr ago").arg(locale.toString(hours));
    if (minutes > 0)
        return QCoreApplication::translate("CloudBackup", "%1 min ago").arg(locale.toString(minutes));
    return QCoreApplication::translate("CloudBackup", "<%1 min ago").arg(locale.toString(1));
}

bool CloudBackup::canRestore(const QVariantMap &version) const
{
    return CloudRemoteFiles(m_inventory).canRestore(version, m_state == SignedIn, bool(m_backup),
        m_backup && m_backup->supportsSearchHistory(), m_backup && m_backup->supportsNavigationHistory());
}

void CloudBackup::restore(const QVariantMap &version)
{
    if (busy() || m_state != SignedIn)
        return;
    const auto row = m_inventory.knownVersion(version);
    if (!canRestore(row))
        return;
    m_restore.begin(row);
    sendDownload(DownloadFile, row.value(QStringLiteral("name")).toString(),
                 row.value(QStringLiteral("type")).toString(), row.value(QStringLiteral("updated")).toLongLong());
}

void CloudBackup::deleteVersion(const QVariantMap &version)
{
    if (busy() || m_state != SignedIn)
        return;
    const auto row = CloudRemoteFiles(m_inventory).deleteVersion(version, m_state == SignedIn);
    if (row.isEmpty())
        return;
    send(DeleteVersion, QStringLiteral("delete-file-version"),
         {{"deviceid", m_device}, {"accessToken", m_token},
          {"name", row.value(QStringLiteral("name")).toString()},
          {"type", row.value(QStringLiteral("type")).toString()},
          {"updatetime", QString::number(row.value(QStringLiteral("updated")).toLongLong())}});
}

bool CloudBackup::canRestoreFromTrash(const QVariantMap &version) const
{
    return !CloudRemoteFiles(m_inventory).restoreFromTrash(version, m_state == SignedIn).isEmpty();
}

void CloudBackup::restoreFromTrash(const QVariantMap &version)
{
    if (busy())
        return;
    const auto row = CloudRemoteFiles(m_inventory).restoreFromTrash(version, m_state == SignedIn);
    if (row.isEmpty())
        return;
    send(RestoreTrash, QStringLiteral("delete-file-version"),
         {{"deviceid", m_device}, {"accessToken", m_token},
          {"name", row.value(QStringLiteral("name")).toString()},
          {"type", row.value(QStringLiteral("type")).toString()},
          {"updatetime", QString::number(row.value(QStringLiteral("updated")).toLongLong())}});
}

bool CloudBackup::canMoveToTrash(const QVariantMap &version) const
{
    return !CloudRemoteFiles(m_inventory).moveToTrash(version, m_state == SignedIn).isEmpty();
}

QString CloudBackup::trashDeletionAge(qint64 deletedAt, qint64 now)
{
    return CloudRemoteFiles::deletionAge(deletedAt, now);
}

QString CloudBackup::trashDeletionDescription(qint64 deletedAt, qint64 now) const
{
    const auto age = trashDeletionAge(deletedAt, now);
    return age.isEmpty() ? QString() : tr("Deleted: %1").arg(age);
}

void CloudBackup::moveToTrash(const QVariantMap &version)
{
    if (busy())
        return;
    const CloudRemoteFiles remoteFiles(m_inventory);
    const auto row = remoteFiles.moveToTrash(version, m_state == SignedIn);
    if (row.isEmpty())
        return;
    m_trashInfoName = remoteFiles.trashInfoName(row);
    send(TrashFile, QStringLiteral("delete-file"),
         {{"deviceid", m_device}, {"accessToken", m_token},
          {"name", row.value(QStringLiteral("name")).toString()},
          {"type", row.value(QStringLiteral("type")).toString()}});
}
