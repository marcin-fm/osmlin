#pragma once

#include "backup/CloudBackup.h"
#include "mapview/backup/CloudServer.h"

#include <QByteArray>

namespace CloudBackupTestSupport {
extern const QByteArray cloudInventory;
QByteArray uploadedData(const CloudServer::Request &request, const QByteArray &filename);
void prepareCloudFavoriteAutoSync(CloudBackup &cloud, const QString &email);
} // namespace CloudBackupTestSupport
