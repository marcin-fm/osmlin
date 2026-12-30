#include "mapview/media/MediaNotesTest.h"
#include "mapview/media/MediaTestSupport.h"
#include "places/Favorites.h"
#include "plugins/BundledPlugins.h"
#include "media/MediaNotes.h"
#include "settings/ApplicationProfiles.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJSValue>
#include <QLineF>
#include <QMediaPlayer>
#include <QPointingDevice>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRectF>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

using namespace MediaTestSupport;

namespace {
void longPress(QQuickWindow *window, QPointingDevice *touch, const QPoint &point)
{
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
    QTest::touchEvent(window, touch).release(0, point, window);
}

void openMediaNotesAction(QQmlApplicationEngine &engine, BundledPlugins &plugins,
                          MediaNotes &notes, QQuickWindow *&window, Favorites *favorites = nullptr)
{
    QVariantMap properties{{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                           {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}};
    if (favorites)
        properties.insert(QStringLiteral("favorites"), QVariant::fromValue(favorites));
    engine.setInitialProperties(properties);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
}

}


static void verifyUnavailableAudio(const QTemporaryDir &directory, QQuickWindow *window,
                                   QPointingDevice *touch, const QPointer<QMediaPlayer> &player,
                                   const QPoint &stalePoint)
{
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    QTRY_VERIFY(item("mediaNote-2") && item("mediaNote-2")->isVisible());
    QVERIFY(player);
    QVERIFY(tapMediaItem(window, touch, "mediaNote-2"));
    QTRY_COMPARE(player->source(), QUrl::fromLocalFile(directory.filePath(QStringLiteral("avnotes/C.wav"))));
    QTRY_COMPARE(player->mediaStatus(), QMediaPlayer::InvalidMedia);
    QTRY_VERIFY(item("mediaPlaybackError") && item("mediaPlaybackError")->isVisible());
    QVERIFY(!item("mediaNoteDuration")->isVisible());
    QVERIFY(item("mediaNoteDuration")->property("detailValue").toString().isEmpty());
    QObject *durationTapHandler = nullptr;
    for (auto *child : item("mediaNoteDuration")->children()) {
        if (child->inherits("QQuickTapHandler")) {
            durationTapHandler = child;
            break;
        }
    }
    QVERIFY(durationTapHandler);
    QGuiApplication::clipboard()->setText(QStringLiteral("unavailable-sentinel"));
    QVERIFY(QMetaObject::invokeMethod(durationTapHandler, "longPressed"));
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("unavailable-sentinel"));
    longPress(window, touch, stalePoint);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("unavailable-sentinel"));
    QVERIFY(!item("mediaPlaybackError")->property("text").toString().isEmpty());
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    QTRY_VERIFY(item("mediaNote-3") && item("mediaNote-3")->isVisible());
    QVERIFY(QFile::remove(QDir(directory.filePath(QStringLiteral("avnotes"))).filePath(QStringLiteral("D.wav"))));
    QVERIFY(tapMediaItem(window, touch, "mediaNote-3"));
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("no longer available")));
    QTest::qWait(1000);
    saveScreenshot(window, QStringLiteral("phone-media-audio-error.png"));
}

void MediaNotesTest::autoplaysAudioLibraryRowWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    const auto source = directory.filePath(QStringLiteral("A.wav"));
    QVERIFY(writeWaveFixture(source, 30000));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
    const auto corrupt = directory.filePath(QStringLiteral("C.wav"));
    const auto missing = directory.filePath(QStringLiteral("D.wav"));
    QVERIFY(writeFixture(corrupt, "not audio"));
    QVERIFY(writeWaveFixture(missing, 30000));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(corrupt)));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(missing)));
    const auto video = directory.filePath(QStringLiteral("B.webm"));
    QVERIFY(QFile::copy(QFINDTESTDATA("../../fixtures/media-details.webm"), video));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(video)));

    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    QPointer<QMediaPlayer> player(window->findChild<QMediaPlayer *>(QStringLiteral("mediaNotePlayer")));
    QVERIFY(player);
    auto *page = item("mediaNotesPage");
    QVERIFY(page);
    const auto audioSource = QUrl::fromLocalFile(
        directory.filePath(QStringLiteral("avnotes/A.wav")));
    const auto tapAudioRow = [&] {
        QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
        QTRY_VERIFY(page->property("noteId").toString() == QStringLiteral("A.wav")
            && player && player->source() == audioSource
            && player->playbackState() == QMediaPlayer::PlayingState
            && item("openMediaNote") && item("openMediaNote")->isVisible()
            && item("openMediaNote")->property("text").toString() == QStringLiteral("Pause"));
    };
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    tapAudioRow();
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-media-audio-autoplay.png"));
    QVERIFY(tapMediaItem(window, touch, "openMediaNote"));
    const auto copyDuration = [&](const QString &expected) {
        QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
        QTRY_VERIFY(item("mediaNoteDuration") && item("mediaNoteDuration")->isVisible());
        auto *detail = item("mediaNoteDuration");
        revealControl(detail);
        QTRY_COMPARE(detail->property("detailValue").toString(), expected);
        QGuiApplication::clipboard()->clear();
        longPress(window, touch, sceneCenter(detail));
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), expected);
        QCOMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    };
    copyDuration(QStringLiteral("00:30"));
    if (QTest::currentTestFailed())
        return;
    auto *duration = item("mediaNoteDuration");
    const auto stalePoint = sceneCenter(duration);
    QVERIFY(player->setProperty("durationNoteId", QStringLiteral("another-note")));
    QVERIFY(!duration->isVisible());
    QVERIFY(duration->property("detailValue").toString().isEmpty());
    QGuiApplication::clipboard()->setText(QStringLiteral("unchanged"));
    longPress(window, touch, stalePoint);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("unchanged"));
    QVERIFY(player->setProperty("durationNoteId", QStringLiteral("A.wav")));
    QTRY_COMPARE(duration->property("detailValue").toString(), QStringLiteral("00:30"));
    bool sawLoading = false;
    bool staleDuringLoading = false;
    QObject loadingContext;
    const auto loadingConnection = connect(player, &QMediaPlayer::mediaStatusChanged, &loadingContext,
        [&](QMediaPlayer::MediaStatus status) {
            if (status == QMediaPlayer::LoadingMedia) {
                sawLoading = true;
                staleDuringLoading |= duration->isVisible()
                    || !duration->property("detailValue").toString().isEmpty();
            }
        });
    QVERIFY(tapMediaItem(window, touch, "nextMediaNote"));
    QCOMPARE(item("mediaNotesPage")->property("noteId").toString(), QStringLiteral("B.webm"));
    QTRY_VERIFY(sawLoading);
    QVERIFY(!staleDuringLoading);
    disconnect(loadingConnection);
    copyDuration(QStringLiteral("00:02"));
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-media-duration-copy.png"));
    QVERIFY(tapMediaItem(window, touch, "previousMediaNote"));
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    QVERIFY(tapMediaItem(window, touch, "openMediaNote"));
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Pause"));
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    verifyUnavailableAudio(directory, window, touch, player, stalePoint);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QVERIFY(player);
    tapAudioRow();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tapMediaItem(window, touch, "openMediaNote"));
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    QTRY_VERIFY(!item("mediaPlaybackError")->isVisible());
}

