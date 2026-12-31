#include "settings/SetupSelector.h"
#include "storage/StorageLocation.h"
#include "SyntheticMove.h"

#include <QDirIterator>
#include <QProcess>
#include <QtTest>
#include <sys/inotify.h>

namespace {
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString name(const QString &generation) { return "settings-" + generation + ".ini"; }

QJsonObject location(const QString &path)
{
    const auto item = inspectRecoverySelection(path);
    return {{"path", path}, {"device", QString::fromLatin1(item.candidate.device.toBase64())},
            {"dev", QString::number(item.deviceId)}, {"ino", QString::number(item.inode)}};
}

QByteArray read(const QString &path)
{
    QFile file(path);
    if (!file.open(QFile::ReadOnly))
        qFatal("Missing fixture");
    return file.readAll();
}

void write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
    QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner));
    QCOMPARE(file.write(bytes), bytes.size());
}

QMap<QString, QByteArray> snapshot(const QString &root)
{
    QMap<QString, QByteArray> files;
    QDirIterator entries(root, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot,
                         QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        const auto path = entries.next();
        files.insert(path, entries.fileInfo().isDir() ? QByteArray("dir") : "file:" + read(path));
    }
    return files;
}

struct Fixture
{
    QTemporaryDir root{QDir::tempPath() + "/selector-test-XXXXXX"};
    const QString dir = root.filePath("config"), data = root.filePath("new data");
    const QString explicitMedia = root.filePath("selected media");
    const QString id = uuid(), generation = uuid(), file = dir + "/" + name(generation);
    const QString record = dir + "/setup-v1.json", old = dir + "/settings-v1.ini";
    QJsonObject selector;

    void retain(const QString &basename)
    {
        const auto bytes = read(dir + "/" + basename);
        auto list = selector.value("retained").toArray();
        list.append(QJsonObject{{"file", basename}, {"sha256", QString::fromLatin1(
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())}});
        selector.insert("retained", list);
    }

    void prepare(bool derived)
    {
        QVERIFY(root.isValid());
        QVERIFY(QDir().mkdir(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(QDir().mkpath(data + "/avnotes"));
        QVERIFY(QDir().mkdir(explicitMedia));
        const auto notes = derived ? data + "/avnotes" : explicitMedia;
        write(data + "/avnotes/old.jpg", "old media");
        write(explicitMedia + "/new.jpg", "selected media");
        write(old, "[sentinel]\nchoice=old\n[storage]\ndata=/unmounted/old\n");
        write(file, {});
        QSettings settings(file, QSettings::IniFormat);
        settings.setValue("setup/id", id);
        settings.setValue("setup/generation", generation);
        settings.setValue("storage/data", data);
        settings.setValue("storage/dataDevice", QStorageInfo(data).device());
        if (!derived) {
            settings.setValue("storage/media", notes);
            settings.setValue("storage/mediaDevice", QStorageInfo(notes).device());
        }
        settings.setValue("sentinel/choice", "new");
        settings.setValue("profiles/label", data + "/not-a-path");
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
        selector = {{"state", "completed"}, {"id", id}, {"generation", generation},
                    {"file", name(generation)}, {"mode", derived ? "derived" : "separate"},
                    {"data", location(data)}, {"media", location(notes)}};
        retain("settings-v1.ini");
        save();
    }

    void save() { write(record, QJsonDocument(selector).toJson(QJsonDocument::Compact)); }

    void cold(const QString &operation, const QString &expectedFile = {}, const QString &destination = {},
              qint64 exitedOwner = 0) const
    {
        auto before = snapshot(root.path());
        if (exitedOwner) {
            // A killed worker left its lock. Only Qt's verified stale-lock
            // removal is allowed to change this fixture during cold open.
            QLockFile stale(dir + "/storage.lock");
            qint64 pid = 0;
            QVERIFY(stale.getLockInfo(&pid, nullptr, nullptr));
            QCOMPARE(pid, exitedOwner);
            before.remove(dir + "/storage.lock");
        }
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("OSMLIN_SELECTOR_FIXTURE", root.path());
        env.insert("OSMLIN_SELECTOR_ACTION", operation);
        env.insert("OSMLIN_SELECTOR_ACTIVE", expectedFile.isEmpty() ? file : expectedFile);
        env.insert("OSMLIN_SELECTOR_MOVED", destination);
        child.setProcessEnvironment(env);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(QCoreApplication::applicationFilePath(), {"reader"});
        QVERIFY(child.waitForFinished(15000));
        const auto output = child.readAll();
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && !child.exitCode()
                 && output.contains("SELECTOR_CHECKED"), output.constData());
        QCOMPARE(snapshot(root.path()), before);
    }
};
}

