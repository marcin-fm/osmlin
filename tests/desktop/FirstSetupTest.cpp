#include "settings/FirstSetup.h"

#include <QtTest>

class FirstSetupTest : public QObject
{
    Q_OBJECT
    using Result = FirstSetup::Result;
    using Step = FirstSetup::Step;
    using Location = StorageRecoveryReview::Location;

    static bool prepare(const QString &root)
    {
        QDir dir(root);
        return dir.mkdir("config", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)
            && dir.mkdir("data") && dir.mkdir("media");
    }

    static Result setup(const QString &root, DesktopActivation &owner, const FirstSetup::Confirm &confirm,
                        const FirstSetup::Sync &sync)
    {
        auto data = inspectRecoverySelection(root + "/data");
        auto media = inspectRecoverySelection(root + "/media");
        StorageRecoveryReview review;
        review.select(Location::Data, data);
        review.select(Location::Media, media);
        if (!review.confirm(Location::Data, data) || !review.confirm(Location::Media, media)
            || !review.review(data, media))
            return Result::Conflict;
        const auto result = FirstSetup(owner, root + "/config").create(review, data, media, confirm, sync);
        if (review.reviewed())
            qFatal("Consent survived transaction");
        return result;
    }

    static QByteArray bytes(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    }

private slots:
    void noWritesBeforeConfirmation()
    {
        for (const auto mode : {"cancel", "move", "release", "conflict"}) {
            QTemporaryDir root;
            QVERIFY(prepare(root.path()));
            const auto dir = root.filePath("config");
            DesktopActivation owner(dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            bool asked = false;
            const auto result = setup(root.path(), owner, [&](auto, auto) {
                asked = true;
                if (mode == QByteArray("move"))
                    return QDir(root.path()).rename("data", "saved") && QDir(root.path()).mkdir("data");
                if (mode == QByteArray("release"))
                    owner.release();
                if (mode == QByteArray("conflict")) {
                    QFile file(dir + "/settings-v1.ini");
                    return file.open(QIODevice::NewOnly | QIODevice::WriteOnly) && file.write("keep") == 4;
                }
                return mode != QByteArray("cancel");
            }, [](Step, int) { qFatal("Unexpected publication"); return false; });
            QVERIFY(asked);
            QCOMPARE(result, mode == QByteArray("cancel") ? Result::Cancelled : Result::Conflict);
            owner.release();
            const auto entries = QDir(dir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
            if (mode == QByteArray("conflict")) {
                QCOMPARE(entries, QStringList{"settings-v1.ini"});
                QCOMPARE(bytes(dir + "/settings-v1.ini"), QByteArray("keep"));
            } else {
                QVERIFY(entries.isEmpty());
            }
        }
    }

    void interruptedSetup()
    {
        const auto action = qEnvironmentVariable("OSMLIN_SETUP_TEST_ACTION");
        if (!action.isEmpty()) {
            QFile input;
            QVERIFY(input.open(stdin, QIODevice::ReadOnly));
            const auto root = QString::fromUtf8(input.readAll());
            QVERIFY(!root.isEmpty() && QFileInfo(root).isAbsolute());
            QVERIFY(QFileInfo(root).fileName().startsWith("osmlin-first-setup-test-"));
            const auto dir = root + "/config";
            DesktopActivation owner(dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            if (action.startsWith("read")) {
                const auto expected = action == "read-complete" ? Result::Completed : Result::Recovery;
                QCOMPARE(FirstSetup(owner, dir).reopen(), expected);
                qInfo("REOPEN_CHECKED");
                return;
            }
            const auto result = setup(root, owner, [](auto, auto) { return true; }, [&](Step step, int fd) {
                if (action == "interrupt-" + QString::number(int(step))) {
                    if (::fsync(fd) == 0)
                        ::_exit(42);
                    return false;
                }
                return action != "fail-" + QString::number(int(step));
            });
            QCOMPARE(result, action.startsWith("fail") ? Result::DurabilityUnknown : Result::Completed);
            qInfo("WRITE_CHECKED");
            return;
        }
        for (const auto &stage : {"interrupt-0", "interrupt-1", "interrupt-2",
                                  "fail-0", "fail-1", "fail-2", "normal"}) {
            QTemporaryDir home(QDir::tempPath() + "/osmlin-first-setup-test-XXXXXX");
            QVERIFY(prepare(home.path()));
            const auto dir = home.filePath("config");
            const auto config = dir + "/settings-v1.ini";
            const auto record = dir + "/setup-v1.json";
            const auto run = [&](const QString &operation) {
                QProcess child;
                auto env = QProcessEnvironment::systemEnvironment();
                env.insert("OSMLIN_SETUP_TEST_ACTION", operation);
                child.setProcessEnvironment(env);
                child.setProcessChannelMode(QProcess::MergedChannels);
                child.start(QCoreApplication::applicationFilePath(), {"interruptedSetup"});
                child.write(home.path().toUtf8());
                child.closeWriteChannel();
                QVERIFY(child.waitForFinished(15000));
                const auto output = child.readAll();
                const bool interrupted = operation.startsWith("interrupt");
                QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == (interrupted ? 42 : 0),
                         output.constData());
                if (!interrupted)
                    QVERIFY2(output.contains(operation.startsWith("read") ? "REOPEN_CHECKED" : "WRITE_CHECKED"),
                             output.constData());
            };
            const QString operation = QString::fromLatin1(stage);
            run(operation);
            if (QTest::currentTestFailed())
                return;
            const auto original = bytes(record);
            const bool completed = operation.endsWith('2') || operation == "normal";
            QVERIFY(original.contains(completed ? "\"completed\"" : "\"pending\""));
            QCOMPARE(QFileInfo::exists(config), !operation.endsWith('0'));
            if (operation == "normal") {
                QSettings settings(config, QSettings::IniFormat);
                settings.setValue("unrelated/key", "preserved");
                settings.sync();
                QCOMPARE(settings.status(), QSettings::NoError);
            }
            const auto prefs = bytes(config);
            run(completed ? "read-complete" : "read-recovery");
            QCOMPARE(bytes(record), original);
            QCOMPARE(bytes(config), prefs);
            if (operation == "normal") {
                {
                    QSettings replacement(config, QSettings::IniFormat);
                    replacement.setValue("setup/id", "different");
                    replacement.sync();
                }
                const auto changed = bytes(config);
                run("read-recovery");
                QCOMPARE(bytes(config), changed);
                QCOMPARE(bytes(record), original);
            }
        }
    }
};

QTEST_GUILESS_MAIN(FirstSetupTest)
#include "FirstSetupTest.moc"
