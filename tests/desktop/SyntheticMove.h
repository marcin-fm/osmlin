#pragma once

#include "settings/SetupSelector.h"
#include "storage/StorageCopy.h"

#include <QDirIterator>
#include <dirent.h>
#include <QTemporaryDir>

// Test-only experiment. Closed synthetic payloads, cooperating owners and
// generated settings only. No adoption, general preference relocation or UI.
class SyntheticMove
{
    using Selector = SetupSelector;
    using Selection = StorageRecoverySelection;
    using Json = QJsonObject;
public:
    enum class Step {
        PendingLinked, PendingRenamed, Pending, Copying, Copied, Staged,
        BeforeProposal, ProposalLinked, ProposalSynced,
        PreparedLinked, PreparedRenamed, Prepared, Linked, BeforeSync, Switched,
        KeepLinked, KeepRenamed, Kept, BeforeRestore, RestoreLinked, RestoreRenamed, RestoreSynced
    };
    using Checkpoint = std::function<bool(Step)>;
    explicit SyntheticMove(const FirstSetup &setup) : s(setup), root(setup.m_root) {}

    bool move(const Selection &destination, bool moveMedia, const Checkpoint &checkpoint,
              const std::function<bool()> &copyCheck = {})
    {
        const auto active = Selector::selected(s);
        if (active.isEmpty())
            return false;
        const auto original = s.readRecord();
        const auto prior = QJsonDocument::fromJson(original).object();
        const auto digest = Selector::snapshot(active);
        const auto generation = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto parent = destination.candidate.path;
        const auto target = parent + "/" + generation;
        const auto data = path(prior, "data"), media = path(prior, "media");
        const auto source = moveMedia ? media : data;
        const bool derived = !moveMedia && prior.value("mode") == "derived";
        const auto proposed = Selector::basename(generation);
        const auto destinationValid = [&] {
            return recoverySelectionUnchanged(destination, inspectRecoverySelection(parent))
                && !recoveryPathsOverlap(parent, s.m_root) && !recoveryPathsOverlap(parent, data)
                && !recoveryPathsOverlap(parent, media);
        };
        if (digest.isEmpty() || prior.value("retained").toArray().size() >= Selector::retainedLimit
            || !destinationValid() || QFileInfo(target).exists() || QFileInfo(target).isSymLink()
            || !validPrior(prior, digest) || s.readRecord() != original)
            return false;

        const Json intent{{"state", "pending"}, {"previous", prior}, {"sha256", digest},
            {"generation", generation}, {"parent", FirstSetup::location(destination)},
            {"moveMedia", moveMedia}};
        const auto pending = encode(intent);
        const auto unchanged = [&](const QString &extra = {}) {
            return s.readRecord() == pending && destinationValid() && validPrior(prior, digest, extra);
        };
        if (!s.owned() || s.readRecord() != original
            || !publish({}, pending, checkpoint, Step::PendingLinked, Step::PendingRenamed)
            || !checkpoint(Step::Pending) || !unchanged()
            || !QDir(parent).mkdir(generation))
            return false;
        const auto moved = inspectRecoverySelection(target);
        const auto stillHere = [&] {
            return recoverySelectionUnchanged(moved, inspectRecoverySelection(target))
                && moved.deviceId == destination.deviceId;
        };
        const auto payload = manifest(source);
        const auto copying = [&](qint64 copied, qint64, const QString &) {
            return !copied || (checkpoint(Step::Copying) && stillHere() && unchanged());
        };
        if (payload.isEmpty() || !stillHere() || !StorageCopy::copy(source, target, copying, copyCheck).success
            || !syncTree(target) || !syncDirectory(parent) || !unchanged() || !stillHere())
            return false;

        const auto nextData = inspectRecoverySelection(moveMedia ? data : target);
        const auto nextMedia = inspectRecoverySelection(moveMedia ? target : derived ? target + "/avnotes" : media);
        const auto valid = [&] {
            return stillHere() && s.valid(nextData, nextMedia, derived ? target : QString{})
                && manifest(target) == payload && manifest(source) == payload;
        };
        if (!valid() || !checkpoint(Step::Copied) || !unchanged() || !valid())
            return false;
        const auto file = root.filePath(proposed);
        // Qt encodes this fixture in a private scratch directory. Publish
        // only a complete bounded file under the final, never-reused name.
        // Keep even interrupted staging inside the synthetic fixture.
        QTemporaryDir scratch(root.absoluteFilePath("../move-stage-XXXXXX"));
        if (!scratch.isValid())
            return false;
        const auto stage = scratch.filePath("stage.ini");
        {
            QSettings in(active, QSettings::IniFormat), out(stage, QSettings::IniFormat);
            for (const auto &key : in.allKeys())
                out.setValue(key, in.value(key));
            out.setValue("setup/generation", generation);
            out.setValue(moveMedia ? "storage/media" : "storage/data", target);
            out.setValue(moveMedia ? "storage/mediaDevice" : "storage/dataDevice", moved.candidate.device);
            out.sync();
            if (in.status() != QSettings::NoError || out.status() != QSettings::NoError)
                return false;
        }
        if (!checkpoint(Step::Staged) || !unchanged() || !valid())
            return false;
        QFile input(stage);
        if (!input.open(QFile::ReadOnly) || input.size() <= 0 || input.size() > 16 * 1024 * 1024)
            return false;
        const auto bytes = input.readAll();
        const bool complete = input.error() == QFile::NoError && bytes.size() == input.size();
        input.close();
        auto ready = intent;
        ready.insert("data", FirstSetup::location(nextData));
        ready.insert("media", FirstSetup::location(nextMedia));
        ready.insert("payload", payload);
        ready.insert("proposal", hash(bytes));
        const auto prepared = encode(ready);
        if (!complete || !scratch.remove() || !unchanged() || !valid()
            || !checkpoint(Step::BeforeProposal) || !unchanged() || !valid()
            || !publish(proposed, bytes, checkpoint, Step::ProposalLinked, Step::ProposalLinked)
            || !checkpoint(Step::ProposalSynced) || !unchanged(proposed) || !valid()
            || Selector::snapshot(file) != hash(bytes)
            || !publish({}, prepared, checkpoint, Step::PreparedLinked, Step::PreparedRenamed)
            || !checkpoint(Step::Prepared) || s.readRecord() != prepared || !destinationValid()
            || !validPrior(prior, digest, proposed) || !valid() || Selector::snapshot(file) != hash(bytes)
            || !FirstSetup::matchesFile(file, prior.value("id").toString(), nextData, nextMedia, derived, generation))
            return false;
        auto next = retain(prior, prior.value("file").toString(), digest);
        next.insert("generation", generation);
        next.insert("file", proposed);
        next.insert("mode", derived ? "derived" : "separate");
        next.insert("data", FirstSetup::location(nextData));
        next.insert("media", FirstSetup::location(nextMedia));
        const auto completed = encode(next);
        if (!s.owned() || s.readRecord() != prepared
            || !publish({}, completed, checkpoint, Step::Linked, Step::BeforeSync) || !checkpoint(Step::Switched))
            return false; // A visible switch requires a new owner to establish durability.
        return s.readRecord() == completed
            && Selector::selected(s) == file;
    }

