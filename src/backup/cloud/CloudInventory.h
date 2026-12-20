#pragma once

#include <QJsonObject>
#include <QVariantList>

namespace CloudJsonFields {
qint64 integerField(const QJsonValue &value, bool &valid);
QString stringField(const QJsonValue &value);
}

class CloudInventory {
public:
enum class Status { Valid, Malformed, Ambiguous };
struct Result {
    Status status = Status::Malformed;
    QVariantList files;
    qint64 lastBackupTime = 0;
};
Status refresh(const QJsonObject &body);
void clear();
QVariantList files() const { return m_files; }
qint64 lastBackupTime() const { return m_lastBackupTime; }
qint64 currentVersion(const QString &type, const QString &name) const;
QVariantMap currentRow(const QString &type, const QString &name) const;
QVariantMap knownVersion(const QVariantMap &version) const;
bool hasEarlierLiveVersion(const QVariantMap &row) const;
bool isLatestLiveVersion(const QVariantMap &row) const;
qint64 latestAppearanceVersion(const QVariantMap &track) const;
private:
static Result parse(const QJsonObject &body);
QVariantList m_files;
qint64 m_lastBackupTime = 0;
};