void MediaNotesTest::showsReadableMediaGridWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    for (int i = 1; i <= 4; ++i) {
        QImage image(400, 225, QImage::Format_RGB32);
        image.fill(i % 2 ? Qt::white : Qt::black);
        const auto path = directory.filePath(QStringLiteral("Park%1.png").arg(i, 2, 10, QLatin1Char('0')));
        QVERIFY(image.save(path));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
    }
    notes.setGridView(true);
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    auto *page = mediaItem(window, "mediaNotesPage");
    QVERIFY(page);
    for (int width : {320, 360}) {
        window->resize(width, 580);
        QTRY_COMPARE(window->width(), width);
        QTRY_COMPARE(page->property("gridColumns").toInt(), 2);
        auto *title = mediaItem(window, "mediaNoteTitle-0");
        auto *image = mediaItem(window, "mediaNoteThumbnail-0");
        QVERIFY(title && image);
        QTRY_COMPARE(image->property("status").toInt(), 1);
        QVERIFY(title->width() >= title->property("implicitWidth").toReal());
        QVERIFY(image->width() >= 90);
        QSignalSpy frame(window, &QQuickWindow::frameSwapped);
        window->requestUpdate();
        QTRY_VERIFY(frame.count() > 0);
        saveScreenshot(window, QStringLiteral("media-grid-%1.png").arg(width));
    }
    auto *touch = QTest::createTouchDevice();
    for (int width : {320, 360}) {
        window->resize(width, 580);
        QTRY_COMPARE(window->width(), width);
        for (const char *name : {"mediaNoteMenu-Park01.png", "mediaNoteMenu-Park02.png"}) {
            QVERIFY(tapMediaItem(window, touch, name));
            QTRY_VERIFY(mediaItem(window, "mediaLibraryRename")->isVisible());
            QVERIFY(tapMediaItem(window, touch, "mediaLibraryRename"));
            auto *description = mediaItem(window, "mediaNoteDescription");
            QTRY_VERIFY(description && description->isVisible());
            QTRY_COMPARE(description->property("text").toString(),
                         QFileInfo(QString::fromLatin1(name).mid(14)).completeBaseName());
            QVERIFY(tapMediaItem(window, touch, "cancelMediaNoteRename"));
            QTRY_VERIFY(!description->isVisible());
        }
        QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
        QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("Park01.png"));
        QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
        QTRY_COMPARE(page->property("noteId").toString(), QString());
    }
    notes.setPortraitGridColumns(3);
    QTRY_COMPARE(page->property("gridColumns").toInt(), 3);
    auto *pinch = window->findChild<QObject *>(QStringLiteral("mediaGridPinch"));
    QVERIFY(pinch);
    auto sequence = QTest::touchEvent(window, touch);
    sequence.press(0, QPoint(70, 330), window).press(1, QPoint(290, 330), window).commit();
    sequence.move(0, QPoint(125, 330), window).move(1, QPoint(235, 330), window).commit();
    QTRY_VERIFY(pinch->property("active").toBool());
    sequence.move(0, QPoint(145, 330), window).move(1, QPoint(215, 330), window).commit();
    sequence.release(0, QPoint(145, 330), window).release(1, QPoint(215, 330), window).commit();
    QTRY_VERIFY(!pinch->property("active").toBool());
    QTRY_VERIFY(notes.portraitGridColumns() > 3);
    notes.setPortraitGridColumns(3);
    window->resize(640, 320);
    QTRY_COMPARE(page->property("gridColumns").toInt(), 4);
    notes.setLandscapeGridColumns(5);
    QTRY_COMPARE(page->property("gridColumns").toInt(), 5);
    window->resize(360, 580);
    QTRY_COMPARE(page->property("gridColumns").toInt(), 3);
    MediaNotes reopened(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    QCOMPARE(reopened.portraitGridColumns(), 3);
    QCOMPARE(reopened.landscapeGridColumns(), 5);
}