    // Test observation only: no caller-provided inventory, prior path or digest.
    QByteArray observePending() const
    {
        const auto bytes = s.readRecord();
        const auto intent = QJsonDocument::fromJson(bytes).object();
        const auto prior = intent.value("previous").toObject();
        const auto parent = intent.value("parent").toObject();
        const auto path = parent.value("path").toString();
        const auto generation = intent.value("generation").toString();
        if (!s.owned() || intent.size() != 6 || intent.value("state") != "pending"
            || !Selector::uuid(generation) || !intent.value("moveMedia").isBool()
            || encode(intent) != bytes)
            return {};
        const QFileInfo target(path + "/" + generation);
        QByteArray result;
        result += validPrior(prior, intent.value("sha256").toString()) ? '1' : '0';
        result += FirstSetup::location(inspectRecoverySelection(path)) == parent ? '1' : '0';
        result += !target.exists() && !target.isSymLink() ? '1' : '0';
        return result;
    }

    // Test-only alternative to Keep. No claim that these are the files
    // present when the move was scheduled. Inspect closed synthetic trees.
    struct Offer {
        QUuid nonce;
        QByteArray pending;
        QString message;
        bool operator==(const Offer &other) const
        {
            return nonce == other.nonce && pending == other.pending && message == other.message;
        }
    };

    using Fault = std::function<bool(const QString &, int)>;
    Fault partial;
    std::function<QByteArray(const QByteArray &)> entryName;
    std::function<int()> lookupError;
    Offer inspectCurrent()
    {
        offered = {};
        const auto pending = s.readRecord();
        observed = inspect(pending, {});
        if (observed.isEmpty())
            return {};
        const auto intent = QJsonDocument::fromJson(pending).object();
        const auto prior = intent.value("previous").toObject();
        offered = {QUuid::createUuid(), pending,
            QStringLiteral("Use previous settings with the files there now\n"
                           "Files may have changed since the move was requested.\n"
                           "Settings: %1\nData: %2\nMedia: %3\nUnused target: %4")
                .arg(root.filePath(prior.value("file").toString()), path(prior, "data"),
                     path(prior, "media"), path(intent, "parent") + "/" + intent.value("generation").toString())};
        return offered;
    }

