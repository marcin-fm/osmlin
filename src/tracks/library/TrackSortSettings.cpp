#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaEnum>
#include <QSettings>

#include <utility>

namespace {
const auto sortModeKey = QStringLiteral("sortMode");

QString smartSortKey(Tracks::SortScope scope, const QString &organization, const QString &group)
{
    const auto scopeKey = QString::fromLatin1(QMetaEnum::fromType<Tracks::SortScope>().valueToKey(int(scope)));
    if (group.isEmpty())
        return scopeKey;
    // Include the organizer type; the same key can identify unrelated groups.
    return QString::fromUtf8(QJsonDocument(QJsonArray{scopeKey, organization, group}).toJson(QJsonDocument::Compact));
}

}

std::optional<Tracks::SortMode> Tracks::decodeSortMode(const QByteArray &key, SortScope scope)
{
    bool valid = false;
    const int mode = QMetaEnum::fromType<SortMode>().keyToValue(key.constData(), &valid);
    if (valid && isSortModeAllowed(SortMode(mode), scope))
        return SortMode(mode);
    return {};
}

void Tracks::loadSortSettings(const QSettings &selection)
{
    const auto mode = decodeSortMode(selection.value(sortModeKey).toByteArray(), SortScope::Tracks);
    if (mode)
        m_sortMode = *mode;
    const auto folderModes = selection.value(QStringLiteral("folderSortModes")).toMap();
    for (auto it = folderModes.cbegin(); it != folderModes.cend(); ++it) {
        const auto folderMode = decodeSortMode(it.value().toByteArray(), SortScope::Tracks);
        if (folderMode)
            m_folderSortModes.insert(it.key(), *folderMode);
    }
}

void Tracks::writeFolderSortSettings(QSettings &selection) const
{
    QVariantMap folderSortModes;
    const auto sortEnum = QMetaEnum::fromType<SortMode>();
    for (auto it = m_folderSortModes.cbegin(); it != m_folderSortModes.cend(); ++it)
        folderSortModes.insert(it.key(), QString::fromLatin1(sortEnum.valueToKey(it.value())));
    selection.setValue(QStringLiteral("folderSortModes"), folderSortModes);
}

bool Tracks::setSortMode(SortMode mode)
{
    if (!isSortModeAllowed(mode, SortScope::Tracks))
        return false;
    if (mode == m_sortMode) {
        setError({});
        return true;
    }
    if (!QDir().mkpath(m_directory)) {
        setError(tr("Could not save track settings."));
        return false;
    }
    QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    const auto key = QMetaEnum::fromType<SortMode>().valueToKey(mode);
    selection.setValue(sortModeKey, QString::fromLatin1(key));
    selection.sync();
    if (selection.status() != QSettings::NoError) {
        setError(tr("Could not save track settings."));
        return false;
    }
    m_sortMode = mode;
    setError({});
    emit sortModeChanged();
    return true;
}

Tracks::SortMode Tracks::folderSortMode(const QString &folder) const
{
    return folder.isEmpty() ? sortMode() : m_folderSortModes.value(folder, defaultSortMode(folder, SortScope::Tracks));
}

bool Tracks::setFolderSortMode(const QString &folder, SortMode mode)
{
    if (folder.isEmpty())
        return setSortMode(mode);
    if (folderPath(folder).isEmpty() || !isSortModeAllowed(mode, SortScope::Tracks)) {
        setError(tr("Choose an existing track folder and sort order."));
        return false;
    }
    const auto saved = m_folderSortModes;
    m_folderSortModes.insert(folder, mode);
    return commitFolderSortModes(saved);
}

bool Tracks::setSubfolderSortMode(const QString &folder, SortMode mode)
{
    if (!isSortModeAllowed(mode, SortScope::Tracks) || (!folder.isEmpty() && folderPath(folder).isEmpty())) {
        setError(tr("Choose an existing track folder and sort order."));
        return false;
    }
    const auto saved = m_folderSortModes;
    for (const auto &child : std::as_const(m_folders)) {
        if (folder.isEmpty() || child.startsWith(folder + u'/'))
            m_folderSortModes.insert(child, mode);
    }
    return commitFolderSortModes(saved);
}

bool Tracks::commitFolderSortModes(const QMap<QString, SortMode> &saved)
{
    saveSettings();
    if (!m_error.isEmpty()) {
        m_folderSortModes = saved;
        return false;
    }
    emit sortModeChanged();
    return true;
}

bool Tracks::isSortModeAllowed(SortMode mode, SortScope scope)
{
    switch (scope) {
    case SortScope::Tracks:
        return mode >= Nearest && mode <= DurationAscending;
    case SortScope::OrganizedByName:
        return mode == NameAscending || mode == NameDescending;
    case SortScope::OrganizedByValue:
        return mode == ValueAscending || mode == ValueDescending;
    }
    return false;
}

Tracks::SortMode Tracks::defaultSortMode(const QString &folder, SortScope scope)
{
    if (scope == SortScope::OrganizedByValue)
        return ValueAscending;
    if (scope == SortScope::Tracks && (folder.isEmpty() || folder == u"rec" || folder == u"import"))
        return LastModified;
    return NameAscending;
}

Tracks::SortMode Tracks::smartSortMode(const QString &folder, SortScope scope, const QString &organization,
                                      const QString &group) const
{
    const auto key = smartSortKey(scope, organization, group);
    const auto saved = m_smartFolders.sortMode(folder, key).toLatin1();
    return decodeSortMode(saved, scope).value_or(defaultSortMode(folder, scope));
}

bool Tracks::setSmartSortMode(const QString &folder, SortScope scope, const QString &organization,
                             const QString &group, SortMode mode)
{
    if (!isSortModeAllowed(mode, scope)) {
        setError(tr("Choose a sort order available for this folder."));
        return false;
    }
    const auto key = smartSortKey(scope, organization, group);
    const auto modeKey = QString::fromLatin1(QMetaEnum::fromType<SortMode>().valueToKey(mode));
    if (!m_smartFolders.setSortMode(folder, key, modeKey)) {
        setError(m_smartFolders.error());
        return false;
    }
    setError({});
    emit sortModeChanged();
    return true;
}
