#include "CloudSyncPreferences.h"
#include "CloudSyncSchedule.h"

#include <QCryptographicHash>
#include <QSettings>

CloudSyncPreferences::CloudSyncPreferences(QSettings &settings, const QString &email, CloudSyncSchedule &schedule)
    : m_settings(settings), m_email(email), m_schedule(schedule)
{
}

QString CloudSyncPreferences::key() const
{
    return QStringLiteral("cloud/sync/") + QString::fromLatin1(
        QCryptographicHash::hash(m_email.toCaseFolded().toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool CloudSyncPreferences::autoSync() const
{
    const auto setting = key() + "/enabled";
    return !m_pending.contains(setting) && m_settings.value(setting, false).toBool();
}

bool CloudSyncPreferences::supportedCategory(const QString &type)
{
    return type == u"GPX" || type == u"FAVOURITES" || type == u"SEARCH_HISTORY" || type == u"NAVIGATION_HISTORY";
}

bool CloudSyncPreferences::categoryEnabled(const QString &type) const
{
    const auto setting = key() + "/categories/" + type;
    return supportedCategory(type) && !m_pending.contains(setting) && m_settings.value(setting, false).toBool();
}

QString CloudSyncPreferences::settingFor(const QString &type) const
{
    if (type.isEmpty())
        return key() + "/enabled";
    return supportedCategory(type) ? key() + "/categories/" + type : QString();
}

void CloudSyncPreferences::accountChanged()
{
    m_actionToken = QUuid::createUuid().toString();
    m_error.clear();
}

QString CloudSyncPreferences::pendingToken(const QString &type) const
{
    const auto request = m_pending.value(settingFor(type));
    return request.isEmpty() ? QString() : m_actionToken + request;
}

bool CloudSyncPreferences::retryOff(const QString &type, const QString &token)
{
    if (token.isEmpty() || token != pendingToken(type))
        return false;
    const auto setting = settingFor(type);
    // Never use the cached value as confirmation. Another settings handle
    // may already have flushed the failed write, or may still see it only in memory.
    QSettings writer(m_settings.fileName(), m_settings.format());
    writer.setFallbacksEnabled(false);
    writer.setValue(setting, false);
    writer.sync();
    if (token != pendingToken(type) || setting != settingFor(type))
        return false;
    m_actionToken = QUuid::createUuid().toString();
    if (writer.status() != QSettings::NoError)
        return false;
    m_pending.remove(setting);
    m_error.clear();
    return true;
}

void CloudSyncPreferences::save(const QString &setting, bool enabled, const QString &errorMessage)
{
    // QSettings retains its first error. A fresh handle permits retry.
    QSettings settings(m_settings.fileName(), m_settings.format());
    settings.setFallbacksEnabled(false);
    const auto previous = settings.value(setting);
    settings.setValue(setting, enabled);
    settings.sync();
    if (settings.status() == QSettings::NoError) {
        m_error.clear();
        return;
    }
    // Failed opt-in is rolled back; failed opt-out remains effective in-process.
    if (enabled) {
        if (previous.isValid())
            settings.setValue(setting, previous);
        else
            settings.remove(setting);
    } else {
        m_pending.insert(setting, QUuid::createUuid().toString());
    }
    m_error = errorMessage;
}

bool CloudSyncPreferences::setCategory(const QString &type, bool enabled, bool uploading,
                                       const QString &uploadType, const QString &errorMessage)
{
    if (!supportedCategory(type) || !pendingToken(type).isEmpty())
        return false;
    save(key() + "/categories/" + type, enabled, errorMessage);
    if (!enabled) {
        if (type == m_preparingCategory)
            ++m_categoryConsent;
        if (uploading && type == uploadType)
            m_uploadCategoryRevoked = true;
    }
    return true;
}

void CloudSyncPreferences::setAutoSync(bool enabled, bool uploading, bool conflictUploadStarted,
                                       const QString &errorMessage)
{
    if (!pendingToken({}).isEmpty())
        return;
    save(key() + "/enabled", enabled, errorMessage);
    if (!autoSync()) {
        ++m_consent;
        m_schedule.cancel();
        if (uploading && !conflictUploadStarted)
            m_uploadAutoSyncRevoked = true;
    }
}

bool CloudSyncPreferences::pauseForCloudRestore()
{
    // This is a durable prerequisite to replacement, not a user preference
    // notification or a new consent generation.
    m_settings.setValue(key() + "/enabled", false);
    m_settings.sync();
    return m_settings.status() == QSettings::NoError;
}

CloudSyncPreferences::Preparation CloudSyncPreferences::beginPreparation(const QString &type)
{
    Preparation preparation{m_generation, m_consent, m_categoryConsent, m_preparingCategory};
    m_preparingCategory = type;
    return preparation;
}

void CloudSyncPreferences::endPreparation(const Preparation &preparation)
{
    m_preparingCategory = preparation.previousCategory;
}

bool CloudSyncPreferences::current(const Preparation &preparation) const
{
    return preparation.generation == m_generation && preparation.consent == m_consent
        && preparation.categoryConsent == m_categoryConsent;
}

void CloudSyncPreferences::beginUpload()
{
    m_uploadCategoryRevoked = false;
    m_uploadAutoSyncRevoked = false;
}