    bool useCurrent(const Offer &response, bool confirm, const Checkpoint &hook = [](Step) { return true; })
    {
        const auto expected = std::exchange(offered, Offer{});
        const auto bound = std::exchange(observed, QByteArray{});
        if (!confirm || expected.nonce.isNull() || !(response == expected) || bound.isEmpty())
            return false;
        const auto prior = encode(QJsonDocument::fromJson(expected.pending).object().value("previous").toObject());
        const auto check = [&](const QString &extra = {}) {
            return inspect(expected.pending, extra) == bound;
        };
        if (!check() || !hook(Step::BeforeRestore) || !check())
            return false;
        const auto next = root.filePath("setup-v1.next");
        const auto stage = [&](Step step) {
            if (step != Step::RestoreLinked)
                return hook(step);
            QFile pinned(next);
            if (!pinned.open(QFile::ReadOnly) || pinned.readAll() != prior || pinned.error() != QFile::NoError)
                return false;
            struct stat before {}, after {};
            if (::fstat(pinned.handle(), &before) || !FirstSetup::privateFile(next)
                || !check("setup-v1.next") || !hook(step) || !check("setup-v1.next"))
                return false;
            return FirstSetup::privateFile(next) && !::lstat(QFile::encodeName(next).constData(), &after)
                && before.st_dev == after.st_dev && before.st_ino == after.st_ino
                && pinned.seek(0) && pinned.readAll() == prior && pinned.error() == QFile::NoError;
        };
        return publish({}, prior, stage, Step::RestoreLinked, Step::RestoreRenamed)
            && hook(Step::RestoreSynced) && s.readRecord() == prior && !Selector::selected(s).isEmpty();
    }

    // Explicit recovery only for a complete proposed generation. No
    // resumption of a partial copy and no deletion of either tree.
    bool keepCurrent(const QByteArray &confirmedPending, const Checkpoint &checkpoint = [](Step) { return true; })
    {
        const auto intent = QJsonDocument::fromJson(confirmedPending).object();
        const auto prior = intent.value("previous").toObject();
        const auto generation = intent.value("generation").toString();
        const auto proposed = Selector::basename(generation);
        const auto parent = intent.value("parent").toObject();
        const auto target = parent.value("path").toString() + "/" + generation;
        const bool moveMedia = intent.value("moveMedia").toBool();
        const bool derived = !moveMedia && prior.value("mode") == "derived";
        const auto digest = intent.value("sha256").toString();
        if (!s.owned() || s.readRecord() != confirmedPending || intent.value("state") != "pending"
            || !Selector::uuid(generation) || !intent.value("moveMedia").isBool()
            || encode(intent) != confirmedPending || intent.size() != 10
            || !validPrior(prior, digest, proposed)
            || FirstSetup::location(inspectRecoverySelection(parent.value("path").toString())) != parent)
            return false;
        const auto data = inspectRecoverySelection(moveMedia ? path(prior, "data") : target);
        const auto media = inspectRecoverySelection(moveMedia ? target : derived ? target + "/avnotes" : path(prior, "media"));
        const auto file = root.filePath(proposed);
        const auto snapshot = Selector::snapshot(file);
        const auto payload = manifest(target);
        if (snapshot.isEmpty() || !s.valid(data, media, derived ? target : QString{})
            || intent.value("proposal") != snapshot || intent.value("data") != FirstSetup::location(data)
            || intent.value("media") != FirstSetup::location(media) || payload.isEmpty()
            || intent.value("payload") != payload || payload != manifest(path(prior, moveMedia ? "media" : "data"))
            || !FirstSetup::matchesFile(file, prior.value("id").toString(), data, media, derived, generation))
            return false;
        return s.owned() && s.readRecord() == confirmedPending
            && publish({}, encode(retain(prior, proposed, snapshot)), checkpoint, Step::KeepLinked, Step::KeepRenamed)
            && checkpoint(Step::Kept)
            && Selector::selected(s) == root.filePath(prior.value("file").toString());
    }

private:
    Offer offered;
    QByteArray observed;
    Q_DISABLE_COPY_MOVE(SyntheticMove)