class SetupSelectorTest : public QObject
{
    Q_OBJECT
private slots:
    void reader()
    {
        const auto root = qEnvironmentVariable("OSMLIN_SELECTOR_FIXTURE");
        if (root.isEmpty())
            return;
        QVERIFY(QFileInfo(root).fileName().startsWith("selector-test-"));
        const auto action = qEnvironmentVariable("OSMLIN_SELECTOR_ACTION");
        const auto dir = root + "/config";
        DesktopActivation owner(dir);
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        FirstSetup setup(owner, dir);
        if (action == "resync") {
            bool attempted = false;
            QVERIFY(SetupSelector::selected(setup, [&](int) { attempted = true; return false; }).isEmpty());
            QVERIFY(attempted);
            qInfo("SELECTOR_CHECKED");
            return;
        }
        const auto selected = SetupSelector::selected(setup);
        if (action == "refuse") {
            QVERIFY(selected.isEmpty());
        } else {
            QCOMPARE(selected, qEnvironmentVariable("OSMLIN_SELECTOR_ACTIVE"));
            QSettings settings(selected, QSettings::IniFormat);
            settings.setFallbacksEnabled(false);
            StorageLocation storage(settings, root + "/wrong");
            const auto moved = qEnvironmentVariable("OSMLIN_SELECTOR_MOVED");
            const auto data = action == "moveData" || action == "retry" || action == "both" || action == "multi"
                ? moved : root + "/new data";
            QCOMPARE(storage.dataPath(), data);
            const bool derived = action == "derived" || action == "moveData" || action == "retry" || action == "multi";
            QCOMPARE(storage.mediaPath(), action == "both" ? QString::fromUtf8(read(root + "/expected-media")) :
                     derived ? data + "/avnotes" :
                     action == "moveMedia" ? moved : root + "/selected media");
            QVERIFY(storage.available());
            QCOMPARE(settings.contains("storage/media"), !derived);
            QCOMPARE(settings.contains("storage/mediaDevice"), !derived);
            if (action == "multi") {
                for (const auto &file : {"/avnotes/old.jpg", "/maps/map.obf"})
                    QCOMPARE(read(data + file), read(root + "/new data" + file));
            } else if (action == "both") {
                QCOMPARE(read(storage.dataPath() + "/map.obf"), QByteArray("synthetic map"));
                QCOMPARE(read(storage.mediaPath() + "/old.jpg"), QByteArray("edited media"));
            } else if (action == "retry") {
                QCOMPARE(read(storage.mediaPath() + "/old.jpg"), QByteArray("old media"));
            } else if (!moved.isEmpty()) {
                QCOMPARE(read(storage.dataPath() + "/map.obf"), QByteArray("synthetic map"));
                QVERIFY(QDir(storage.mediaPath()).isEmpty());
            }
            QCOMPARE(settings.value("sentinel/choice").toString(), action == "edited" ? "edited" : "new");
            QCOMPARE(settings.value("profiles/label").toString(), root + "/new data/not-a-path");
            QVERIFY(!settings.contains("travel/books"));
            QVERIFY(!settings.contains("travel/saved"));
            QVERIFY(!settings.contains("storage/pendingParent"));
        }
        qInfo("SELECTOR_CHECKED");
    }

    void coldSelectionAndOrdinaryEdit()
    {
        Fixture f;
        f.prepare(true);
        f.cold("derived");
        Fixture moved;
        moved.prepare(false);
        // Simulate media then data: the copied avnotes is no longer active.
        const auto retired = name(uuid());
        write(moved.dir + "/" + retired, "[storage]\nmedia=obsolete\n");
        moved.retain(retired);
        moved.save();
        moved.cold("separate");
        const auto original = read(moved.old), previous = read(moved.dir + "/" + retired);
        const auto selector = read(moved.record);
        {
            QSettings settings(moved.file, QSettings::IniFormat);
            settings.setValue("sentinel/choice", "edited");
            settings.sync();
            QCOMPARE(settings.status(), QSettings::NoError);
        }
        moved.cold("edited");
        QCOMPARE(read(moved.old), original);
        QCOMPARE(read(moved.dir + "/" + retired), previous);
        QCOMPARE(read(moved.record), selector);
    }

