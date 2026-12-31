#include "mapview/media/MediaNotesTest.h"
#include "mapview/media/MediaTestSupport.h"
#include "media/MediaCapture.h"
#include "media/MediaNotes.h"
#include "settings/ApplicationProfiles.h"
#include "settings/StorageRecoveryCandidate.h"

#include <QAudioDevice>
#include <QCamera>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MediaTestSupport;

void MediaNotesTest::preservesStagedPhotoDuringStorageChanges()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto library = root.filePath("avnotes");
    const auto moved = root.filePath("moved");
    QVERIFY(QDir().mkdir(library));
    const auto confirmed = inspectRecoverySelection(library);
    QVERIFY(confirmed.candidate.error.isEmpty());
    QSettings settings(root.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(library, settings, profiles, [&](const QString &path) {
        return recoverySelectionUnchanged(confirmed, inspectRecoverySelection(path));
    });
    const auto read = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    enum Action { Retry, Discard, Destroy, ReplaceStageDiscard, ReplaceStageDestroy };
    for (auto action : {Retry, Discard, Destroy, ReplaceStageDiscard, ReplaceStageDestroy}) {
        auto capture = std::make_unique<MediaCapture>(notes, [] { return std::unique_ptr<QCamera>(); },
                                                     [] { return QAudioDevice(); });
        QSignalSpy saved(capture.get(), &MediaCapture::saved);
        QVERIFY(capture->prepare(QPointF(1, 2)));
        QVERIFY(capture->prepareStaging());
        const auto path = capture->m_staging->path();
        QVERIFY(path.startsWith("/proc/self/fd/"));
        const auto leaf = "/" + QFileInfo(path).fileName();
        capture->m_photoPath = path + "/photo.jpg";
        QVERIFY(writeFixture(capture->m_photoPath, "synthetic photo"));
        capture->setState(MediaCapture::ReviewingPhoto);
        const bool replaceStage = action == ReplaceStageDiscard || action == ReplaceStageDestroy;
        const auto displaced = replaceStage ? library + leaf : library;
        QVERIFY(QDir().rename(displaced, moved));
        const auto original = moved + (replaceStage ? QString() : leaf) + "/photo.jpg";
        QCOMPARE(read(original), "synthetic photo");
        capture->save();
        QCOMPARE(capture->state(), MediaCapture::ReviewingPhoto);
        QCOMPARE(saved.size(), 0);
        QVERIFY(!QFileInfo::exists(displaced));
        QVERIFY(QDir().mkdir(displaced));
        const auto replacement = library + leaf;
        if (!replaceStage)
            QVERIFY(QDir().mkdir(replacement));
        QVERIFY(writeFixture(replacement + "/photo.jpg", "unrelated"));
        capture->save();
        QCOMPARE(saved.size(), 0);
        QCOMPARE(capture->state(), MediaCapture::ReviewingPhoto);
        QCOMPARE(read(original), "synthetic photo");
        QCOMPARE(read(replacement + "/photo.jpg"), "unrelated");
        if (action == Retry) {
            QVERIFY(QDir().rename(library, root.filePath("replacement")));
            QVERIFY(QDir().rename(moved, library));
            capture->save();
            QCOMPARE(capture->state(), MediaCapture::Idle);
            QCOMPARE(saved.size(), 1);
            const auto id = saved.first().first().toString();
            QVERIFY(!id.isEmpty() && !id.contains('/'));
            QCOMPARE(read(library + "/" + id), "synthetic photo");
            QVERIFY(!QFileInfo::exists(library + leaf));
            capture->save();
            QCOMPARE(saved.size(), 1);
            continue;
        }
        if (action == Discard || action == ReplaceStageDiscard)
            capture->discard();
        capture.reset();
        QCOMPARE(saved.size(), 0);
        QCOMPARE(read(replacement + "/photo.jpg"), "unrelated");
        if (replaceStage)
            QCOMPARE(read(original), "synthetic photo");
        else
            QVERIFY(!QFileInfo::exists(moved + leaf));
        QVERIFY(QDir().rename(displaced, root.filePath(QString::number(action))));
        QVERIFY(QDir().rename(moved, displaced));
    }
}
