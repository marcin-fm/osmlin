// Included in SetupSelectorTest.cpp to share its closed synthetic fixture.
namespace {
using Point = SyntheticMove::Step;
struct CurrentFixture : Fixture {
    const QString parent = root.filePath("destination");
    const QString scratch = dir + "/setup-v1.next";
    const QString retired = uuid();
    QByteArray original, pending;
    QString target;

    void start()
    {
        prepare(true);
        QVERIFY(QDir().mkdir(parent));
        write(parent + "/other", "unrelated");
        write(dir + "/" + name(retired), "retained");
        retain(name(retired));
        save();
        original = read(record);
        DesktopActivation owner(dir);
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        FirstSetup setup(owner, dir);
        SyntheticMove move(setup);
        bool stopped = false;
        QVERIFY(!move.move(inspectRecoverySelection(parent), false, [&](Point step) {
            stopped = step == Point::Pending;
            return !stopped;
        }));
        QVERIFY(stopped);
        pending = read(record);
        const auto intent = QJsonDocument::fromJson(pending).object();
        QCOMPARE(intent.size(), 6);
        target = parent + "/" + intent.value("generation").toString();
        QVERIFY(!QFileInfo::exists(target));
        QVERIFY(!move.keepCurrent(pending));
        owner.release();
        cold("refuse");
    }
};

struct Watch {
    int fd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    ~Watch() { ::close(fd); }
    void arm(const CurrentFixture &f)
    {
        QVERIFY(fd >= 0);
        for (const auto &path : {f.data, f.data + "/avnotes", f.explicitMedia, f.parent, f.file, f.old,
                                 f.dir + "/" + name(f.retired)}) {
            QVERIFY(::inotify_add_watch(fd, QFile::encodeName(path).constData(),
                IN_CREATE | IN_MODIFY | IN_CLOSE_WRITE | IN_DELETE | IN_MOVE | IN_ATTRIB
                | IN_MOVE_SELF | IN_DELETE_SELF) >= 0);
        }
    }
    void quiet()
    {
        char buffer[8192];
        QCOMPARE(::read(fd, buffer, sizeof(buffer)), -1);
        QCOMPARE(errno, EAGAIN);
    }
};
}

void SetupSelectorTest::currentFilesConsent()
{
    CurrentFixture f;
    f.start();
    write(f.data + "/avnotes/old.jpg", "changed since scheduling");
    write(f.parent + "/other", "changed unrelated");
    DesktopActivation owner(f.dir);
    QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
    FirstSetup setup(owner, f.dir);
    SyntheticMove move(setup);
    Watch watch;
    watch.arm(f);
    auto before = snapshot(f.root.path());
    for (int i = 0; i < 5; ++i) {
        const auto offer = move.inspectCurrent();
        QVERIFY(!offer.nonce.isNull());
        QCOMPARE(offer.pending, f.pending);
        QVERIFY(offer.message.contains("Files may have changed"));
        for (const auto &path : {f.file, f.data, f.data + "/avnotes", f.target})
            QVERIFY(offer.message.contains(path));
        auto changed = offer;
        if (i == 1) changed.message.clear();
        if (i == 2) changed.pending.append(' ');
        if (i == 3) changed.nonce = QUuid::createUuid();
        if (i == 4) QVERIFY(!move.inspectCurrent().nonce.isNull());
        QVERIFY(!move.useCurrent(changed, i != 0));
        QVERIFY(!move.useCurrent(offer, true));
        QCOMPARE(snapshot(f.root.path()), before);
    }
    const auto accepted = move.inspectCurrent();
    QVERIFY(move.useCurrent(accepted, true));
    QVERIFY(!move.useCurrent(accepted, true));
    before[f.record] = "file:" + f.original;
    QCOMPARE(snapshot(f.root.path()), before);
    owner.release();
    f.cold("derived");
    watch.quiet();
}

