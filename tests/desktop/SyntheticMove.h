#pragma once

#include "settings/SetupSelector.h"
#include "storage/StorageCopy.h"

#include <QDirIterator>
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
        KeepLinked, KeepRenamed, Kept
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