void MediaNotesTest::restoresViewedMediaPositionWithTouch_data()
{
    QTest::addColumn<bool>("grid");
    QTest::newRow("list") << false;
    QTest::newRow("grid") << true;
}

void MediaNotesTest::restoresViewedMediaPositionWithTouch()
{
    QFETCH(bool, grid);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    for (int i = 1; i <= 21; ++i) {
        QImage image(400, 225, QImage::Format_RGB32);
        image.fill(QColor::fromHsv(i * 15, 200, 210));
        const auto path = directory.filePath(QStringLiteral("Park%1.png").arg(i, 2, 10, QLatin1Char('0')));
        QVERIFY(image.save(path));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
    }
    notes.setGridView(grid);
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    window->resize(360, 580);
    auto *touch = QTest::createTouchDevice();
    auto *page = mediaItem(window, "mediaNotesPage");
    QVERIFY(page);
    QVERIFY(tapMediaItem(window, touch, "mediaNote-20"));
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("Park21.png"));
    auto *heading = mediaItem(window, "mediaNoteName");
    QVERIFY(heading);
    QTRY_VERIFY(heading->mapToScene(QPointF(0, 0)).y() >= 0);
    QVERIFY(tapMediaItem(window, touch, "previousMediaNote"));
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("Park20.png"));
    QVERIFY(tapMediaItem(window, touch, "nextMediaNote"));
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("Park21.png"));
    QVERIFY(tapMediaItem(window, touch, "previousMediaNote"));
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("Park20.png"));
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    QTRY_COMPARE(page->property("noteId").toString(), QString());
    auto *row = mediaItem(window, "mediaNote-19");
    QVERIFY(row);
    QTRY_VERIFY(row->mapToScene(QPointF(0, 0)).y() >= 0
                && row->mapToScene(QPointF(0, row->height())).y() <= window->height());
    // Re-enter before a queued restoration can apply to the next viewer.
    QVERIFY(page->setProperty("returnNoteId", QStringLiteral("Park01.png")));
    QVERIFY(page->setProperty("restorePending", true));
    QVERIFY(tapMediaItem(window, touch, "mediaNote-19"));
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("Park20.png"));
    QVERIFY(!page->property("restorePending").toBool());
    QTRY_VERIFY(heading->mapToScene(QPointF(0, 0)).y() >= 0);
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    QTRY_COMPARE(page->property("noteId").toString(), QString());
    QTRY_VERIFY(!page->property("restorePending").toBool());
    auto *flick = page->property("flickable").value<QQuickItem *>();
    QVERIFY(flick);
    const qreal before = flick->property("contentY").toReal();
    QVERIFY(before > flick->property("originY").toReal());
    QVERIFY(page->setProperty("returnNoteId", QStringLiteral("Park21.png")));
    QVERIFY(page->setProperty("restorePending", true));
    const QPoint start(180, 240);
    const QPoint end(180, 440);
    QTest::touchEvent(window, touch).press(0, start, window);
    for (int i = 1; i <= 8; ++i) {
        QTest::touchEvent(window, touch).move(0, start + (end - start) * i / 8, window);
        QTest::qWait(20);
    }
    QTest::touchEvent(window, touch).release(0, end, window);
    QTRY_VERIFY(!page->property("restorePending").toBool());
    QTRY_VERIFY(flick->property("contentY").toReal() < before);
    QVERIFY(page->property("returnNoteId").toString().isEmpty());
}

void MediaNotesTest::restoresRemovedMediaPositionWithTouch_data()
{
    QTest::addColumn<bool>("grid");
    QTest::newRow("list") << false;
    QTest::newRow("grid") << true;
}

void MediaNotesTest::restoresRemovedMediaPositionWithTouch()
{
    QFETCH(bool, grid);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    QImage image(400, 225, QImage::Format_RGB32);
    image.fill(Qt::red);
    for (const char *name : {"A.png", "B.png"}) {
        const auto path = directory.filePath(QString::fromLatin1(name));
        QVERIFY(image.save(path));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
    }
    notes.setGridView(grid);
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    auto *page = mediaItem(window, "mediaNotesPage");
    QVERIFY(page);
    QVERIFY(tapMediaItem(window, touch, "mediaNote-1"));
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("B.png"));
    QVERIFY(notes.removeNote(QStringLiteral("B.png")));
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    QTRY_COMPARE(page->property("noteId").toString(), QString());
    QTRY_VERIFY(page->property("returnNoteId").toString().isEmpty());
    QVERIFY(mediaItem(window, "mediaNote-0"));
}

