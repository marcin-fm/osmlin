// Included after SetupSelectorTest to share its synthetic fixture.
void SetupSelectorTest::observeSix()
{
    const auto root = qEnvironmentVariable("OSMLIN_SIX_ROOT");
    if (root.isEmpty())
        return;
    QVERIFY(QFileInfo(root).fileName().startsWith("selector-test-"));
    DesktopActivation owner(root + "/config");
    QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
    FirstSetup setup(owner, root + "/config");
    SyntheticMove move(setup);
    const auto seen = move.observePending();
    QCOMPARE(seen.size(), 3);
    QVERIFY(SetupSelector::selected(setup).isEmpty());
    QVERIFY(!move.keepCurrent(read(root + "/config/setup-v1.json")));
    qInfo("SIX_REFUSED %s", seen.constData());
}

void SetupSelectorTest::sixFieldContinuity()
{
    Fixture f;
    f.prepare(true);
    const auto parent = f.root.filePath("destination");
    QVERIFY(QDir().mkdir(parent));
    write(parent + "/sibling", "initial");
    QProcess writer;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("OSMLIN_MOVE_FIXTURE", f.root.path());
    env.insert("OSMLIN_MOVE_STEP", "pending-sync");
    writer.setProcessEnvironment(env);
    writer.start(QCoreApplication::applicationFilePath(), {"interruptMove"});
    QVERIFY(writer.waitForStarted());
    const auto pid = writer.processId();
    QVERIFY(pid > 0);
    QVERIFY(writer.waitForFinished(15000));
    QCOMPARE(writer.exitStatus(), QProcess::NormalExit);
    QCOMPARE(writer.exitCode(), 74);
    const auto bytes = read(f.record);
    const auto pending = QJsonDocument::fromJson(bytes).object();
    QCOMPARE(pending.size(), 6);
    const auto target = parent + "/" + pending.value("generation").toString();
    QVERIFY(!QFileInfo::exists(target));
    f.cold("refuse", {}, {}, pid);
    const auto check = [&](const char *scenario, const QByteArray &bits) {
        QCOMPARE(read(f.record), bytes);
        const auto before = snapshot(f.root.path());
        QProcess reader;
        auto input = QProcessEnvironment::systemEnvironment();
        input.insert("OSMLIN_SIX_ROOT", f.root.path());
        reader.setProcessEnvironment(input);
        reader.setProcessChannelMode(QProcess::MergedChannels);
        reader.start(QCoreApplication::applicationFilePath(), {"observeSix"});
        QVERIFY(reader.waitForFinished(15000));
        const auto output = reader.readAll();
        QVERIFY2(reader.exitStatus() == QProcess::NormalExit && !reader.exitCode()
                 && output.contains("SIX_REFUSED " + bits), output.constData());
        QCOMPARE(snapshot(f.root.path()), before);
        qInfo("%s prior,parent,absent=%s refused unchanged", scenario, bits.constData());
    };
    check("unchanged", "111");
    write(parent + "/sibling", "changed");
    check("changed sibling", "111");
    write(parent + "/sibling", "initial");
    write(parent + "/extra", "added");
    check("added sibling", "111");
    QVERIFY(QFile::remove(parent + "/extra"));
    QVERIFY(QFile::remove(parent + "/sibling"));
    check("removed sibling", "111");
    write(parent + "/sibling", "initial");
    write(f.data + "/avnotes/old.jpg", "changed payload");
    check("changed prior payload", "111");
    write(f.data + "/avnotes/old.jpg", "old media");
    QVERIFY(QDir().mkdir(target));
    check("target present", "110");
    QVERIFY(QDir().rmdir(target));
    check("transient target gone", "111");
    QVERIFY(QDir().rename(parent, parent + "-prior"));
    QVERIFY(QDir().mkdir(parent));
    write(parent + "/sibling", "initial");
    check("parent swapped", "101");
    QVERIFY(QDir().rename(parent, parent + "-replacement"));
    QVERIFY(QDir().rename(parent + "-prior", parent));
    const auto active = read(f.file);
    write(f.file, active + "\n[other]\nsetting=edited\n");
    check("active edited", "011");
    write(f.file, active);
    const auto retained = read(f.old);
    write(f.old, retained + "\n[other]\nsetting=edited\n");
    check("retained edited", "011");
    write(f.old, retained);
    write(f.dir + "/unexpected.ini", "unknown");
    check("config sibling added", "011");
}