void SetupSelectorTest::currentFilesChanges()
{
    for (const QString &scenario : QStringList{"logical", "active", "retired", "present", "missing-parent",
             "parent-swap", "target-link", "owner", "prior", "retained", "unknown", "changed-data",
             "changed-sibling", "pending", "before-target", "linked-target", "linked-inode", "linked-bytes",
             "linked-extra", "linked-owner"}) {
        CurrentFixture f;
        f.start();
        DesktopActivation owner(f.dir);
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        FirstSetup setup(owner, f.dir);
        SyntheticMove move(setup);
        const auto offer = move.inspectCurrent();
        QVERIFY(!offer.nonce.isNull());
        const auto turnover = [&] {
            owner.release();
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        };
        if (scenario == "logical" || scenario == "active" || scenario == "retired") {
            auto intent = QJsonDocument::fromJson(f.pending).object();
            intent["generation"] = scenario == "logical" ? f.id : scenario == "active" ? f.generation : f.retired;
            write(f.record, QJsonDocument(intent).toJson(QJsonDocument::Compact));
            SyntheticMove independent(setup);
            QVERIFY(independent.inspectCurrent().nonce.isNull());
        } else if (scenario == "present") {
            QVERIFY(QDir().mkdir(f.target));
        } else if (scenario == "missing-parent" || scenario == "parent-swap") {
            QVERIFY(QDir().rename(f.parent, f.parent + "-removed"));
            if (scenario == "parent-swap") QVERIFY(QDir().mkdir(f.parent));
        } else if (scenario == "target-link") {
            QVERIFY(QFile::link(f.file, f.target));
        } else if (scenario == "owner") {
            turnover();
        } else if (scenario == "prior") {
            write(f.file, "different");
        } else if (scenario == "retained") {
            write(f.old, "different");
        } else if (scenario == "unknown") {
            write(f.dir + "/unknown", "keep");
        } else if (scenario == "changed-data") {
            write(f.data + "/avnotes/old.jpg", "different");
        } else if (scenario == "changed-sibling") {
            write(f.parent + "/other", "different");
        } else if (scenario == "pending") {
            write(f.record, f.pending + "\n");
        }
        auto before = snapshot(f.root.path());
        const bool linked = scenario.startsWith("linked-");
        bool injected = false;
        const auto inject = [&] {
            if (scenario.endsWith("target")) {
                QVERIFY(QDir().mkdir(f.target));
            } else if (scenario == "linked-inode") {
                QVERIFY(QFile::rename(f.scratch, f.root.filePath("original-stage")));
                write(f.scratch, f.original);
            } else if (scenario == "linked-bytes") {
                write(f.scratch, "changed");
            } else if (scenario == "linked-extra") {
                write(f.dir + "/unexpected", "keep");
            } else {
                turnover();
            }
            before = snapshot(f.root.path());
            injected = true;
        };
        QVERIFY2(!move.useCurrent(offer, true, [&](Point point) {
            if ((linked && point == Point::RestoreLinked)
                || (scenario == "before-target" && point == Point::BeforeRestore))
                inject();
            return true;
        }), qPrintable(scenario));
        QCOMPARE(injected, linked || scenario == "before-target");
        QVERIFY(!move.useCurrent(offer, true));
        QCOMPARE(snapshot(f.root.path()), before);
        owner.release();
        f.cold("refuse");
    }
}

void SetupSelectorTest::currentFilesWorker()
{
    const auto root = qEnvironmentVariable("OSMLIN_CURRENT_ROOT");
    if (root.isEmpty()) return;
    QVERIFY(QFileInfo(root).fileName().startsWith("selector-test-"));
    const auto dir = root + "/config";
    DesktopActivation owner(dir);
    QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
    FirstSetup setup(owner, dir);
    SyntheticMove move(setup);
    const auto offer = move.inspectCurrent();
    QVERIFY(!offer.nonce.isNull());
    const auto boundary = qEnvironmentVariable("OSMLIN_CURRENT_POINT");
    bool failed = false;
    QVERIFY(!move.useCurrent(offer, true, [&](Point point) {
        if ((point == Point::BeforeRestore && boundary == "before")
            || (point == Point::RestoreLinked && boundary == "linked")
            || (point == Point::RestoreRenamed && boundary == "renamed")
            || (point == Point::RestoreSynced && boundary == "synced"))
            ::_exit(76);
        failed = point == Point::RestoreRenamed && boundary == "no-sync";
        return !failed;
    }));
    QVERIFY(failed);
    qInfo("SYNC_NOT_ATTEMPTED");
}

void SetupSelectorTest::currentFilesInterruptions()
{
    for (const QString &boundary : QStringList{"before", "linked", "renamed", "no-sync", "synced"}) {
        CurrentFixture f;
        f.start();
        Watch watch;
        watch.arm(f);
        auto before = snapshot(f.root.path());
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("OSMLIN_CURRENT_ROOT", f.root.path());
        env.insert("OSMLIN_CURRENT_POINT", boundary);
        child.setProcessEnvironment(env);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(QCoreApplication::applicationFilePath(), {"currentFilesWorker"});
        QVERIFY(child.waitForStarted());
        const auto pid = child.processId();
        QVERIFY(pid > 0);
        QVERIFY(child.waitForFinished(15000));
        const auto output = child.readAll();
        const bool interrupted = boundary != "no-sync";
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == (interrupted ? 76 : 0),
                 output.constData());
        if (!interrupted) QVERIFY(output.contains("SYNC_NOT_ATTEMPTED"));
        const bool published = boundary != "before" && boundary != "linked";
        if (published) before[f.record] = "file:" + f.original;
        if (boundary == "linked") before[f.scratch] = "file:" + f.original;
        f.cold(published ? "resync" : "refuse", {}, {}, interrupted ? pid : 0);
        if (published) f.cold("derived");
        QCOMPARE(snapshot(f.root.path()), before);
        watch.quiet();
        qInfo("cold current-files %s published=%d", qPrintable(boundary), published);
    }
}