void MediaNotesTest::zoomsMediaPhotoWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    QImage image(240, 240, QImage::Format_RGB32);
    image.fill(Qt::red);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 120; x < image.width(); ++x)
            image.setPixelColor(x, y, Qt::blue);
    for (const auto &name : {QStringLiteral("A.png"), QStringLiteral("B.png")}) {
        const auto path = directory.filePath(name);
        QVERIFY(image.save(path));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
    }
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
    auto *page = item("mediaNotesPage");
    QVERIFY(page);
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("A.png"));
    QTRY_VERIFY(item("mediaNotePhotoPreview") && item("mediaNotePhotoPreview")->isVisible());
    auto *photo = item("mediaNotePhotoPreview");
    QTRY_COMPARE(photo->property("status").toInt(), 1);
    const auto chromeVisible = [&]() {
        return item("mediaNoteName") && item("mediaNoteName")->isVisible()
            && item("mediaNoteCreated") && item("mediaNoteCreated")->isVisible()
            && item("showAllMediaNotes") && item("showAllMediaNotes")->isVisible();
    };
    QVERIFY(chromeVisible());
    revealControl(photo);
    const auto center = sceneCenter(photo);
    QTest::touchEvent(window, touch).press(0, center - QPoint(30, 0)).press(1, center + QPoint(30, 0));
    QTest::qWait(100);
    QTest::touchEvent(window, touch).move(0, center - QPoint(55, 0)).move(1, center + QPoint(55, 0));
    QTest::qWait(100);
    QTest::touchEvent(window, touch).move(0, center - QPoint(100, 0)).move(1, center + QPoint(100, 0));
    QTest::qWait(100);
    QTest::touchEvent(window, touch).release(0, center - QPoint(100, 0)).release(1, center + QPoint(100, 0));
    QTRY_VERIFY(photo->property("scale").toReal() > 1.1);
    QVERIFY(chromeVisible());
    QVERIFY(photo->property("scale").toReal() <= 3);
    auto *viewport = item("mediaPhotoViewport");
    QVERIFY(viewport);
    const auto drag = [&](int delta) {
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::qWait(100);
        QTest::touchEvent(window, touch).move(0, center + QPoint(0, delta / 2), window);
        QTest::qWait(100);
        QTest::touchEvent(window, touch).move(0, center + QPoint(0, delta), window);
        QTest::qWait(100);
        QTest::touchEvent(window, touch).release(0, center + QPoint(0, delta), window);
    };
    drag(120);
    QTRY_VERIFY(viewport->property("panY").toReal() > 0);
    QVERIFY(viewport->property("panY").toReal() <= viewport->property("maxPanY").toReal());
    saveScreenshot(window, QStringLiteral("phone-media-photo-zoom.png"));
    drag(-120);
    QTRY_VERIFY(viewport->property("panY").toReal() < 0);
    QVERIFY(viewport->property("panY").toReal() >= -viewport->property("maxPanY").toReal());
    QVERIFY(tapMediaItem(window, touch, "nextMediaNote"));
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("B.png"));
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTRY_COMPARE(viewport->property("panY").toReal(), 0.0);
    QTRY_COMPARE(photo->property("status").toInt(), 1);
    QTRY_VERIFY(chromeVisible());
    const QPoint offCenter = center + QPoint(0, 60);
    const QPointF tappedImagePoint = photo->mapFromScene(offCenter);
    const auto doubleTap = [window, touch](const QPoint &point) {
        for (int i = 0; i < 2; ++i) {
            QTest::touchEvent(window, touch).press(0, point, window);
            QTest::touchEvent(window, touch).release(0, point, window);
            QTest::qWait(80);
        }
    };
    doubleTap(offCenter);
    QVERIFY(photo->property("scale").toReal() > 1.0);
    QVERIFY(photo->property("scale").toReal() < 3.0);
    QTRY_COMPARE(photo->property("scale").toReal(), 3.0);
    QVERIFY(chromeVisible());
    QTRY_VERIFY(viewport->property("panY").toReal() < 0);
    QVERIFY(viewport->property("panY").toReal() >= -viewport->property("maxPanY").toReal());
    const QPointF focusedPoint = photo->mapToScene(tappedImagePoint);
    QVERIFY2(QLineF(focusedPoint, center).length() < 3.0, "Tapped image point should be centered when not clamped");
    saveScreenshot(window, QStringLiteral("phone-media-photo-double-tap.png"));
    QTest::qWait(400);
    doubleTap(center);
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTRY_COMPARE(viewport->property("panY").toReal(), 0.0);
    QTest::qWait(400);
    doubleTap(center);
    QVERIFY(photo->property("scale").toReal() > 1.0);
    QVERIFY(tapMediaItem(window, touch, "previousMediaNote"));
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTest::qWait(450);
    QCOMPARE(photo->property("scale").toReal(), 1.0);
    auto *animation = window->findChild<QObject *>(QStringLiteral("mediaPhotoZoomAnimation"));
    QVERIFY(animation);
    QTest::qWait(400);
    doubleTap(center);
    QVERIFY(animation->property("running").toBool());
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).move(0, center + QPoint(0, 40), window);
    QTest::qWait(40);
    QTest::touchEvent(window, touch).move(0, center + QPoint(0, 80), window);
    QTest::touchEvent(window, touch).release(0, center + QPoint(0, 80), window);
    QTRY_VERIFY(!animation->property("running").toBool());
    QVERIFY(photo->property("scale").toReal() < 3.0);
    saveScreenshot(window, QStringLiteral("phone-media-photo-drag-interrupt.png"));
    QVERIFY(tapMediaItem(window, touch, "nextMediaNote"));
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTest::qWait(400);
    doubleTap(center);
    QVERIFY(animation->property("running").toBool());
    QTest::touchEvent(window, touch).press(0, center - QPoint(30, 0)).press(1, center + QPoint(30, 0));
    QTest::touchEvent(window, touch).move(0, center - QPoint(55, 0)).move(1, center + QPoint(55, 0));
    QTest::qWait(40);
    QTest::touchEvent(window, touch).move(0, center - QPoint(75, 0)).move(1, center + QPoint(75, 0));
    QTest::touchEvent(window, touch).release(0, center - QPoint(75, 0)).release(1, center + QPoint(75, 0));
    QTRY_VERIFY(!animation->property("running").toBool());
    QVERIFY(photo->property("scale").toReal() >= 1.0);
    QVERIFY(photo->property("scale").toReal() <= 3.0);
    QVERIFY(tapMediaItem(window, touch, "previousMediaNote"));
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTest::qWait(400);
    doubleTap(center);
    QTRY_COMPARE(photo->property("scale").toReal(), 3.0);
    saveScreenshot(window, QStringLiteral("phone-media-before-dismiss-zoom.png"));
    QQuickItem *allNotes = nullptr;
    for (auto *candidate : window->findChildren<QQuickItem *>()) {
        if (candidate->property("text").toString() == QStringLiteral("All notes") && candidate->isVisible()) {
            allNotes = candidate;
            break;
        }
    }
    QVERIFY(allNotes);
    revealControl(allNotes);
    const auto backPoint = sceneCenter(allNotes);
    QTest::touchEvent(window, touch).press(0, backPoint, window);
    QTest::touchEvent(window, touch).release(0, backPoint, window);
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
    QTRY_VERIFY(photo->isVisible());
    QTRY_COMPARE(photo->property("status").toInt(), 1);
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTRY_COMPARE(viewport->property("panY").toReal(), 0.0);
    saveScreenshot(window, QStringLiteral("phone-media-reopen-reset.png"));
}

