#include "settings/FirstSetup.h"
#include "storage/StorageLocation.h"

#include <QDirIterator>
#include <QtTest>
#include <cstring>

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

    static QMap<QString, QByteArray> snapshot(const QString &root)
    {
        QMap<QString, QByteArray> result;
        QDirIterator entries(root, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot,
                             QDirIterator::Subdirectories);
        while (entries.hasNext()) {
            const auto path = entries.next();
            result.insert(path, entries.fileInfo().isDir() ? QByteArray("dir") : "file:" + bytes(path));
        }
        return result;
    }

private slots:
    void rejectOverlappingSelections()
    {
        QTemporaryDir root;
        QVERIFY(prepare(root.path()));
        const auto dir = root.filePath("config");
        DesktopActivation owner(dir);
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        const auto child = dir + "/child";
        QTemporaryDir external;
        QVERIFY(external.isValid());
        const auto outside = external.path();
        const auto nested = external.filePath("nested");
        QVERIFY(QDir(outside).mkdir("nested"));
        QFile keep(external.filePath("nested/keep"));
        QVERIFY(keep.open(QFile::WriteOnly));
        QCOMPARE(keep.write("untouched"), 9);
        keep.close();
        for (const auto &bad : {dir, root.path(), child, outside, nested}) {
            if (bad == child)
                QVERIFY(QDir(dir).mkdir("child"));
            for (const bool reverse : {true, false}) {
                const auto data = inspectRecoverySelection(reverse ? outside : bad);
                const auto media = inspectRecoverySelection(reverse ? bad : outside);
                QVERIFY(data.candidate.error.isEmpty());
                QVERIFY(media.candidate.error.isEmpty());
                StorageRecoveryReview review;
                review.select(Location::Data, data);
                review.select(Location::Media, media);
                QVERIFY(review.confirm(Location::Data, data));
                QVERIFY(review.confirm(Location::Media, media));
                QCOMPARE(review.review(data, media), bad != outside && bad != nested);
                const auto beforeRoot = snapshot(root.path());
                const auto beforeExternal = snapshot(external.path());
                const auto result = FirstSetup(owner, dir).create(review, data, media,
                    [](auto, auto) { qFatal("Unexpected confirmation"); return false; },
                    [](Step, int) { qFatal("Unexpected publication"); return false; });
                QCOMPARE(result, Result::Conflict);
                QVERIFY(!review.reviewed());
                QCOMPARE(snapshot(root.path()), beforeRoot);
                QCOMPARE(snapshot(external.path()), beforeExternal);
            }
            if (bad == child)
                QVERIFY(QDir(dir).rmdir("child"));
        }
        owner.release();
        QVERIFY(QDir(dir).isEmpty());
    }

    void disjointLocationsRemainUntouched()
    {
        QTemporaryDir root;
        QVERIFY(prepare(root.path()));
        for (const auto &name : {"data/keep", "media/keep"}) {
            QFile file(root.filePath(name));
            QVERIFY(file.open(QFile::WriteOnly));
            QCOMPARE(file.write(name), qint64(std::strlen(name)));
        }
        const auto data = snapshot(root.filePath("data"));
        const auto media = snapshot(root.filePath("media"));
        const auto dir = root.filePath("config");
        DesktopActivation owner(dir);
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        const auto before = snapshot(root.path());
        QCOMPARE(setup(root.path(), owner, [](auto, auto) { return false; },
                       [](Step, int) { return true; }), Result::Cancelled);
        QCOMPARE(snapshot(root.path()), before);
        QCOMPARE(setup(root.path(), owner, [](auto, auto) { return true; },
                       [](Step, int) { return true; }), Result::Completed);
        QCOMPARE(snapshot(root.filePath("data")), data);
        QCOMPARE(snapshot(root.filePath("media")), media);
    }

    void noWritesBeforeConfirmation()
    {
        for (const auto mode : {"cancel", "move", "media", "release", "reacquire", "replace", "conflict"}) {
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
                if (mode == QByteArray("media"))
                    return QDir(root.path()).rename("media", "saved") && QDir(root.path()).mkdir("media");
                if (mode == QByteArray("release"))
                    owner.release();
                if (mode == QByteArray("reacquire") || mode == QByteArray("replace")) {
                    owner.release();
                    if (mode == QByteArray("replace")
                        && (!QDir(root.path()).rename("config", "original")
                            || !QDir(root.path()).mkdir("config", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)))
                        return false;
                    return owner.startForSetup(false, false, {}, {}, {}) == DesktopActivation::StartResult::Owner;
                }
                if (mode == QByteArray("conflict")) {
                    QFile file(dir + "/settings-v1.ini");
                    return file.open(QIODevice::NewOnly | QIODevice::WriteOnly) && file.write("keep") == 4;
                }
                return mode != QByteArray("cancel");
            }, [](Step, int) { qFatal("Unexpected publication"); return false; });
            QVERIFY(asked);
            QCOMPARE(result, mode == QByteArray("cancel") ? Result::Cancelled : Result::Conflict);
            owner.release();
            if (mode == QByteArray("replace"))
                QVERIFY(QDir(root.filePath("original")).isEmpty());
            const auto entries = QDir(dir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
            if (mode == QByteArray("conflict")) {
                QCOMPARE(entries, QStringList{"settings-v1.ini"});
                QCOMPARE(bytes(dir + "/settings-v1.ini"), QByteArray("keep"));
            } else {
                QVERIFY(entries.isEmpty());
            }
        }
    }

    void withdrawnConsent()
    {
        for (bool afterPending : {false, true}) {
            QTemporaryDir root;
            QVERIFY(prepare(root.path()));
            const auto dir = root.filePath("config");
            DesktopActivation owner(dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            const auto data = inspectRecoverySelection(root.filePath("data"));
            const auto media = inspectRecoverySelection(root.filePath("media"));
            StorageRecoveryReview review;
            review.select(Location::Data, data);
            review.select(Location::Media, media);
            QVERIFY(review.confirm(Location::Data, data));
            QVERIFY(review.confirm(Location::Media, media));
            QVERIFY(review.review(data, media));
            const auto before = snapshot(root.path());
            const auto result = FirstSetup(owner, dir).create(review, data, media, [&](auto, auto) {
                if (!afterPending)
                    review.cancel();
                return true;
            }, [&](Step, int) {
                review.cancel();
                return true;
            });
            QVERIFY(!review.reviewed());
            QCOMPARE(result, afterPending ? Result::Recovery : Result::Conflict);
            if (afterPending) {
                QVERIFY(bytes(dir + "/setup-v1.json").contains("\"pending\""));
                QVERIFY(!QFileInfo::exists(dir + "/settings-v1.ini"));
            } else {
                QCOMPARE(snapshot(root.path()), before);
            }
        }
    }

    void conflictAfterPending()
    {
        for (const QByteArray mode : {"reacquire", "record", "config"}) {
            QTemporaryDir root;
            QVERIFY(prepare(root.path()));
            const auto dir = root.filePath("config");
            DesktopActivation owner(dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            const auto record = dir + "/setup-v1.json";
            const auto config = dir + "/settings-v1.ini";
            bool injected = false;
            const auto result = setup(root.path(), owner, [](auto, auto) { return true; }, [&](Step step, int) {
                if (step != Step::Pending)
                    return false;
                if (mode == "reacquire") {
                    owner.release();
                    injected = owner.startForSetup(false, false, {}, {}, {}) == DesktopActivation::StartResult::Owner;
                } else {
                    QFile file(mode == "record" ? record : config);
                    injected = file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write("foreign") == 7;
                }
                return injected;
            });
            QVERIFY(injected);
            QCOMPARE(result, Result::Recovery);
            if (mode == "record")
                QCOMPARE(bytes(record), QByteArray("foreign"));
            else
                QVERIFY(bytes(record).contains("\"pending\""));
            if (mode == "config")
                QCOMPARE(bytes(config), QByteArray("foreign"));
            else
                QVERIFY(!QFileInfo::exists(config));
        }
    }

    void lateOwnershipLoss()
    {
        for (auto boundary : {Step::Preferences, Step::Completed}) {
            QTemporaryDir root;
            QVERIFY(prepare(root.path()));
            const auto dir = root.filePath("config");
            DesktopActivation owner(dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            FirstSetup stale(owner, dir);
            bool reacquired = false;
            const auto result = setup(root.path(), owner, [](auto, auto) { return true; }, [&](Step step, int) {
                if (step == boundary) {
                    owner.release();
                    reacquired = owner.startForSetup(false, false, {}, {}, {}) == DesktopActivation::StartResult::Owner;
                }
                return true;
            });
            QVERIFY(reacquired);
            const bool completed = boundary == Step::Completed;
            QCOMPARE(result, completed ? Result::DurabilityUnknown : Result::Recovery);
            QVERIFY(bytes(dir + "/setup-v1.json").contains(completed ? "\"completed\"" : "\"pending\""));
            QVERIFY(!bytes(dir + "/settings-v1.ini").isEmpty());
            const auto before = snapshot(root.path());
            QCOMPARE(stale.reopen(), Result::Recovery);
            QCOMPARE(FirstSetup(owner, dir).reopen(), completed ? Result::Completed : Result::Recovery);
            QCOMPARE(snapshot(root.path()), before);
        }
    }

    void freshDefaultsRequireBlankStorage()
    {
        QTemporaryDir root;
        QVERIFY(prepare(root.path()));
        const auto dir = root.filePath("config");
        const auto expected = root.filePath("data/osmlin");
        DesktopActivation owner(dir);
        QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
        const FirstSetup transaction(owner, dir);
        const auto sync = [](Step, int) { return true; };
        const auto accept = [](auto, auto) { return true; };
        const auto reject = [&](const QString &path) {
            const auto before = snapshot(root.path());
            QCOMPARE(transaction.createDefaults(path, accept, sync), Result::Conflict);
            QCOMPARE(snapshot(root.path()), before);
        };
        const auto initial = snapshot(root.path());
        bool pathsShown = false;
        QCOMPARE(transaction.createDefaults(expected, [&](QString data, QString media) {
            pathsShown = data == expected && media == expected + "/avnotes";
            return false;
        }, sync), Result::Cancelled);
        QVERIFY(pathsShown);
        QCOMPARE(snapshot(root.path()), initial);
        reject(root.filePath("missing/osmlin"));
        reject(root.filePath("data/other"));
        reject(dir + "/osmlin");
        QVERIFY(QDir().mkdir(expected));
        reject(expected);
        QVERIFY(QDir().rmdir(expected));
        QFile unknown(dir + "/unknown");
        QVERIFY(unknown.open(QFile::WriteOnly));
        QCOMPARE(unknown.write("keep"), 4);
        unknown.close();
        reject(expected);
        QVERIFY(unknown.remove());
        bool pendingFirst = false;
        QCOMPARE(transaction.createDefaults(expected, accept, [&](Step step, int) {
            if (step == Step::Pending)
                pendingFirst = !QFileInfo::exists(expected) && bytes(dir + "/setup-v1.json").contains("\"pending\"");
            return false;
        }), Result::DurabilityUnknown);
        QVERIFY(pendingFirst);
        QVERIFY(!QFileInfo::exists(expected));
        reject(expected);
    }

    void vanishedDefaultsAreNeverRecreated()
    {
        for (const QString &suffix : {QString(), QString("/avnotes")}) {
            QTemporaryDir root;
            QVERIFY(prepare(root.path()));
            const auto dir = root.filePath("config");
            const auto expected = root.filePath("data/osmlin");
            DesktopActivation owner(dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            const FirstSetup transaction(owner, dir);
            const auto accept = [](auto, auto) { return true; };
            const auto sync = [](Step, int) { return true; };
            QCOMPARE(transaction.createDefaults(expected, accept, sync), Result::Completed);
            const auto path = expected + suffix;
            QVERIFY(QDir().rename(path, path + "-old"));
            for (int replacement = 0; replacement < 3; ++replacement) {
                if (replacement == 1)
                    QVERIFY(QFile::link(path + "-old", path));
                if (replacement == 2) {
                    QVERIFY(QFile::remove(path));
                    QVERIFY(QDir().mkpath(expected + "/avnotes"));
                }
                const auto before = snapshot(root.path());
                QCOMPARE(transaction.reopen(expected), Result::Recovery);
                QCOMPARE(transaction.createDefaults(expected, accept, sync), Result::Conflict);
                QCOMPARE(snapshot(root.path()), before);
            }
        }
    }

    void refusedMoveDoesNotRecreateImplicitMedia()
    {
        for (bool media : {false, true}) {
            QTemporaryDir root;
            QVERIFY(prepare(root.path()));
            const auto dir = root.filePath("config");
            const auto data = root.filePath("data/osmlin");
            const auto library = data + "/avnotes";
            const auto destination = QUrl::fromLocalFile(root.filePath("media"));
            DesktopActivation owner(dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            const FirstSetup transaction(owner, dir);
            QCOMPARE(transaction.createDefaults(data, [](auto, auto) { return true; },
                                                [](Step, int) { return true; }), Result::Completed);
            QSettings settings(dir + "/settings-v1.ini", QSettings::IniFormat);
            const auto originalData = inspectRecoverySelection(data);
            const auto originalMedia = inspectRecoverySelection(library);
            StorageLocation location(settings, data, [&](const QString &current, const QString &notes) {
                return recoverySelectionUnchanged(originalData, inspectRecoverySelection(current))
                    && recoverySelectionUnchanged(originalMedia, inspectRecoverySelection(notes));
            });
            QVERIFY(location.available());
            QFile note(library + "/keep.jpg");
            QVERIFY(note.open(QIODevice::WriteOnly));
            QCOMPARE(note.write("keep"), 4);
            note.close();
            const auto saved = root.filePath("original");
            for (bool scheduled : {false, true}) {
                if (scheduled)
                    QVERIFY(location.schedule(destination, media));
                QVERIFY(QDir().rename(library, saved));
                for (int replacement = 0; replacement < 3; ++replacement) {
                    if (replacement == 1)
                        QVERIFY(QFile::link(saved, library));
                    if (replacement == 2) {
                        QVERIFY(QFile::remove(library));
                        QVERIFY(QDir().mkdir(library));
                    }
                    const auto before = snapshot(root.path());
                    QVERIFY(!location.available());
                    if (scheduled)
                        QVERIFY(!location.migrate());
                    else
                        QVERIFY(!location.schedule(destination, media));
                    QVERIFY(!location.error().isEmpty());
                    QCOMPARE(location.pending(), scheduled);
                    QVERIFY(!location.busy());
                    QCOMPARE(snapshot(root.path()), before);
                    QCOMPARE(QFileInfo(library).isSymLink(), replacement == 1);
                }
                QVERIFY(QDir().rmdir(library));
                QVERIFY(QDir().rename(saved, library));
                QVERIFY(location.available());
            }
        }
    }

    void coldScheduledMoveRequiresOriginalMedia()
    {
        const auto stage = qEnvironmentVariable("OSMLIN_MOVE_TEST_STAGE");
        if (!stage.isEmpty()) {
            QFile input;
            QVERIFY(input.open(stdin, QIODevice::ReadOnly));
            const auto root = QString::fromUtf8(input.readAll());
            QVERIFY(QFileInfo(root).canonicalFilePath() == root && !root.isEmpty());
            QVERIFY(QFileInfo(root).fileName().startsWith("osmlin-move-test-"));
            const auto dir = root + "/config";
            const auto data = root + "/data/osmlin";
            const auto library = data + "/avnotes";
            DesktopActivation owner(dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            const bool media = stage.endsWith("-media");
            const bool schedule = stage.startsWith("schedule-");
            FirstSetup transaction(owner, dir);
            if (schedule) {
                QCOMPARE(transaction.createDefaults(data, [](auto, auto) { return true; },
                                                     [](Step, int) { return true; }), Result::Completed);
                QFile note(library + "/keep.jpg");
                QVERIFY(note.open(QIODevice::NewOnly | QIODevice::WriteOnly));
                QCOMPARE(note.write("keep"), 4);
            }
            const auto record = QJsonDocument::fromJson(bytes(dir + "/setup-v1.json")).object();
            const auto original = [&](const QString &key) {
                const auto item = record.value(key).toObject();
                return StorageRecoverySelection{{item.value("path").toString(),
                    QByteArray::fromBase64(item.value("device").toString().toLatin1()), {}},
                    item.value("dev").toString().toULongLong(), item.value("ino").toString().toULongLong()};
            };
            const auto oldData = original("data"), oldMedia = original("media");
            QSettings settings(dir + "/settings-v1.ini", QSettings::IniFormat);
            StorageLocation location(settings, data, [&](const QString &current, const QString &notes) {
                return recoverySelectionUnchanged(oldData, inspectRecoverySelection(current))
                    && recoverySelectionUnchanged(oldMedia, inspectRecoverySelection(notes));
            });
            if (schedule) {
                QVERIFY(location.schedule(QUrl::fromLocalFile(root + "/media"), media));
                QVERIFY(location.pending());
            } else {
                QVERIFY(location.pending());
                QCOMPARE(settings.value("storage/pendingMedia").toBool(), media);
                QCOMPARE(transaction.reopen(data), Result::Recovery);
                if (stage.startsWith("refuse-")) {
                    QVERIFY(!location.available());
                    QVERIFY(!location.migrate());
                    QVERIFY(location.pending());
                    QVERIFY(!location.error().isEmpty());
                } else {
                    QVERIFY(stage.startsWith("retry-"));
                    QVERIFY(location.available());
                    QVERIFY2(location.migrate(), qPrintable(location.error()));
                    QVERIFY(!location.pending());
                    QVERIFY(location.mediaPath().startsWith(root + "/media/osmlin-"));
                    QCOMPARE(bytes(location.mediaPath() + "/keep.jpg"), QByteArray("keep"));
                    QCOMPARE(bytes(library + "/keep.jpg"), QByteArray("keep"));
                    // This isolated legacy copy does not commit a new setup generation.
                    QCOMPARE(transaction.reopen(data), Result::Recovery);
                }
            }
            qInfo().noquote() << "MOVE_CHECKED" << stage;
            return;
        }
        for (const QString &kind : {QStringLiteral("data"), QStringLiteral("media")}) {
            QTemporaryDir root(QDir::tempPath() + "/osmlin-move-test-XXXXXX");
            QVERIFY(prepare(root.path()));
            const auto run = [&](QString operation) {
                const auto name = operation + "-" + kind;
                QProcess child;
                auto env = QProcessEnvironment::systemEnvironment();
                env.insert("OSMLIN_MOVE_TEST_STAGE", name);
                child.setProcessEnvironment(env);
                child.setProcessChannelMode(QProcess::MergedChannels);
                child.start(QCoreApplication::applicationFilePath(), {"coldScheduledMoveRequiresOriginalMedia"});
                child.write(root.path().toUtf8());
                child.closeWriteChannel();
                QVERIFY(child.waitForFinished(15000));
                const auto log = child.readAll();
                QVERIFY2(child.exitStatus() == QProcess::NormalExit && !child.exitCode()
                    && log.contains("MOVE_CHECKED " + name.toUtf8()), log.constData());
            };
            run("schedule");
            if (QTest::currentTestFailed()) return;
            const auto library = root.filePath("data/osmlin/avnotes");
            const auto saved = root.filePath("original");
            QVERIFY(QDir().rename(library, saved));
            const auto before = snapshot(root.path());
            run("refuse");
            QCOMPARE(snapshot(root.path()), before);
            QVERIFY(!QFileInfo::exists(library));
            QVERIFY(QDir().rename(saved, library));
            run("retry");
            if (QTest::currentTestFailed()) return;
            QCOMPARE(bytes(library + "/keep.jpg"), QByteArray("keep"));
        }
    }

    void unexpectedSiblingsBlockProgress()
    {
        for (auto boundary : {Step::Pending, Step::DataCreated, Step::MediaCreated, Step::Preferences, Step::Completed}) {
            QTemporaryDir root;
            QVERIFY(prepare(root.path()));
            const auto dir = root.filePath("config");
            const auto expected = root.filePath("data/osmlin");
            DesktopActivation owner(dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            FirstSetup transaction(owner, dir);
            QMap<QString, QByteArray> before;
            const auto inject = [&](Step step, int) {
                if (step != boundary)
                    return true;
                QFile foreign(dir + "/.unrecognized");
                if (!foreign.open(QIODevice::NewOnly | QIODevice::WriteOnly) || foreign.write("keep") != 4)
                    return false;
                foreign.close();
                before = snapshot(root.path());
                return true;
            };
            QCOMPARE(transaction.createDefaults(expected, [](auto, auto) { return true; }, inject), Result::Recovery);
            QVERIFY(!before.isEmpty());
            QCOMPARE(transaction.reopen(expected), Result::Recovery);
            QCOMPARE(snapshot(root.path()), before);
        }
    }

    void interruptedSetup()
    {
        auto action = qEnvironmentVariable("OSMLIN_SETUP_TEST_ACTION");
        if (!action.isEmpty()) {
            const bool defaults = action.startsWith("default-");
            if (defaults)
                action.remove(0, 8);
            QFile input;
            QVERIFY(input.open(stdin, QIODevice::ReadOnly));
            const auto root = QString::fromUtf8(input.readAll());
            QVERIFY(!root.isEmpty() && QFileInfo(root).isAbsolute());
            QVERIFY(QFileInfo(root).fileName().startsWith("osmlin-first-setup-test-"));
            const auto dir = root + "/config";
            DesktopActivation owner(dir);
            QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
            const auto defaultPath = root + "/data/osmlin";
            if (action.startsWith("read")) {
                const auto expected = action == "read-complete" ? Result::Completed : Result::Recovery;
                QCOMPARE(FirstSetup(owner, dir).reopen(defaults ? defaultPath : QString()), expected);
                if (defaults && expected == Result::Completed) {
                    QSettings settings(dir + "/settings-v1.ini", QSettings::IniFormat);
                    QVERIFY(!settings.contains("storage/media"));
                    QVERIFY(!settings.contains("storage/mediaDevice"));
                    StorageLocation locations(settings, defaultPath);
                    QCOMPARE(locations.dataPath(), defaultPath);
                    QCOMPARE(locations.mediaPath(), defaultPath + "/avnotes");
                    QVERIFY(QFileInfo(locations.mediaPath()).isDir());
                }
                qInfo("REOPEN_CHECKED");
                return;
            }
            const auto sync = [&](Step step, int fd) {
                if (action == "interrupt-" + QString::number(int(step))) {
                    if (::fsync(fd) == 0)
                        ::_exit(42);
                    return false;
                }
                return action != "fail-" + QString::number(int(step));
            };
            const auto consent = [](auto, auto) { return true; };
            const auto result = defaults ? FirstSetup(owner, dir).createDefaults(defaultPath, consent, sync)
                                         : setup(root, owner, consent, sync);
            QCOMPARE(result, action.startsWith("fail") ? Result::DurabilityUnknown : Result::Completed);
            qInfo("WRITE_CHECKED");
            return;
        }
        for (const auto &stage : {"interrupt-0", "interrupt-1", "interrupt-2",
                                  "fail-0", "fail-1", "fail-2", "normal",
                                  "default-interrupt-0", "default-interrupt-3", "default-interrupt-4",
                                  "default-interrupt-1", "default-interrupt-2", "default-normal"}) {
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
                const auto action = operation.startsWith("default-") ? operation.mid(8) : operation;
                const bool interrupted = action.startsWith("interrupt");
                QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == (interrupted ? 42 : 0),
                         output.constData());
                if (!interrupted)
                    QVERIFY2(output.contains(action.startsWith("read") ? "REOPEN_CHECKED" : "WRITE_CHECKED"),
                             output.constData());
            };
            const QString operation = QString::fromLatin1(stage);
            run(operation);
            if (QTest::currentTestFailed())
                return;
            const auto original = bytes(record);
            const bool defaults = operation.startsWith("default-");
            const bool completed = operation.endsWith('2') || operation.endsWith("normal");
            QVERIFY(original.contains(completed ? "\"completed\"" : "\"pending\""));
            QCOMPARE(QFileInfo::exists(config), completed || operation.endsWith('1'));
            if (defaults) {
                QCOMPARE(QFileInfo(home.filePath("data/osmlin")).isDir(), !operation.endsWith('0'));
                QCOMPARE(QFileInfo(home.filePath("data/osmlin/avnotes")).isDir(),
                         !operation.endsWith('0') && !operation.endsWith('3'));
            }
            if (operation.endsWith("normal")) {
                QSettings settings(config, QSettings::IniFormat);
                settings.setValue("unrelated/key", "preserved");
                settings.sync();
                QCOMPARE(settings.status(), QSettings::NoError);
            }
            const auto prefs = bytes(config);
            const QString prefix = defaults ? QStringLiteral("default-") : QString();
            run(prefix + (completed ? "read-complete" : "read-recovery"));
            QCOMPARE(bytes(record), original);
            QCOMPARE(bytes(config), prefs);
            if (operation == "default-normal") {
                for (const auto name : {"setup-v1.next", "settings-v2.ini", ".backup", "osmlin.conf"}) {
                    QFile sibling(dir + "/" + name);
                    QVERIFY(sibling.open(QIODevice::NewOnly | QIODevice::WriteOnly));
                    QCOMPARE(sibling.write("preserve"), 8);
                    sibling.close();
                    const auto before = snapshot(home.path());
                    run("default-read-recovery");
                    QCOMPARE(snapshot(home.path()), before);
                    QVERIFY(sibling.remove());
                }
                const auto media = home.filePath("data/osmlin/avnotes");
                QFile keep(media + "/original.jpg");
                QVERIFY(keep.open(QIODevice::NewOnly | QIODevice::WriteOnly));
                QCOMPARE(keep.write("synthetic"), 9);
                keep.close();
                QVERIFY(QDir().rename(media, media + "-saved"));
                for (int replacement = 0; replacement < 3; ++replacement) {
                    if (replacement == 1)
                        QVERIFY(QFile::link(media + "-saved", media));
                    if (replacement == 2) {
                        QVERIFY(QFile::remove(media));
                        QVERIFY(QDir().mkdir(media));
                    }
                    const auto before = snapshot(home.path());
                    run("default-read-recovery");
                    QCOMPARE(snapshot(home.path()), before);
                    QCOMPARE(bytes(media + "-saved/original.jpg"), QByteArray("synthetic"));
                }
                QVERIFY(QDir().rmdir(media));
                QVERIFY(QDir().rename(media + "-saved", media));
                run("default-read-complete");
            }
            if (operation.endsWith("normal")) {
                {
                    QSettings replacement(config, QSettings::IniFormat);
                    replacement.setValue("setup/id", "different");
                    replacement.sync();
                }
                const auto changed = bytes(config);
                run(prefix + "read-recovery");
                QCOMPARE(bytes(config), changed);
                QCOMPARE(bytes(record), original);
            }
        }
    }
};

QTEST_GUILESS_MAIN(FirstSetupTest)
#include "FirstSetupTest.moc"