    void noFallback()
    {
        Fixture f;
        f.prepare(false);
        const auto active = read(f.file);
        // A complete, independently usable older generation must not become
        // a fallback when the selected one is damaged or missing.
        const auto previous = uuid();
        const auto prior = f.dir + "/" + name(previous);
        write(prior, active);
        {
            QSettings settings(prior, QSettings::IniFormat);
            settings.setValue("setup/generation", previous);
            settings.sync();
            QCOMPARE(settings.status(), QSettings::NoError);
        }
        const auto current = f.selector;
        f.selector.insert("generation", previous);
        f.selector.insert("file", name(previous));
        f.retain(name(f.generation));
        f.save();
        const auto before = snapshot(f.root.path());
        {
            DesktopActivation owner(f.dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            QCOMPARE(SetupSelector::selected(FirstSetup(owner, f.dir)), prior);
        }
        QCOMPARE(snapshot(f.root.path()), before);
        f.selector = current;
        f.retain(name(previous));
        f.save();
        f.cold("separate");
        QVERIFY(QFile::remove(f.file));
        f.cold("refuse");
        for (const auto &key : {"setup/id", "setup/generation", "storage/data", "storage/mediaDevice"}) {
            write(f.file, active);
            {
                QSettings settings(f.file, QSettings::IniFormat);
                settings.remove(key);
                settings.sync();
            }
            f.cold("refuse");
        }
        write(f.file, read(prior));
        f.cold("refuse");
        write(f.file, active);
        f.selector.insert("generation", uuid());
        f.save();
        f.cold("refuse");
        f.selector.remove("generation");
        f.selector.insert("file", "settings-v1.ini");
        f.save();
        f.cold("refuse");
    }

    void interruptedAndUnknown()
    {
        Fixture f;
        f.prepare(false);
        for (const auto &sibling : {"setup-v1.next", "SETTINGS-v1.ini", "unrelated"}) {
            const auto path = f.dir + "/" + sibling;
            write(path, "unexpected");
            f.cold("refuse");
            QVERIFY(QFile::remove(path));
        }
        const auto proposed = name(uuid());
        f.selector.insert("state", "pending");
        f.selector.insert("proposed", proposed);
        f.save();
        f.cold("refuse");
        write(f.dir + "/" + proposed, "partial");
        f.cold("refuse");
        for (const auto &alias : {name(f.generation), QString("settings-v1.ini")}) {
            f.selector.insert("proposed", alias);
            f.save();
            f.cold("refuse");
        }
        QVERIFY(QFile::remove(f.file));
        f.cold("refuse");
    }

    void retainedInventory()
    {
        Fixture f;
        f.prepare(false);
        const auto original = f.selector;
        const auto initial = read(f.old);
        write(f.old, "changed");
        f.cold("refuse");
        QVERIFY(QFile::remove(f.old));
        f.cold("refuse");
        write(f.old, initial);
        for (const auto &invalid : {QString("../settings-v1.ini"), QString("SETTINGS-v1.ini"),
                                    QString("settings-invalid.ini")}) {
            auto prior = original.value("retained").toArray().first().toObject();
            prior.insert("file", invalid);
            f.selector.insert("retained", QJsonArray{prior});
            f.save();
            f.cold("refuse");
        }
        f.selector = original;
        for (const auto &bad : {QString("settings-v1.ini"), name(f.generation)}) {
            f.retain(bad);
            f.save();
            f.cold("refuse");
            f.selector = original;
        }
        const auto alias = name(uuid());
        QVERIFY(!::link(QFile::encodeName(f.old).constData(), QFile::encodeName(f.dir + "/" + alias).constData()));
        f.retain(alias);
        f.save();
        f.cold("refuse");
        QVERIFY(QFile::remove(f.dir + "/" + alias));
        f.selector = original;
        for (int i = 1; i <= SetupSelector::retainedLimit; ++i) {
            const auto retired = name(uuid());
            write(f.dir + "/" + retired, "retired");
            f.retain(retired);
            f.save();
            if (i == SetupSelector::retainedLimit - 1)
                f.cold("separate");
        }
        f.cold("refuse");
    }

    void ownerAndSyncFailure()
    {
        Fixture f;
        f.prepare(false);
        DesktopActivation owner(f.dir);
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        FirstSetup setup(owner, f.dir);
        const auto before = snapshot(f.root.path());
        bool reached = false;
        QVERIFY(SetupSelector::selected(setup, [&](int) { reached = true; return false; }).isEmpty());
        QVERIFY(reached);
        QCOMPARE(snapshot(f.root.path()), before);
        owner.release();
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        QVERIFY(SetupSelector::selected(setup).isEmpty());
        QCOMPARE(SetupSelector::selected(FirstSetup(owner, f.dir)), f.file);
    }

    void generatedMove()
    {
        for (const bool media : {false, true}) {
            Fixture f;
            f.prepare(!media);
            const auto old = media ? f.explicitMedia : f.data;
            QVERIFY(QFile::remove(media ? old + "/new.jpg" : old + "/avnotes/old.jpg"));
            write(f.data + "/map.obf", "synthetic map");
            const auto parent = f.root.filePath("destination");
            QVERIFY(QDir().mkdir(parent));
            const auto prior = read(f.file), retired = read(f.old);
            const auto payload = snapshot(old);
            DesktopActivation owner(f.dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            FirstSetup setup(owner, f.dir);
            QVERIFY(SyntheticMove(setup).move(inspectRecoverySelection(parent), media, [](auto) { return true; }));
            const auto selected = SetupSelector::selected(setup);
            QVERIFY(!selected.isEmpty() && selected != f.file);
            const auto record = QJsonDocument::fromJson(read(f.record)).object();
            const auto target = parent + "/" + record.value("generation").toString();
            QCOMPARE(read(f.file), prior);
            QCOMPARE(read(f.old), retired);
            QCOMPARE(snapshot(old), payload);
            owner.release();
            QVERIFY(QDir().rename(old, old + "-offline"));
            f.cold(media ? "moveMedia" : "moveData", selected, target);
        }
    }

    void movePreflight()
    {
        for (const auto kind : {"full", "oversize", "partial", "scratch"}) {
            Fixture f;
            f.prepare(false);
            const auto parent = f.root.filePath("destination");
            QVERIFY(QDir().mkdir(parent));
            if (QByteArray(kind) == "full") {
                for (int i = 1; i < SetupSelector::retainedLimit; ++i) {
                    const auto file = name(uuid());
                    write(f.dir + "/" + file, "retired");
                    f.retain(file);
                }
                f.save();
            } else if (QByteArray(kind) == "oversize") {
                write(f.file, read(f.file) + "\n;" + QByteArray(16 * 1024 * 1024, 'x'));
            } else if (QByteArray(kind) == "partial") {
                write(f.old, {});
            } else {
                write(f.dir + "/setup-v1.next", "unexpected");
            }
            DesktopActivation owner(f.dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            const auto before = snapshot(f.root.path());
            FirstSetup setup(owner, f.dir);
            bool reached = false;
            QVERIFY(!SyntheticMove(setup).move(inspectRecoverySelection(parent), false,
                                             [&](auto) { reached = true; return true; }));
            QVERIFY(!reached);
            QCOMPARE(snapshot(f.root.path()), before);
        }
    }

    void changedBeforeSwitch()
    {
        for (const auto kind : {QByteArray("owner"), QByteArray("active"), QByteArray("retired"),
                                QByteArray("scratch"), QByteArray("proposal"), QByteArray("parent")}) {
            Fixture f;
            f.prepare(true);
            const auto parent = f.root.filePath("destination");
            QVERIFY(QDir().mkdir(parent));
            DesktopActivation owner(f.dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            FirstSetup setup(owner, f.dir);
            QMap<QString, QByteArray> before;
            const auto mutate = [&](SyntheticMove::Step step) {
                if (step != SyntheticMove::Step::Prepared)
                    return true;
                const auto pending = QJsonDocument::fromJson(read(f.record)).object();
                const auto proposal = f.dir + "/" + name(pending.value("generation").toString());
                if (kind == "owner") {
                    owner.release();
                    if (owner.startForSetup(false, false, {}, {}, {}) != DesktopActivation::StartResult::Owner)
                        return false;
                } else if (kind == "parent") {
                    if (!QDir().rename(parent, parent + "-offline") || !QDir().mkdir(parent))
                        return false;
                } else if (kind == "scratch") {
                    write(f.dir + "/setup-v1.next", "unexpected");
                } else {
                    const auto path = kind == "active" ? f.file : kind == "retired" ? f.old : proposal;
                    write(path, read(path) + "\n; external edit\n");
                }
                before = snapshot(f.root.path());
                return true;
            };
            QVERIFY(!SyntheticMove(setup).move(inspectRecoverySelection(parent), false, mutate));
            QVERIFY(!before.isEmpty());
            QCOMPARE(snapshot(f.root.path()), before);
            QCOMPARE(QJsonDocument::fromJson(read(f.record)).object().value("state").toString(), "pending");
            QVERIFY(SetupSelector::selected(FirstSetup(owner, f.dir)).isEmpty());
        }
    }

    void changedPayload()
    {
        using Step = SyntheticMove::Step;
        for (auto at : {Step::Copied, Step::Prepared}) {
            for (const auto kind : {QByteArray("replace"), QByteArray("delete"), QByteArray("change")}) {
                Fixture f;
                f.prepare(true);
                const auto parent = f.root.filePath("destination");
                QVERIFY(QDir().mkdir(parent));
                DesktopActivation owner(f.dir);
                QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
                FirstSetup setup(owner, f.dir);
                SyntheticMove move(setup);
                QMap<QString, QByteArray> before;
                QVERIFY(!move.move(inspectRecoverySelection(parent), false, [&](Step step) {
                    if (step != at)
                        return true;
                    const auto intent = QJsonDocument::fromJson(read(f.record)).object();
                    const auto folder = parent + "/" + intent.value("generation").toString() + "/avnotes";
                    const auto photo = folder + "/old.jpg";
                    if (kind == "replace") {
                        if (!QDir().rename(folder, folder + "-offline") || !QDir().mkdir(folder))
                            return false;
                        write(photo, "old media");
                        if (!QDir().rename(folder + "-offline", f.root.filePath("offline")))
                            return false;
                    } else if (kind == "delete") {
                        if (!QFile::remove(photo))
                            return false;
                    } else {
                        write(photo, "new media");
                    }
                    before = snapshot(f.root.path());
                    return true;
                }));
                QVERIFY(!before.isEmpty());
                QVERIFY(!move.keepCurrent(read(f.record)));
                QCOMPARE(snapshot(f.root.path()), before);
                owner.release();
                f.cold("refuse");
            }
        }
    }

    void interruptMove()
    {
        const auto root = qEnvironmentVariable("OSMLIN_MOVE_FIXTURE");
        if (root.isEmpty())
            return;
        QVERIFY(QFileInfo(root).fileName().startsWith("selector-test-"));
        DesktopActivation owner(root + "/config");
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        FirstSetup setup(owner, root + "/config");
        const auto boundary = qEnvironmentVariable("OSMLIN_MOVE_STEP");
        using Step = SyntheticMove::Step;
        const QMap<QString, Step> points{
            {"stage", Step::Staged}, {"linked", Step::Linked}, {"renamed", Step::BeforeSync},
            {"prepared", Step::Prepared}, {"pending-link", Step::PendingLinked},
            {"pending-rename", Step::PendingRenamed}, {"pending-sync", Step::Pending},
            {"proposal-before", Step::BeforeProposal}, {"proposal-link", Step::ProposalLinked},
            {"proposal-sync", Step::ProposalSynced}, {"prepare-link", Step::PreparedLinked},
            {"prepare-rename", Step::PreparedRenamed}, {"switched", Step::Switched},
            {"keep-link", Step::KeepLinked}, {"keep-rename", Step::KeepRenamed}, {"kept", Step::Kept}};
        QVERIFY(points.contains(boundary));
        const auto stop = [&](Step step) {
            if (step == points.value(boundary))
                ::_exit(74);
            return !(boundary.startsWith("ke") && step == Step::Prepared);
        };
        SyntheticMove move(setup);
        QVERIFY(!move.move(inspectRecoverySelection(root + "/destination"), false, stop));
        if (boundary.startsWith("ke"))
            move.keepCurrent(read(root + "/config/setup-v1.json"), stop);
        QFAIL("Missing interruption");
    }

    void currentFilesWorker();
    void currentFilesConsent();
    void currentFilesChanges();
    void currentFilesInterruptions();

    void observeSix();
    void sixFieldContinuity();

    void scratchLifetime()
    {
        for (const bool crash : {false, true}) {
            Fixture f;
            f.prepare(true);
            const auto parent = f.root.filePath("destination");
            QVERIFY(QDir().mkdir(parent));
            const auto prior = read(f.file);
            qint64 exitedOwner = 0;
            const auto stages = [&] {
                return QDir(f.root.path()).entryList({"move-stage-*"}, QDir::Dirs);
            };
            if (crash) {
                QProcess child;
                auto env = QProcessEnvironment::systemEnvironment();
                env.insert("OSMLIN_MOVE_FIXTURE", f.root.path());
                env.insert("OSMLIN_MOVE_STEP", "stage");
                child.setProcessEnvironment(env);
                child.start(QCoreApplication::applicationFilePath(), {"interruptMove"});
                QVERIFY(child.waitForStarted());
                exitedOwner = child.processId();
                QVERIFY(exitedOwner > 0);
                QVERIFY(child.waitForFinished(15000));
                QCOMPARE(child.exitStatus(), QProcess::NormalExit);
                QCOMPARE(child.exitCode(), 74);
                QCOMPARE(stages().size(), 1);
                const auto scratch = f.root.filePath(stages().first());
                QVERIFY(!(QFileInfo(scratch).permissions() & (QFile::ReadGroup | QFile::ReadOther)));
                QVERIFY(!read(scratch + "/stage.ini").isEmpty());
            } else {
                DesktopActivation owner(f.dir);
                QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
                FirstSetup setup(owner, f.dir);
                bool sawStage = false;
                QVERIFY(!SyntheticMove(setup).move(inspectRecoverySelection(parent), false, [&](auto step) {
                    if (step != SyntheticMove::Step::Staged)
                        return true;
                    sawStage = stages().size() == 1;
                    return false;
                }));
                QVERIFY(sawStage);
                QVERIFY(stages().isEmpty());
            }
            QCOMPARE(read(f.file), prior);
            QCOMPARE(QJsonDocument::fromJson(read(f.record)).object().value("state").toString(), "pending");
            f.cold("refuse", {}, {}, exitedOwner);
        }
    }

    void switchBoundaries()
    {
        using Step = SyntheticMove::Step;
        for (auto step : {Step::Pending, Step::Copied, Step::Prepared, Step::Linked, Step::Switched, Step::BeforeSync}) {
            Fixture f;
            f.prepare(true);
            const auto prior = read(f.file), retired = read(f.old);
            const auto parent = f.root.filePath("destination");
            QVERIFY(QDir().mkdir(parent));
            DesktopActivation owner(f.dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            FirstSetup setup(owner, f.dir);
            QMap<QString, QByteArray> before;
            QVERIFY(!SyntheticMove(setup).move(inspectRecoverySelection(parent), false, [&](Step point) {
                if (point != step)
                    return true;
                if (step != Step::BeforeSync) {
                    owner.release();
                    if (owner.startForSetup(false, false, {}, {}, {}) != DesktopActivation::StartResult::Owner)
                        return false;
                }
                before = snapshot(f.root.path());
                return step != Step::BeforeSync;
            }));
            QVERIFY(!before.isEmpty());
            QCOMPARE(snapshot(f.root.path()), before);
            QCOMPARE(read(f.file), prior);
            QCOMPARE(read(f.old), retired);
            const auto record = QJsonDocument::fromJson(read(f.record)).object();
            const auto generation = record.value("generation").toString();
            owner.release();
            if (step == Step::Switched || step == Step::BeforeSync) {
                QCOMPARE(record.value("state").toString(), "completed");
                f.cold("retry", f.dir + "/" + name(generation), parent + "/" + generation);
            } else {
                QCOMPARE(record.value("state").toString(), "pending");
                f.cold("refuse");
            }
        }
    }

    void interruptedSwitch()
    {
        for (const QString &boundary : QStringList{"pending-link", "pending-rename", "pending-sync",
                 "proposal-before", "proposal-link", "proposal-sync", "prepare-link", "prepare-rename",
                 "prepared", "linked", "renamed", "switched", "keep-link", "keep-rename", "kept"}) {
            qInfo() << "interrupt" << boundary;
            Fixture f;
            f.prepare(true);
            const auto original = read(f.record);
            const auto prior = read(f.file), retired = read(f.old);
            const auto parent = f.root.filePath("destination");
            QVERIFY(QDir().mkdir(parent));
            QProcess child;
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("OSMLIN_MOVE_FIXTURE", f.root.path());
            env.insert("OSMLIN_MOVE_STEP", boundary);
            child.setProcessEnvironment(env);
            child.start(QCoreApplication::applicationFilePath(), {"interruptMove"});
            QVERIFY(child.waitForStarted());
            const auto pid = child.processId();
            QVERIFY(pid > 0);
            QVERIFY(child.waitForFinished(15000));
            QCOMPARE(child.exitStatus(), QProcess::NormalExit);
            QCOMPARE(child.exitCode(), 74);
            const auto record = QJsonDocument::fromJson(read(f.record)).object();
            const auto generation = record.value("generation").toString();
            const auto target = parent + "/" + generation;
            QCOMPARE(read(f.data + "/avnotes/old.jpg"), QByteArray("old media"));
            QCOMPARE(read(f.file), prior);
            QCOMPARE(read(f.old), retired);
            const auto next = f.dir + "/setup-v1.next";
            const bool linked = boundary.endsWith("-link") && boundary != "proposal-link";
            QCOMPARE(QFileInfo::exists(next), linked || boundary == "linked");
            if (boundary == "pending-link") {
                QCOMPARE(read(f.record), original);
                QCOMPARE(QJsonDocument::fromJson(read(next)).object().value("state").toString(), "pending");
            }
            const bool kept = boundary == "keep-rename" || boundary == "kept";
            const bool switched = boundary == "renamed" || boundary == "switched";
            if (boundary.startsWith("pending-")) {
                QVERIFY(QDir(parent).isEmpty());
            } else {
                const auto folders = QDir(parent).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
                QCOMPARE(folders.size(), 1);
                QCOMPARE(read(parent + "/" + folders.first() + "/avnotes/old.jpg"), QByteArray("old media"));
                QCOMPARE(QFileInfo::exists(f.dir + "/" + name(folders.first())), boundary != "proposal-before");
            }
            if (boundary == "linked" || boundary == "keep-link")
                QCOMPARE(QJsonDocument::fromJson(read(next)).object().value("state").toString(), "completed");
            f.cold(kept ? "derived" : switched ? "retry" : "refuse",
                   switched ? f.dir + "/" + name(generation) : f.file, switched ? target : QString{}, pid);
            if (!switched && !kept) {
                DesktopActivation owner(f.dir);
                QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
                FirstSetup setup(owner, f.dir);
                const auto before = snapshot(f.root.path());
                const bool complete = boundary == "prepare-rename" || boundary == "prepared";
                QCOMPARE(SyntheticMove(setup).keepCurrent(read(f.record)), complete);
                if (!complete)
                    QCOMPARE(snapshot(f.root.path()), before);
                else
                    QCOMPARE(SetupSelector::selected(setup), f.file);
            }
        }
    }

    void replacementDuringCopy_data()
    {
        QTest::addColumn<QString>("replace");
        QTest::addColumn<bool>("empty");
        for (const QString &kind : QStringList{"control", "source", "destination", "child"}) {
            QTest::newRow(qPrintable(kind + "-chunks")) << kind << false;
            QTest::newRow(qPrintable(kind + "-empty")) << kind << true;
        }
    }

    void replacementDuringCopy()
    {
        QFETCH(QString, replace);
        QFETCH(bool, empty);
        Fixture f;
        f.prepare(true);
        const auto parent = f.root.filePath("destination");
        QVERIFY(QDir().mkdir(parent));
        QVERIFY(QDir(f.data).mkdir("maps"));
        const QStringList files{"avnotes/old.jpg", "maps/map.obf"};
        // Each nonempty file requires three chunks. Do not rely on iterator order.
        for (const auto &file : files)
            write(f.data + "/" + file, empty ? QByteArray{} : QByteArray(2 * 1024 * 1024 + 1, file.at(0).toLatin1()));
        const auto previous = read(f.file), retained = read(f.old);
        const auto original = snapshot(f.data);
        const auto substitute = f.root.filePath("substitute");
        QVERIFY(QDir().mkdir(substitute));
        write(substitute + "/sentinel", "untouched");
        QFile events;
        const int fd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        QVERIFY(fd >= 0);
        QVERIFY(events.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle));
        const auto mask = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_MODIFY | IN_CLOSE_WRITE | IN_ATTRIB;
        const int replacementWatch = ::inotify_add_watch(fd, QFile::encodeName(substitute).constData(), mask);
        QVERIFY(replacementWatch >= 0);
        QMap<int, QString> watches{{replacementWatch, "replacement"}};
        DesktopActivation owner(f.dir);
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        FirstSetup setup(owner, f.dir);
        SyntheticMove move(setup);
        QString target, replaced, first, second;
        int chunks = 0;
        bool between = false, installed = false;
        QMap<QString, QByteArray> detached;
        const auto observe = [&](SyntheticMove::Step point) {
            if (point == SyntheticMove::Step::Pending)
                target = parent + "/" + QJsonDocument::fromJson(read(f.record)).object().value("generation").toString();
            if (point == SyntheticMove::Step::Copying)
                ++chunks;
            return true;
        };
        const auto betweenFiles = [&] {
            if (between)
                return true;
            for (const auto &file : files) {
                if (!QFileInfo::exists(target + "/" + file))
                    continue;
                first = file;
                second = files.at(file == files.first() ? 1 : 0);
                const auto child = QFileInfo(target + "/" + second).absolutePath();
                if (!QFileInfo(child).isDir() || !QDir(child).isEmpty())
                    return false;
                between = true;
                if (replace == "control")
                    return true;
                replaced = replace == "source" ? f.data : replace == "destination" ? target : child;
                const auto watch = [&](const QString &path, const QString &label) {
                    const int wd = ::inotify_add_watch(fd, QFile::encodeName(path).constData(), mask);
                    if (wd < 0 || watches.contains(wd))
                        return false;
                    watches.insert(wd, label);
                    return true;
                };
                if (!watch(replaced, "detached/."))
                    return false;
                for (const auto &entry : QDir(replaced).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                    if (!watch(replaced + "/" + entry, "detached/" + entry))
                        return false;
                installed = QDir().rename(replaced, replaced + "-original") && QDir().rename(substitute, replaced);
                if (installed)
                    detached = snapshot(replaced + "-original");
                return installed;
            }
            return true;
        };
        const bool succeeded = move.move(inspectRecoverySelection(parent), false, observe, betweenFiles);
        QVERIFY(between);
        QCOMPARE(read(f.file), previous);
        QCOMPARE(read(f.old), retained);
        const auto source = replace == "source" ? f.data + "-original" : f.data;
        for (const auto &file : files)
            QCOMPARE("file:" + read(source + "/" + file), original.value(f.data + "/" + file));
        QCOMPARE(read((replace == "destination" ? target + "-original" : target) + "/" + first),
                 read(source + "/" + first));
        if (empty)
            QCOMPARE(chunks, 0);
        if (replace == "control") {
            QVERIFY(succeeded);
            QCOMPARE(chunks, empty ? 0 : 6);
            QCOMPARE(read(target + "/" + second), read(source + "/" + second));
            const auto selected = SetupSelector::selected(setup);
            QCOMPARE(selected, f.dir + "/" + name(QFileInfo(target).fileName()));
            owner.release();
            f.cold("multi", selected, target);
            return;
        }
        QVERIFY(installed);
        QVERIFY(!succeeded);
        const auto detachedAfter = snapshot(replaced + "-original");
        const bool detachedUnchanged = detachedAfter == detached;
        if (empty && replace == "destination") {
            const QDir base(replaced + "-original");
            const auto report = [&](const char *stage, const auto &tree) {
                for (auto it = tree.cbegin(); it != tree.cend(); ++it) {
                    const auto relative = base.relativeFilePath(it.key());
                    if (it.value() == "dir")
                        qInfo() << stage << relative << "directory";
                    else
                        qInfo() << stage << relative << "file bytes" << it.value().size() - 5
                                << "hex" << it.value().mid(5).toHex();
                }
            };
            report("detached before", detached);
            report("detached after", detachedAfter);
        }
        QVERIFY(QDir(f.root.path()).entryList({"move-stage-*"}, QDir::Dirs | QDir::Hidden).isEmpty());
        QDirIterator scratch(f.root.path(), {".osmlin-copy-*"}, QDir::Files | QDir::Hidden,
                             QDirIterator::Subdirectories);
        QVERIFY(!scratch.hasNext());
        QCOMPARE(read(replaced + "/sentinel"), QByteArray("untouched"));
        const auto pending = read(f.record);
        const auto record = QJsonDocument::fromJson(pending).object();
        QCOMPARE(record.value("state").toString(), "pending");
        QVERIFY(!record.contains("proposal"));
        QVERIFY(!QFileInfo::exists(f.dir + "/" + name(QFileInfo(target).fileName())));
        const auto before = snapshot(f.root.path());
        QVERIFY(!move.keepCurrent(pending));
        QCOMPARE(snapshot(f.root.path()), before);
        owner.release();
        f.cold("refuse");
        alignas(inotify_event) char buffer[8192];
        qInfo() << "watched" << watches.values();
        int observed = 0;
        for (;;) {
            const auto count = ::read(fd, buffer, sizeof(buffer));
            if (count < 0 && errno == EAGAIN)
                break;
            QVERIFY(count > 0);
            for (ssize_t offset = 0; offset < count;) {
                const auto *event = reinterpret_cast<const inotify_event *>(buffer + offset);
                QVERIFY(watches.contains(event->wd));
                QVERIFY(!(event->mask & (IN_Q_OVERFLOW | IN_IGNORED)));
                qInfo() << watches.value(event->wd) << "cookie" << event->cookie
                        << "mask" << Qt::hex << event->mask << (event->len ? event->name : "");
                ++observed;
                offset += sizeof(inotify_event) + event->len;
            }
        }
        const auto entries = QDir(replaced).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        qInfo() << "replacement contents" << entries << "positive callbacks" << chunks
                << "detached unchanged" << detachedUnchanged;
        QCOMPARE(observed, 0);
        QCOMPARE(entries, QStringList{"sentinel"});
        QVERIFY(detachedUnchanged);
    }

    void lostDuringCopy()
    {
        for (const bool source : {false, true}) {
            Fixture f;
            f.prepare(true);
            const auto parent = f.root.filePath("destination");
            QVERIFY(QDir().mkdir(parent));
            const auto prior = read(f.file), retired = read(f.old);
            DesktopActivation owner(f.dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            FirstSetup setup(owner, f.dir);
            SyntheticMove move(setup);
            QString lost;
            bool copied = false;
            QVERIFY(!move.move(inspectRecoverySelection(parent), false, [&](SyntheticMove::Step point) {
                copied |= point == SyntheticMove::Step::Copied;
                if (point != SyntheticMove::Step::Copying || !lost.isEmpty())
                    return true;
                const auto record = QJsonDocument::fromJson(read(f.record)).object();
                const auto path = source ? f.data : parent + "/" + record.value("generation").toString();
                if (!QDir().rename(path, path + "-offline"))
                    return false;
                lost = path;
                return true;
            }));
            QVERIFY(!lost.isEmpty());
            QVERIFY(!copied);
            QVERIFY(!QFileInfo::exists(lost));
            QCOMPARE(read((source ? lost + "-offline" : f.data) + "/avnotes/old.jpg"), QByteArray("old media"));
            QCOMPARE(read(f.file), prior);
            QCOMPARE(read(f.old), retired);
            const auto pending = read(f.record);
            const auto record = QJsonDocument::fromJson(pending).object();
            QCOMPARE(record.value("state").toString(), "pending");
            QVERIFY(!record.contains("proposal"));
            QVERIFY(!QFileInfo::exists(f.dir + "/" + name(record.value("generation").toString())));
            const auto before = snapshot(f.root.path());
            QVERIFY(!move.keepCurrent(pending));
            QCOMPARE(snapshot(f.root.path()), before);
            owner.release();
            f.cold("refuse");
        }
    }

    void separateMediaThenData()
    {
        Fixture f;
        f.prepare(true);
        write(f.data + "/map.obf", "synthetic map");
        const auto first = f.root.filePath("media-parent"), second = f.root.filePath("data-parent");
        QVERIFY(QDir().mkdir(first));
        QVERIFY(QDir().mkdir(second));
        DesktopActivation owner(f.dir);
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        FirstSetup setup(owner, f.dir);
        SyntheticMove move(setup);
        const auto proceed = [](auto) { return true; };
        QVERIFY(move.move(inspectRecoverySelection(first), true, proceed));
        const auto media = first + "/" + QJsonDocument::fromJson(read(f.record)).object().value("generation").toString();
        QCOMPARE(read(media + "/old.jpg"), QByteArray("old media"));
        write(media + "/old.jpg", "edited media");
        write(f.root.filePath("expected-media"), media.toUtf8());
        const auto before = snapshot(f.data);
        QVERIFY(move.move(inspectRecoverySelection(second), false, proceed));
        const auto active = SetupSelector::selected(setup);
        const auto data = second + "/" + QJsonDocument::fromJson(read(f.record)).object().value("generation").toString();
        QCOMPARE(snapshot(f.data), before);
        QCOMPARE(read(data + "/avnotes/old.jpg"), QByteArray("old media"));
        owner.release();
        QVERIFY(QDir().rename(f.data, f.data + "-offline"));
        f.cold("both", active, data);
    }

    void keepAndRetry()
    {
        Fixture f;
        f.prepare(true);
        const auto parent = f.root.filePath("destination");
        QVERIFY(QDir().mkdir(parent));
        const auto bytes = read(f.file);
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("OSMLIN_MOVE_FIXTURE", f.root.path());
        env.insert("OSMLIN_MOVE_STEP", "prepared");
        child.setProcessEnvironment(env);
        child.start(QCoreApplication::applicationFilePath(), {"interruptMove"});
        QVERIFY(child.waitForFinished(15000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), 74);
        QVERIFY(QDir(f.root.path()).entryList({"move-stage-*"}, QDir::Dirs).isEmpty());
        const auto pending = read(f.record);
        const auto gen = QJsonDocument::fromJson(pending).object().value("generation").toString();
        const auto proposed = f.dir + "/" + name(gen);
        const auto copy = read(proposed);
        QCOMPARE(read(parent + "/" + gen + "/avnotes/old.jpg"), QByteArray("old media"));
        DesktopActivation owner(f.dir);
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        FirstSetup setup(owner, f.dir);
        QVERIFY(SetupSelector::selected(setup).isEmpty());
        SyntheticMove move(setup);
        QVERIFY(!move.keepCurrent(pending + " "));
        QCOMPARE(read(f.record), pending);
        QVERIFY(move.keepCurrent(pending));
        QCOMPARE(SetupSelector::selected(setup), f.file);
        QVERIFY(move.move(inspectRecoverySelection(parent), false, [](auto) { return true; }));
        const auto next = SetupSelector::selected(setup);
        QVERIFY(!next.isEmpty() && next != f.file && next != proposed);
        QCOMPARE(read(proposed), copy);
        QCOMPARE(read(f.file), bytes);
        QCOMPARE(read(parent + "/" + gen + "/avnotes/old.jpg"), QByteArray("old media"));
        QCOMPARE(read(f.data + "/avnotes/old.jpg"), QByteArray("old media"));
        const auto generation = QJsonDocument::fromJson(read(f.record)).object().value("generation").toString();
        owner.release();
        f.cold("retry", next, parent + "/" + generation);
    }
};

#include "SixFieldContinuityTests.h"
#include "CurrentFilesTests.h"
QTEST_GUILESS_MAIN(SetupSelectorTest)
#include "SetupSelectorTest.moc"