static void importPhotoErrorExamples(MediaNotes &notes, const QTemporaryDir &directory)
{
    const auto valid = directory.filePath(QStringLiteral("A.png"));
    QImage image(20, 20, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(valid));
    const auto corrupt = directory.filePath(QStringLiteral("B.png"));
    const auto missing = directory.filePath(QStringLiteral("C.png"));
    QVERIFY(writeFixture(corrupt, "not a photo"));
    QVERIFY(image.save(missing));
    for (const auto &path : {valid, corrupt, missing})
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
}

static void copyPhotoDetails(QQuickWindow *window, QPointingDevice *touch)
{
    auto *nameDetail = mediaItem(window, "mediaNoteName");
    QVERIFY(nameDetail && nameDetail->isVisible());
    QCOMPARE(nameDetail->property("detailValue").toString(), QStringLiteral("A"));
    const auto copyDetail = [&](QQuickItem *detail, const QString &expected = QString()) {
        QVERIFY(detail && detail->isVisible());
        revealControl(detail);
        if (detail == nameDetail)
            QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
        else
            QGuiApplication::clipboard()->clear();
        const auto point = sceneCenter(detail);
        longPress(window, touch, point);
        QTRY_COMPARE(QGuiApplication::clipboard()->text(),
                     expected.isNull() ? detail->property("detailValue").toString() : expected);
        QVERIFY(!QGuiApplication::clipboard()->text().isEmpty());
    };
    copyDetail(nameDetail, QStringLiteral("A"));
    QVERIFY(!QTest::currentTestFailed());
    saveScreenshot(window, QStringLiteral("phone-media-copy-name.png"));
    copyDetail(mediaItem(window, "mediaNoteCreated"));
    QVERIFY(!QTest::currentTestFailed());
    saveScreenshot(window, QStringLiteral("phone-media-copy-created.png"));
    for (const char *name : {"mediaNoteDetails", "mediaNoteSize"}) {
        copyDetail(mediaItem(window, name));
        QVERIFY(!QTest::currentTestFailed());
    }
    saveScreenshot(window, QStringLiteral("phone-media-copy-format-size.png"));
    copyDetail(mediaItem(window, "mediaNoteResolution"), QStringLiteral("20 × 20"));
    QVERIFY(!QTest::currentTestFailed());
    saveScreenshot(window, QStringLiteral("phone-media-copy-resolution.png"));
}

void MediaNotesTest::reportsPhotoLibraryFailuresWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    importPhotoErrorExamples(notes, directory);
    if (QTest::currentTestFailed())
        return;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    QTRY_VERIFY(item("mediaNote-1") && item("mediaNote-1")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "mediaNote-1"));
    QTRY_VERIFY(item("mediaPhotoError") && item("mediaPhotoError")->isVisible());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-media-photo-error.png"));
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    QTRY_VERIFY(item("mediaNote-2") && item("mediaNote-2")->isVisible());
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("avnotes/C.png"))));
    const QPointer<QQuickItem> error = item("mediaNotesError");
    const auto missingMessage = QStringLiteral("no longer available");
    QVERIFY(tapMediaItem(window, touch, "mediaNote-2"));
    QTRY_VERIFY(error && error->isVisible() && error->property("text").toString().contains(missingMessage));
    QVERIFY(!item("mediaPhotoError") || !item("mediaPhotoError")->isVisible());
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QTest::qWait(500);
    QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
    auto *page = window->findChild<QObject *>(QStringLiteral("mediaNotesPage"));
    QVERIFY(page);
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("A.png"));
    QTRY_VERIFY(item("mediaNotePhotoPreview") && item("mediaNotePhotoPreview")->isVisible());
    QTRY_VERIFY(!item("mediaPhotoError")->isVisible());
    QTRY_COMPARE(item("mediaNotePhotoPreview")->property("status").toInt(), 1);
    QTRY_VERIFY(error && !error->isVisible() && error->property("text").toString().isEmpty());
    copyPhotoDetails(window, touch);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("avnotes/A.png"))));
    QVERIFY(tapMediaItem(window, touch, "saveMediaNoteCopy"));
    QTRY_VERIFY(error && error->isVisible() && error->property("text").toString().contains(missingMessage));
    auto *picker = window->findChild<QObject *>(QStringLiteral("saveMediaNotePicker"));
    QVERIFY(picker);
    QVERIFY(!picker->property("visible").toBool());
    saveScreenshot(window, QStringLiteral("phone-media-copy-missing.png"));
}

