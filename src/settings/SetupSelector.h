#pragma once

#include "FirstSetup.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QSet>

// Read-only experiment for cold owners of an app-written generation. No
// adoption of older schemas, in-process writers, or fallback to prior files.
class SetupSelector
{
public:
    static constexpr int retainedLimit = 8;

    // Empty means recovery. The caller must keep the same setup lock.
    using Sync = std::function<bool(int)>;

    static QString selected(const FirstSetup &setup, const Sync &sync = [](int fd) { return !::fsync(fd); })
    {
        if (!setup.owned())
            return {};
        const auto bytes = setup.readRecord();
        if (!validate(setup, bytes, {}))
            return {};
        const auto active = QJsonDocument::fromJson(bytes).object().value("file").toString();
        const int dir = ::open(QFile::encodeName(setup.m_root).constData(),
                               O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
        if (dir < 0)
            return {};
        const auto close = qScopeGuard([dir] { ::close(dir); });
        if (!FirstSetup::syncFile(dir, active.toLatin1().constData())
            || !FirstSetup::syncFile(dir, "setup-v1.json") || !sync(dir))
            return {};
        return setup.readRecord() == bytes && validate(setup, bytes, {})
            ? QDir(setup.m_root).filePath(active) : QString{};
    }

private:
    friend class SyntheticMove;
    static bool validate(const FirstSetup &setup, const QByteArray &bytes, const QString &extra)
    {
        const auto object = QJsonDocument::fromJson(bytes).object();
        const auto id = object.value("id").toString();
        const auto generation = object.value("generation").toString();
        const auto active = basename(generation);
        const auto retained = object.value("retained").toArray();
        if (!uuid(id) || !uuid(generation) || id == generation || retained.size() > retainedLimit
            || object.value("state") != "completed" || object.value("file") != active)
            return {};

        const auto root = QDir(setup.m_root);
        QSet<QByteArray> names{"storage.lock", "setup-v1.json", active.toLatin1()};
        if (!extra.isEmpty()) {
            if (names.contains(extra.toLatin1()))
                return false;
            names.insert(extra.toLatin1());
        }
        for (const auto &entry : retained) {
            const auto prior = entry.toObject();
            const auto name = prior.value("file").toString();
            const auto key = name.toLatin1();
            const auto token = name.mid(9, 36);
            if (names.contains(key) || (name != "settings-v1.ini"
                && (!uuid(token) || name != basename(token))))
                return {};
            const auto digest = snapshot(root.filePath(name));
            if (digest.isEmpty() || prior != QJsonObject{{"file", name}, {"sha256", digest}})
                return {};
            names.insert(key);
        }
        if (!exactInventory(setup, names))
            return {};

        const auto data = inspectRecoverySelection(object.value("data").toObject().value("path").toString());
        const auto media = inspectRecoverySelection(object.value("media").toObject().value("path").toString());
        const bool derived = object.value("mode") == "derived";
        const QJsonObject canonical{{"id", id}, {"generation", generation}, {"file", active},
            {"retained", retained}, {"mode", derived ? "derived" : "separate"}, {"state", "completed"},
            {"data", FirstSetup::location(data)}, {"media", FirstSetup::location(media)}};
        const auto expected = derived ? data.candidate.path : QString();
        const auto file = root.filePath(active);
        if (QJsonDocument(canonical).toJson(QJsonDocument::Compact) != bytes
            || !setup.valid(data, media, expected)
            || !FirstSetup::matchesFile(file, id, data, media, derived, generation))
            return {};
        return setup.owned();
    }

    static bool uuid(const QString &value)
    {
        const QUuid id(value);
        return !id.isNull() && id.toString(QUuid::WithoutBraces) == value;
    }

    static QString basename(const QString &generation)
    {
        return "settings-" + generation + ".ini";
    }

    static QString snapshot(const QString &file)
    {
        QFile input(file);
        if (!FirstSetup::privateFile(file) || !input.open(QFile::ReadOnly)
            || input.size() <= 0 || input.size() > 16 * 1024 * 1024)
            return {};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&input) || input.error() != QFile::NoError)
            return {};
        return QString::fromLatin1(hash.result().toHex());
    }

    static bool exactInventory(const FirstSetup &setup, QSet<QByteArray> names)
    {
        if (!setup.owned())
            return false;
        DIR *dir = ::opendir(QFile::encodeName(setup.m_root).constData());
        if (!dir)
            return false;
        bool complete = false;
        for (;;) {
            errno = 0;
            const auto *entry = ::readdir(dir);
            if (!entry) {
                complete = !errno && names.isEmpty();
                break;
            }
            const QByteArray name(entry->d_name);
            if (name != "." && name != ".." && !names.remove(name))
                break;
        }
        return ::closedir(dir) == 0 && complete && setup.owned();
    }
};
