#include <OsmAndCore/QtExtensions.h>

#include "ResourceRestore.h"
#include "BackupMetadata.h"
#include "OsfArchive.h"

#include <QDir>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryFile>

#include <utility>

namespace {
bool installFile(const QString &source, const QString &target)
{
    QTemporaryFile temporary(QFileInfo(target).absolutePath() + QStringLiteral("/.osf-resource-XXXXXX"));
    if (!temporary.open())
        return false;
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly))
        return false;
    while (!input.atEnd()) {
        const auto bytes = input.read(1024 * 1024);
        if (bytes.isEmpty() || temporary.write(bytes) != bytes.size())
            return false;
    }
    if (!temporary.flush())
        return false;
    temporary.close();
    if (!temporary.rename(target))
        return false;
    temporary.setAutoRemove(false);
    return true;
}
}

ResourceRestore::ResourceRestore(QString journal, QString mapDirectory, QString styleDirectory)
    : m_journal(std::move(journal)), m_mapDirectory(std::move(mapDirectory)),
      m_styleDirectory(std::move(styleDirectory))
{
}

QString ResourceRestore::restore(const QList<Entry> &styles, const QList<Entry> &maps,
                                 const std::function<bool()> &rollbackOtherChanges)
{
    QList<QPair<QString, QString>> styleEntries;
    QList<QPair<QString, QString>> mapEntries;
    for (const auto &entry : styles)
        styleEntries.append({entry.source, QFileInfo(entry.path).fileName()});
    for (const auto &entry : maps)
        mapEntries.append({entry.source, QFileInfo(entry.path).fileName()});
    const auto started = begin(styleEntries, mapEntries);
    if (started == BeginResult::RecoveryRequired)
        return QCoreApplication::translate("PlaceBackup", "An interrupted resource restore requires recovery.");
    if (started == BeginResult::Failed)
        return QCoreApplication::translate("PlaceBackup", "Could not prepare resource recovery.");

    const auto fail = [&](const QString &error) {
        bool removed = rollback();
        removed = rollbackOtherChanges() && removed;
        if (removed)
            removed = finishRollback();
        return removed ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back.");
    };
    if (!styles.isEmpty() && !QDir().mkpath(m_styleDirectory))
        return fail(QCoreApplication::translate("PlaceBackup", "Could not create the map styles directory."));
    for (const auto &entry : styles) {
        if (!installStyle(entry.source, QFileInfo(entry.path).fileName()))
            return fail(QCoreApplication::translate("PlaceBackup", "Could not save map styles."));
    }
    if (!maps.isEmpty() && !QDir().mkpath(m_mapDirectory))
        return fail(QCoreApplication::translate("PlaceBackup", "Could not create the offline map directory."));
    for (const auto &entry : maps) {
        if (!installMap(entry.source, QFileInfo(entry.path).fileName()))
            return fail(QCoreApplication::translate("PlaceBackup", "Could not save offline map %1.").arg(entry.path));
    }
    if (!complete())
        return QCoreApplication::translate("PlaceBackup", "Could not complete resource recovery journal; restart to recover.");
    return {};
}

ResourceRestore::BeginResult ResourceRestore::begin(const QList<QPair<QString, QString>> &styles,
                                                     const QList<QPair<QString, QString>> &maps)
{
    if (m_journal.isEmpty())
        return BeginResult::Started;
    if (QFileInfo(m_journal).isSymLink() || QFileInfo::exists(m_journal))
        return BeginResult::RecoveryRequired;
    QJsonArray resources;
    for (const auto &[source, name] : styles)
        resources.append(QJsonObject{{"kind", "style"}, {"name", name}, {"sha256", BackupMetadata::fileDigest(source)}});
    for (const auto &[source, name] : maps)
        resources.append(QJsonObject{{"kind", "map"}, {"name", name}, {"sha256", BackupMetadata::fileDigest(source)}});
    for (const auto &resource : std::as_const(resources)) {
        if (resource.toObject().value(QStringLiteral("sha256")).toString().size() != 64)
            return BeginResult::Failed;
    }
    if (!BackupMetadata::write(m_journal, QJsonObject{{"version", 1}, {"resources", resources}},
                               OsfArchive::maxManifestBytes))
        return BeginResult::Failed;
    m_journalActive = true;
    return BeginResult::Started;
}

bool ResourceRestore::installStyle(const QString &source, const QString &name)
{
    return install(source, m_styleDirectory, name, m_installedStyles);
}

bool ResourceRestore::installMap(const QString &source, const QString &name)
{
    return install(source, m_mapDirectory, name, m_installedMaps);
}

bool ResourceRestore::install(const QString &source, const QString &directory, const QString &name,
                              QStringList &installed)
{
    const auto target = QDir(directory).filePath(name);
    if (!installFile(source, target))
        return false;
    installed.append(target);
    return true;
}

bool ResourceRestore::rollback()
{
    bool removed = true;
    for (const auto &file : std::as_const(m_installedMaps))
        removed = QFile::remove(file) && removed;
    for (const auto &file : std::as_const(m_installedStyles))
        removed = QFile::remove(file) && removed;
    return removed;
}

bool ResourceRestore::finishRollback()
{
    if (!m_journalActive)
        return true;
    if (!QFile::remove(m_journal))
        return false;
    m_journalActive = false;
    return true;
}

bool ResourceRestore::complete()
{
    return finishRollback();
}

bool ResourceRestore::recover(const QString &journal, const QString &mapDirectory, const QString &styleDirectory)
{
    if (QFileInfo(journal).isSymLink())
        return false;
    if (!QFileInfo::exists(journal))
        return true;
    QJsonObject data;
    if (!BackupMetadata::read(journal, data, false, OsfArchive::maxManifestBytes)
        || data.value(QStringLiteral("version")).toInt() != 1
        || !data.value(QStringLiteral("resources")).isArray())
        return false;
    for (const auto &value : data.value(QStringLiteral("resources")).toArray()) {
        const auto item = value.toObject();
        const auto kind = item.value(QStringLiteral("kind")).toString();
        const auto name = item.value(QStringLiteral("name")).toString();
        const auto digest = item.value(QStringLiteral("sha256")).toString();
        const auto dir = kind == u"map" ? mapDirectory : kind == u"style" ? styleDirectory : QString();
        if (dir.isEmpty() || QFileInfo(dir).isSymLink() || name.isEmpty() || name == u"." || name == u".."
            || name.contains(u'/') || name.contains(u'\\') || digest.size() != 64)
            return false;
        const QFileInfo target(QDir(dir).filePath(name));
        if (target.isSymLink() || (target.exists() && (!target.isFile() || BackupMetadata::fileDigest(target.filePath()) != digest)))
            return false;
    }
    for (const auto &value : data.value(QStringLiteral("resources")).toArray()) {
        const auto item = value.toObject();
        const auto dir = item.value(QStringLiteral("kind")).toString() == u"map" ? mapDirectory : styleDirectory;
        const auto path = QDir(dir).filePath(item.value(QStringLiteral("name")).toString());
        if (QFileInfo::exists(path) && !QFile::remove(path))
            return false;
    }
    return QFile::remove(journal);
}
