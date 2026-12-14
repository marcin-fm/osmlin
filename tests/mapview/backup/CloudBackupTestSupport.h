#pragma once

#include "backup/CloudBackup.h"
#include "mapview/backup/CloudServer.h"

namespace CloudBackupTestSupport {
QByteArray uploadedData(const CloudServer::Request &request, const QByteArray &filename);
void prepareCloudFavoriteAutoSync(CloudBackup &cloud, const QString &email);
} // namespace CloudBackupTestSupport
