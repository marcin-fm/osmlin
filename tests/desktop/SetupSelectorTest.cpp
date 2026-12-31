#include "settings/SetupSelector.h"
#include "storage/StorageLocation.h"

#include <QDirIterator>
#include <QProcess>
#include <QtTest>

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

    void cold(const QString &operation) const
    {
        const auto before = snapshot(root.path());
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("OSMLIN_SELECTOR_FIXTURE", root.path());
        env.insert("OSMLIN_SELECTOR_ACTION", operation);
        env.insert("OSMLIN_SELECTOR_ACTIVE", file);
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
        const auto selected = SetupSelector::selected(setup);
        if (action == "refuse") {
            QVERIFY(selected.isEmpty());
        } else {
            QCOMPARE(selected, qEnvironmentVariable("OSMLIN_SELECTOR_ACTIVE"));
            QSettings settings(selected, QSettings::IniFormat);
            settings.setFallbacksEnabled(false);
            StorageLocation storage(settings, root + "/wrong");
            QCOMPARE(storage.dataPath(), root + "/new data");
            QCOMPARE(storage.mediaPath(), action == "derived" ? root + "/new data/avnotes" : root + "/selected media");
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
};

QTEST_GUILESS_MAIN(SetupSelectorTest)
#include "SetupSelectorTest.moc"