template<typename Find, typename Text>
static void verifyMediaSortDescriptions(QQuickWindow *window, MediaNotes &notes,
                                        const Find &item, const Text &text)
{
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    auto *description = item("mediaNoteDescription-0");
    QVERIFY(description && description->isVisible());
    const auto dateFirst = description->property("text").toString();
    QVERIFY(dateFirst.contains(QStringLiteral(" • ")));
    notes.setSortMode(MediaNotes::SizeAscending);
    const auto pieces = dateFirst.split(QStringLiteral(" • "));
    QCOMPARE(pieces.size(), 2);
    QTRY_COMPARE(text("mediaNoteDescription-0"), pieces.at(1) + QStringLiteral(" • ") + pieces.at(0));
    saveScreenshot(window, QStringLiteral("phone-media-list-description.png"));
    notes.setSortMode(MediaNotes::LongestFirst);
    QTRY_COMPARE(notes.details(QStringLiteral("A.wav")).value(QStringLiteral("duration")).toLongLong(), 2000);
    QTRY_VERIFY(text("mediaNoteDescription-0").startsWith(QStringLiteral("00:02 • ")));
    saveScreenshot(window, QStringLiteral("phone-media-list-duration.png"));
}

template<typename Text>
static void verifyLongAndVideoDurations(QQuickWindow *window, MediaNotes &notes,
                                        const QTemporaryDir &directory, const Text &text)
{
    const auto video = QFINDTESTDATA("../../fixtures/media-details.webm");
    QVERIFY(!video.isEmpty());
    QVERIFY(notes.importFile(QUrl::fromLocalFile(video)));
    const auto hourPath = directory.filePath(QStringLiteral("Hour.wav"));
    QVERIFY(writeWaveFixture(hourPath, 3602000));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(hourPath)));
    QTRY_COMPARE(notes.details(QStringLiteral("Hour.wav")).value(QStringLiteral("duration")).toLongLong(), 3602000);
    QTRY_COMPARE(notes.details(QStringLiteral("media-details.webm")).value(QStringLiteral("duration")).toLongLong(), 2000);
    QTRY_VERIFY(text("mediaNoteDescription-0").startsWith(QStringLiteral("1:00:02 • ")));
    bool videoDisplayed = false;
    for (int i = 0; i < notes.notes().size(); ++i) {
        if (notes.notes().at(i).toMap().value(QStringLiteral("id")).toString() == QStringLiteral("media-details.webm")) {
            const auto name = QStringLiteral("mediaNoteDescription-%1").arg(i);
            QTRY_VERIFY(text(qPrintable(name)).startsWith(QStringLiteral("00:02 • ")));
            videoDisplayed = true;
        }
    }
    QVERIFY(videoDisplayed);
    saveScreenshot(window, QStringLiteral("phone-media-video-hour-duration.png"));
}

template<typename Find, typename Text>
static void selectAcrossLibraryViews(QQuickWindow *window, MediaNotes &notes,
                                     const Find &item, const Text &text)
{
    const auto selection = [&] { return item("deleteMediaSelection"); };
    auto *touch = QTest::createTouchDevice();
    const auto holdItem = [&](const char *name) {
        auto *control = item(name);
        if (!control || !control->isVisible())
            return false;
        revealControl(control);
        longPress(window, touch, sceneCenter(control));
        return true;
    };
    QTRY_VERIFY(item("mediaNote-1") && item("mediaNote-1")->isVisible());
    const auto firstTitle = text("mediaNote-0");
    const auto secondTitle = text("mediaNote-1");
    QVERIFY(!firstTitle.isNull() && !secondTitle.isNull() && firstTitle != secondTitle);
    QVERIFY(holdItem("mediaNote-0"));
    QTRY_VERIFY(selection() && selection()->isVisible());
    QVERIFY(selection()->isEnabled());
    QVERIFY(text("mediaNote-0").contains(QStringLiteral("☑")));
    QCOMPARE(text("mediaNote-0"), QStringLiteral("☑ ") + firstTitle);
    QCOMPARE(text("mediaNote-1"), QStringLiteral("☐ ") + secondTitle);
    QVERIFY(!item("openMediaNote") || !item("openMediaNote")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-media-long-press.png"));
    QVERIFY(holdItem("mediaNote-0"));
    QTRY_VERIFY(selection() && !selection()->isEnabled());
    QVERIFY(tapMediaItem(window, touch, "mediaNote-1"));
    QTRY_VERIFY(selection() && selection()->isEnabled());
    QCOMPARE(text("mediaNote-0"), QStringLiteral("☐ ") + firstTitle);
    QCOMPARE(text("mediaNote-1"), QStringLiteral("☑ ") + secondTitle);
    QVERIFY(tapMediaItem(window, touch, "selectMediaNotes"));
    QTRY_VERIFY(selection() && !selection()->isVisible());
    QObject *page = item("mediaNotesPage");
    QVERIFY(page);
    const auto selectedIds = [page] { return page->property("selectedIds").value<QJSValue>().toVariant().toList(); };
    QCOMPARE(selectedIds(), QVariantList{});
    QVERIFY(tapMediaItem(window, touch, "mediaNotesGridView"));
    QTRY_VERIFY(notes.gridView());
    QVERIFY(holdItem("mediaNote-1"));
    QTRY_VERIFY(selection() && selection()->isVisible() && selection()->isEnabled());
    QCOMPARE(selectedIds().size(), 1);
    QCOMPARE(text("mediaNote-0"), QStringLiteral("☐ ") + firstTitle);
    QCOMPARE(text("mediaNote-1"), QStringLiteral("☑ ") + secondTitle);
    QVERIFY(!item("openMediaNote") || !item("openMediaNote")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "selectMediaNotes"));
    QTRY_VERIFY(selection() && !selection()->isVisible());
    QVERIFY(tapMediaItem(window, touch, "mediaNotesGridView"));
    QTRY_VERIFY(!notes.gridView());
}

