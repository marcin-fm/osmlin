#include <OsmAndCore/QtExtensions.h>

#include "ResourceRestore.h"
#include "OsfArchive.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTemporaryFile>

#include <utility>

namespace {
bool readMetadata(const QString &path, QJsonObject &metadata)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > OsfArchive::maxManifestBytes)
        return false;
    const auto json = QJsonDocument::fromJson(file.readAll());
    if (!json.isObject())
        return false;
    metadata = json.object();
    return true;
}

bool writeMetadata(const QString &path, const QJsonObject &metadata)
{
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    const auto data = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
    if (data.size() > OsfArchive::maxManifestBytes)
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QString fileDigest(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) ? QString::fromLatin1(hash.result().toHex()) : QString();
}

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

ResourceRestore::BeginResult ResourceRestore::begin(const QList<QPair<QString, QString>> &styles,
                                                     const QList<QPair<QString, QString>> &maps)
{
    if (m_journal.isEmpty())
        return BeginResult::Started;
    if (QFileInfo(m_journal).isSymLink() || QFileInfo::exists(m_journal))
        return BeginResult::RecoveryRequired;
    QJsonArray resources;
    for (const auto &[source, name] : styles)
        resources.append(QJsonObject{{"kind", "style"}, {"name", name}, {"sha256", fileDigest(source)}});
    for (const auto &[source, name] : maps)
        resources.append(QJsonObject{{"kind", "map"}, {"name", name}, {"sha256", fileDigest(source)}});
    for (const auto &resource : std::as_const(resources)) {
        if (resource.toObject().value(QStringLiteral("sha256")).toString().size() != 64)
            return BeginResult::Failed;
    }
    if (!writeMetadata(m_journal, QJsonObject{{"version", 1}, {"resources", resources}}))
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
    if (!readMetadata(journal, data) || data.value(QStringLiteral("version")).toInt() != 1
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
        if (target.isSymLink() || (target.exists() && (!target.isFile() || fileDigest(target.filePath()) != digest)))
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