    QByteArray inspect(const QByteArray &bytes, const QString &extra) const
    {
        const auto intent = QJsonDocument::fromJson(bytes).object();
        const auto prior = intent.value("previous").toObject();
        const auto generation = intent.value("generation").toString();
        const auto parent = path(intent, "parent");
        const auto data = path(prior, "data"), media = path(prior, "media");
        if (!s.owned() || bytes.isEmpty() || s.readRecord() != bytes || intent.size() != 6
            || encode(intent) != bytes || intent.value("state") != "pending"
            || !intent.value("moveMedia").isBool() || !Selector::uuid(generation)
            || generation == prior.value("generation") || generation == prior.value("id")
            || !validPrior(prior, intent.value("sha256").toString(), extra)
            || recoveryPathsOverlap(parent, data) || recoveryPathsOverlap(parent, media)
            || recoveryPathsOverlap(parent, s.m_root))
            return {};
        for (const auto &item : prior.value("retained").toArray())
            if (item.toObject().value("file") == Selector::basename(generation))
                return {};
        const auto destination = inspectRecoverySelection(parent);
        if (!destination.candidate.error.isEmpty() || FirstSetup::location(destination) != intent.value("parent"))
            return {};
        const int fd = ::open(QFile::encodeName(parent).constData(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
        if (fd < 0)
            return {};
        const auto close = qScopeGuard([fd] { ::close(fd); });
        struct stat st {};
        const auto absent = [&] {
            if (::fstat(fd, &st) || quint64(st.st_dev) != destination.deviceId || quint64(st.st_ino) != destination.inode
                || FirstSetup::location(inspectRecoverySelection(parent)) != intent.value("parent"))
                return false;
            const int error = lookupError ? lookupError() : 0;
            const int rc = error ? (errno = error, -1)
                : ::fstatat(fd, generation.toLatin1().constData(), &st, AT_SYMLINK_NOFOLLOW);
            return rc == -1 && errno == ENOENT;
        };
        if (!absent()) return {};
        QByteArray result;
        for (const auto &folder : {data, media, parent}) {
            const auto digest = checkedManifest(folder);
            if (digest.isEmpty())
                return {};
            result += digest.toLatin1();
        }
        QStringList files{"setup-v1.json", prior.value("file").toString()};
        for (const auto &item : prior.value("retained").toArray())
            files << item.toObject().value("file").toString();
        for (const auto &file : files) {
            if (::lstat(QFile::encodeName(root.filePath(file)).constData(), &st))
                return {};
            result += ":" + QByteArray::number(qulonglong(st.st_dev)) + ":" + QByteArray::number(qulonglong(st.st_ino));
        }
        return absent() && validPrior(prior, intent.value("sha256").toString(), extra)
            && s.owned() && s.readRecord() == bytes ? result : QByteArray{};
    }

    // Current-files consent requires a complete enumeration, including clean EOF.
    QString checkedManifest(const QString &path) const
    {
        Json entries;
        const auto same = [](const struct stat &a, const struct stat &b) {
            return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_mode == b.st_mode
                && a.st_size == b.st_size && a.st_ctim.tv_sec == b.st_ctim.tv_sec
                && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
        };
        const auto walk = [&](auto &self, int parent, const QByteArray &name, const QString &prefix, int depth) -> bool {
            if (depth > 64) return false;
            struct stat before {}, opened {}, after {};
            if (::fstatat(parent, name.constData(), &before, AT_SYMLINK_NOFOLLOW) || !S_ISDIR(before.st_mode)) return false;
            const int fd = ::openat(parent, name.constData(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
            if (fd < 0) return false;
            DIR *dir = ::fdopendir(fd);
            if (!dir) { ::close(fd); return false; }
            const auto cleanup = qScopeGuard([dir] { ::closedir(dir); });
            if (::fstat(fd, &opened) || !same(before, opened)) return false;
            int count = 0;
            for (;;) {
                const bool fail = partial && partial(depth ? path + "/" + prefix.chopped(1) : path, count);
                errno = fail ? EIO : 0;
                const auto *entry = fail ? nullptr : ::readdir(dir);
                if (!entry) {
                    if (errno) return false;
                    break;
                }
                QByteArray raw(entry->d_name);
                if (raw == "." || raw == "..") continue;
                if (entryName) raw = entryName(raw);
                if (raw.contains('/') || raw.contains('\0') || raw == "." || raw == ".."
                    || QString::fromUtf8(raw).toUtf8() != raw) return false;
                ++count;
                const QString key = prefix + QString::fromUtf8(raw);
                if (raw.isEmpty() || !raw.isValidUtf8() || entries.contains(key) || entries.size() >= 512) return false;
                struct stat item {}, current {};
                if (::fstatat(fd, raw.constData(), &item, AT_SYMLINK_NOFOLLOW)) return false;
                if (S_ISDIR(item.st_mode)) {
                    entries.insert(key, "dir");
                    if (!self(self, fd, raw, key + "/", depth + 1)) return false;
                } else {
                    if (!S_ISREG(item.st_mode) || item.st_size < 0 || item.st_size > 16 * 1024 * 1024) return false;
                    const int file = ::openat(fd, raw.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
                    if (file < 0) return false;
                    const auto closeFile = qScopeGuard([file] { ::close(file); });
                    if (::fstat(file, &current) || !same(item, current)) return false;
                    QFile input;
                    if (!input.open(file, QIODevice::ReadOnly)) return false;
                    const auto bytes = input.read(item.st_size + 1);
                    if (bytes.size() != item.st_size || input.error() != QFile::NoError) return false;
                    entries.insert(key, hash(bytes));
                }
                if (::fstatat(fd, raw.constData(), &current, AT_SYMLINK_NOFOLLOW) || !same(item, current)) return false;
            }
            return !::fstatat(parent, name.constData(), &after, AT_SYMLINK_NOFOLLOW) && same(before, after);
        };
        return walk(walk, AT_FDCWD, QFile::encodeName(path), {}, 0) ? hash(encode(entries)) : QString{};
    }

    // Closed, bounded synthetic fixture only; include empty directories.
    static QString manifest(const QString &path)
    {
        Json entries;
        const QDir root(path);
        QDirIterator it(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const auto file = it.next();
            const auto item = it.fileInfo();
            if (item.isSymLink() || !item.isReadable() || entries.size() >= 512)
                return {};
            const auto key = root.relativeFilePath(file);
            if (item.isDir()) {
                entries.insert(key, "dir");
                continue;
            }
            QFile input(file);
            if (!item.isFile() || !input.open(QFile::ReadOnly) || input.size() > 16 * 1024 * 1024)
                return {};
            const auto contents = input.readAll();
            if (input.error() != QFile::NoError || contents.size() != item.size())
                return {};
            entries.insert(key, hash(contents));
        }
        return hash(encode(entries));
    }
    const FirstSetup &s;
    const QDir root;
    static QString path(const Json &object, const char *key) { return object.value(key).toObject().value("path").toString(); }
    static QByteArray encode(const Json &object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); }
    static QString hash(const QByteArray &bytes)
    {
        return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    }
    static Json retain(Json record, const QString &name, const QString &digest)
    {
        auto list = record.value("retained").toArray();
        list.append(Json{{"file", name}, {"sha256", digest}});
        record.insert("retained", list);
        return record;
    }
    bool validPrior(const Json &prior, const QString &digest, const QString &extra = {}) const
    {
        const auto file = prior.value("file").toString();
        return !digest.isEmpty() && prior.value("retained").toArray().size() < Selector::retainedLimit
            && Selector::validate(s, encode(prior), extra) && Selector::snapshot(root.filePath(file)) == digest;
    }
    static bool syncDirectory(const QString &path)
    {
        const int fd = ::open(QFile::encodeName(path).constData(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
        if (fd < 0)
            return false;
        const auto close = qScopeGuard([fd] { ::close(fd); });
        return ::fsync(fd) == 0;
    }
    static bool syncTree(const QString &path)
    {
        const QDir dir(path);
        for (const auto &item : dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot)) {
            if (item.isSymLink() || (item.isDir() ? !syncTree(item.filePath()) :
                !item.isFile() || !FirstSetup::syncFile(AT_FDCWD, QFile::encodeName(item.filePath()).constData())))
                return false;
        }
        return syncDirectory(path);
    }
    bool publish(const QString &name, const QByteArray &bytes, const Checkpoint &hooks,
                 Step linked, Step visible) const
    {
        const int dir = ::open(QFile::encodeName(s.m_root).constData(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
        if (dir < 0)
            return false;
        const auto close = qScopeGuard([dir] { ::close(dir); });
        return s.owned() && FirstSetup::publish(dir, bytes, name.isEmpty(), name.toLatin1(),
                                                [&] { return hooks(linked) && s.owned(); })
            && hooks(visible) && s.owned()
            && ::fsync(dir) == 0 && s.owned();
    }
};