void MediaNotesTest::selectsMediaWithLongPress()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    for (const auto &name : {QStringLiteral("A.wav"), QStringLiteral("B.wav")}) {
        const auto path = directory.filePath(name);
        QVERIFY(writeWaveFixture(path, 2000));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
    }
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    const auto text = [&](const char *name) {
        auto *control = item(name);
        return control ? control->property("text").toString() : QString();
    };
    verifyMediaSortDescriptions(window, notes, item, text);
    if (QTest::currentTestFailed())
        return;
    selectAcrossLibraryViews(window, notes, item, text);
    if (QTest::currentTestFailed())
        return;
    verifyLongAndVideoDurations(window, notes, directory, text);
}

void MediaNotesTest::reportsPartialMediaDeletionWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto library = directory.filePath(QStringLiteral("avnotes"));
    MediaNotes notes(library, settings, profiles);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    notes.setFavorites(&favorites);
    BundledPlugins plugins(settings);
    for (const auto &name : {QStringLiteral("A.jpg"), QStringLiteral("B.jpg")}) {
        const auto source = directory.filePath(name);
        QVERIFY(writeFixture(source, "photo"));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
    }
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window, &favorites);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    const auto selectionActionsReady = [&] {
        auto *flow = item("mediaSelectionActions");
        auto *select = item("selectMediaNotes");
        auto *selectAll = item("selectAllMediaNotes");
        if (!flow || !select || !selectAll)
            return false;
        const QRectF bounds(0, 0, flow->width(), flow->height());
        const auto buttonRect = [flow](QQuickItem *button) {
            if (button->parentItem() != flow || !button->isVisible() || !button->isEnabled())
                return QRectF();
            return button->mapRectToItem(flow, QRectF(0, 0, button->width(), button->height()));
        };
        const auto first = buttonRect(select);
        const auto second = buttonRect(selectAll);
        return first.isValid() && second.isValid() && bounds.contains(first)
            && bounds.contains(second) && !first.intersects(second);
    };
    QVERIFY(favorites.add(QStringLiteral("Bridge"), QStringLiteral("Trip"), QPointF(1, 2)));
    QVERIFY(notes.attachToFavorite(QStringLiteral("A.jpg"), 0, favorites.favoriteDetails(0)));
    QTRY_VERIFY(item("mediaNoteAttachment-0") && item("mediaNoteAttachment-0")->isVisible());
    QCOMPARE(item("mediaNoteAttachment-0")->property("text").toString(), QStringLiteral("Bridge"));
    QVERIFY(favorites.add(QStringLiteral("Spring"), QStringLiteral("Trip"), QPointF(3, 4)));
    QVERIFY(notes.attachToFavorite(QStringLiteral("A.jpg"), 1, favorites.favoriteDetails(1)));
    QTRY_COMPARE(item("mediaNoteAttachment-0")->property("text").toString(), QStringLiteral("Spring +1"));
    saveScreenshot(window, QStringLiteral("phone-media-attachment-list.png"));
    QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
    QTRY_VERIFY(item("showAllMediaNotes") && item("showAllMediaNotes")->isVisible());
    QTRY_VERIFY(item("mediaNoteDetails") && item("mediaNoteDetails")->property("text").toString() == QStringLiteral("Format: JPEG"));
    saveScreenshot(window, QStringLiteral("phone-media-jpeg-format.png"));
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    QTRY_VERIFY(item("mediaNoteAttachment-0") && item("mediaNoteAttachment-0")->isVisible());
    QTest::qWait(500); // Allow the scrollable page to settle after returning from details.
    const auto attached = notes.attachedFavorites(QStringLiteral("A.jpg"));
    QVERIFY(notes.detachFromFavorite(QStringLiteral("A.jpg"), attached.last().toMap().value(QStringLiteral("id")).toString()));
    QTRY_COMPARE(item("mediaNoteAttachment-0")->property("text").toString(), QStringLiteral("Bridge"));
    QTRY_VERIFY(item("selectMediaNotes") && item("selectMediaNotes")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "selectMediaNotes"));
    QTRY_VERIFY(selectionActionsReady());
    QSignalSpy selectAllClicked(item("selectAllMediaNotes"), SIGNAL(clicked()));
    QVERIFY(tapMediaItem(window, touch, "selectAllMediaNotes"));
    QTRY_COMPARE(selectAllClicked.size(), 1);
    QTRY_VERIFY(item("deleteMediaSelection") && item("deleteMediaSelection")->isEnabled());
    const auto third = directory.filePath(QStringLiteral("C.jpg"));
    QVERIFY(writeFixture(third, "photo"));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(third)));
    QCOMPARE(notes.notes().size(), 3);
    QVERIFY(!item("mediaNote-2") || !item("mediaNote-2")->isVisible());
    QVERIFY(QFile::remove(QDir(library).filePath(QStringLiteral("A.jpg"))));
    QVERIFY(tapMediaItem(window, touch, "shareMediaSelection"));
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("no longer available")));
    QVERIFY(item("shareMediaSelection")->isEnabled());
    QVERIFY(item("deleteMediaSelection")->isEnabled());
    QTest::qWait(1000); // Allow the inline error's reveal animation to finish.
    saveScreenshot(window, QStringLiteral("phone-media-share-missing.png"));
    QVERIFY(tapMediaItem(window, touch, "deleteMediaSelection"));
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "confirmDeleteMediaSelection"));
    QTRY_VERIFY(!QFileInfo::exists(QDir(library).filePath(QStringLiteral("B.jpg"))));
    QTRY_VERIFY(!favorites.hasMediaLink(QUrl(QStringLiteral("osmand://media/A.jpg"))));
    QTRY_VERIFY(!item("deleteMediaSelection") || !item("deleteMediaSelection")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-media-stale-delete.png"));
    auto *back = window->findChild<QObject *>(QStringLiteral("mediaNotesBackAction"));
    QVERIFY(back);
    QCOMPARE(back->property("text").toString(), QStringLiteral("Back to map"));
    QVERIFY(item("selectMediaNotes") && item("selectMediaNotes")->isVisible());
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QCOMPARE(notes.notes().size(), 1);
    QCOMPARE(notes.notes().first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("C.jpg"));
    QCOMPARE(item("mediaNote-0")->property("text").toString(), QStringLiteral("C"));
    saveScreenshot(window, QStringLiteral("phone-media-selection-back.png"));

    const auto fourth = directory.filePath(QStringLiteral("D.jpg"));
    QVERIFY(writeFixture(fourth, "photo"));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(fourth)));
    QVERIFY(notes.attachToFavorite(QStringLiteral("C.jpg"), 0, favorites.favoriteDetails(0)));
    const auto favoritesPath = directory.filePath(QStringLiteral("favorites.gpx"));
    const auto savedFavorites = directory.filePath(QStringLiteral("favorites-saved.gpx"));
    QVERIFY(QFile::rename(favoritesPath, savedFavorites));
    QVERIFY(QDir().mkdir(favoritesPath));
    QVERIFY(tapMediaItem(window, touch, "selectMediaNotes"));
    QTRY_VERIFY(selectionActionsReady());
    auto *page = item("mediaNotesPage");
    QVERIFY(page);
    QCOMPARE(page->property("selectedIds").toList().size(), 0);
    QSignalSpy secondSelectAllClicked(item("selectAllMediaNotes"), SIGNAL(clicked()));
    saveScreenshot(window, QStringLiteral("phone-media-second-selection-before.png"));
    QVERIFY(tapMediaItem(window, touch, "selectAllMediaNotes"));
    QTRY_COMPARE(secondSelectAllClicked.size(), 1);
    QTRY_COMPARE(page->property("selectedIds").toList().size(), 2);
    QTRY_VERIFY(item("deleteMediaSelection") && item("deleteMediaSelection")->isEnabled());
    QVERIFY(tapMediaItem(window, touch, "deleteMediaSelection"));
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "confirmDeleteMediaSelection"));
    QTRY_VERIFY(!QFileInfo::exists(QDir(library).filePath(QStringLiteral("D.jpg"))));
    QVERIFY(QFileInfo::exists(QDir(library).filePath(QStringLiteral("C.jpg"))));
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("C.jpg")));
    QVERIFY(favorites.hasMediaLink(QUrl(QStringLiteral("osmand://media/C.jpg"))));
    saveScreenshot(window, QStringLiteral("phone-media-partial-delete-failure.png"));
    QVERIFY(QDir().rmdir(favoritesPath));
    QVERIFY(QFile::rename(savedFavorites, favoritesPath));
    QVERIFY(tapMediaItem(window, touch, "deleteMediaSelection"));
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "confirmDeleteMediaSelection"));
    QTRY_VERIFY(!QFileInfo::exists(QDir(library).filePath(QStringLiteral("C.jpg"))));
    QVERIFY(!Favorites(favoritesPath).hasMediaLink(QUrl(QStringLiteral("osmand://media/C.jpg"))));
}

void MediaNotesTest::deletesOnlyLongPressedPhotoWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto library = directory.filePath(QStringLiteral("avnotes"));
    MediaNotes notes(library, settings, profiles);
    BundledPlugins plugins(settings);
    for (const auto &name : {QStringLiteral("A.jpg"), QStringLiteral("B.jpg")}) {
        const auto source = directory.filePath(name);
        QVERIFY(writeFixture(source, "photo"));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
    }

    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    const auto libraryFile = [&library](const QString &name) {
        return QDir(library).filePath(name);
    };
    QTRY_VERIFY(item("mediaNote-1") && item("mediaNote-1")->isVisible());

    longPress(window, touch, sceneCenter(item("mediaNote-1")));
    auto *page = item("mediaNotesPage");
    QVERIFY(page);
    QTRY_COMPARE(page->property("selectedIds").value<QJSValue>().toVariant().toList(),
                 QVariantList{QStringLiteral("B.jpg")});
    QVERIFY(item("mediaNote-0"));
    QVERIFY(item("mediaNote-1"));
    QCOMPARE(item("mediaNote-0")->property("text").toString(), QStringLiteral("☐ A"));
    QCOMPARE(item("mediaNote-1")->property("text").toString(), QStringLiteral("☑ B"));

    QVERIFY(QFileInfo::exists(libraryFile(QStringLiteral("B.jpg"))));
    QTRY_VERIFY(item("deleteMediaSelection") && item("deleteMediaSelection")->isEnabled());
    QVERIFY(tapMediaItem(window, touch, "deleteMediaSelection"));
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "confirmDeleteMediaSelection"));
    QTRY_VERIFY(!QFileInfo::exists(libraryFile(QStringLiteral("B.jpg"))));
    QVERIFY(QFileInfo::exists(libraryFile(QStringLiteral("A.jpg"))));
    QTRY_COMPARE(notes.notes().size(), 1);
    QCOMPARE(notes.notes().first().toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("A.jpg"));
}
