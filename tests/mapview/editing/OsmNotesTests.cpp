#include <OsmAndCore/QtExtensions.h>

#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/editing/OsmEditingTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "editing/OsmNotes.h"
#include "editing/OsmBulkUpload.h"
#include "editing/OsmPoiEdits.h"
#include "fixtures/MapDownloadFixtures.h"
#include "editing/NotesServer.h"

#include <QByteArray>
#include <QAccessible>
#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
using OsmNotesTestSupport::noteResponse;
using OsmNotesTestSupport::publishedNoteResponse;
using OsmNotesTestSupport::NotesServer;

bool showsDraftPinAt(const QImage &frame, const QSize &windowSize, const QPoint &position)
{
    if (frame.isNull() || windowSize.isEmpty())
        return false;
    const auto &image = frame;
    const qreal sx = qreal(image.width()) / windowSize.width();
    const qreal sy = qreal(image.height()) / windowSize.height();
    const QRect area(QPoint(qRound((position.x() - 12) * sx), qRound((position.y() - 12) * sy)),
                     QPoint(qRound((position.x() + 12) * sx), qRound((position.y() + 12) * sy)));
    int pixels = 0;
    const auto bounds = area.intersected(image.rect());
    for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = bounds.left(); x <= bounds.right(); ++x)
            if (line[x] == qRgb(224, 150, 32) && ++pixels >= 20)
                return true;
    }
    return false;
}

bool matchesDraftPins(QQuickWindow *window, const MapView *map, const QPoint &draft, bool visible)
{
    const auto frame = window->grabWindow();
    const auto detail = frame.copy(frame.width() / 4, frame.height() / 4,
                                   frame.width() / 2, frame.height() / 2);
    if (!hasMapDetail(detail))
        return false;
    const auto pixels = frame.convertToFormat(QImage::Format_RGB32);
    return showsDraftPinAt(pixels, window->size(), sceneCenter(map))
        && showsDraftPinAt(pixels, window->size(), draft) == visible;
}
}

void OsmEditingTest::opensSelectedOsmNoteOnlyWhenAvailable()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    OsmNotes notes(directory.filePath(QStringLiteral("notes.json")), settings);
    QVERIFY(notes.saveDraft(QStringLiteral("-2"), QPointF(24.1, 56.9), QStringLiteral("CREATE"),
                            QStringLiteral("A missing crossing")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("osmNotes"), QVariant::fromValue(&notes)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(map && panel && stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    map->mapPointSelected(QPointF(24.2, 56.8));
    QTRY_VERIFY(panel->isVisible());
    QSignalSpy closed(panel, SIGNAL(closed()));
    QVERIFY(closed.isValid());

    map->osmNoteSelected(QStringLiteral("missing"));
    QCOMPARE(closed.size(), 0);
    QVERIFY(panel->isVisible());
    QCOMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(window->setProperty("osmNotes", QVariant::fromValue(static_cast<OsmNotes *>(nullptr))));
    map->osmNoteSelected(QStringLiteral("-2"));
    QCOMPARE(closed.size(), 0);
    QVERIFY(panel->isVisible());
    QCOMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(window->setProperty("osmNotes", QVariant::fromValue(&notes)));

    int depthWhenClosed = -1;
    connect(panel, &QQuickItem::visibleChanged, this, [&] {
        if (!panel->isVisible())
            depthWhenClosed = layers->property("depth").toInt();
    });
    map->osmNoteSelected(QStringLiteral("-2"));
    QCOMPARE(closed.size(), 1);
    QCOMPARE(depthWhenClosed, 1);
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QQuickItem *page = nullptr;
    QTRY_VERIFY((page = sceneItem(window->contentItem(), QStringLiteral("osmNotesPage"))) && page->isVisible());
    QCOMPARE(page->property("noteId").toString(), QStringLiteral("-2"));
}

void OsmEditingTest::switchingOsmNoteDraftsPreservesEdits()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    OsmNotes notes(directory.filePath(QStringLiteral("notes.json")), settings);
    QVERIFY(notes.saveDraft(QStringLiteral("-2"), QPointF(24.1, 56.9), QStringLiteral("CREATE"), QStringLiteral("Bench")));
    QVERIFY(notes.saveDraft(QStringLiteral("-3"), QPointF(24.2, 56.8), QStringLiteral("CREATE"), QStringLiteral("Gate")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 360}, {QStringLiteral("height"), 580},
                                           {QStringLiteral("osmNotes"), QVariant::fromValue(&notes)}});
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("osmNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        return control && control->isVisible() && control->isEnabled()
            && CheckedTouch::tapControl(window, touch, control);
    };
    QTRY_VERIFY(item("osmNoteDraft-2"));
    QVERIFY(tap("osmNoteDraft-2"));
    QTRY_VERIFY(item("osmNoteMessage") && item("osmNoteMessage")->isVisible());
    QVERIFY(item("osmNoteMessage")->setProperty("text", QStringLiteral("Bench near exit")));
    QVERIFY(tap("allOsmNoteDrafts"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("discardOsmNoteChanges"));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
    QVERIFY(tap("keepEditingOsmNote"));
    QCOMPARE(item("osmNoteMessage")->property("text").toString(), QStringLiteral("Bench near exit"));
    QCOMPARE(notes.details(QStringLiteral("-2")).value(QStringLiteral("text")).toString(), QStringLiteral("Bench"));
    QVERIFY(tap("saveOsmNoteComment"));
    QTRY_COMPARE(notes.details(QStringLiteral("-2")).value(QStringLiteral("text")).toString(), QStringLiteral("Bench near exit"));
    QVERIFY(tap("allOsmNoteDrafts"));
    QTRY_VERIFY(item("osmNoteDraft-3"));
    QVERIFY(tap("osmNoteDraft-3"));
    QTRY_COMPARE(item("osmNoteMessage")->property("text").toString(), QStringLiteral("Gate"));
    QVERIFY(tap("allOsmNoteDrafts"));
    QTRY_VERIFY(item("osmNoteDraft-2"));
    QVERIFY(tap("osmNoteDraft-2"));
    QTRY_COMPARE(item("osmNoteMessage")->property("text").toString(), QStringLiteral("Bench near exit"));
    QVERIFY(item("osmNoteMessage")->setProperty("text", QStringLiteral("Temporary edit")));
    QVERIFY(tap("allOsmNoteDrafts"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(tap("discardOsmNoteChangesButton"));
    QTRY_VERIFY(item("osmNoteDraft-2"));
    QVERIFY(tap("osmNoteDraft-2"));
    QTRY_COMPARE(item("osmNoteMessage")->property("text").toString(), QStringLiteral("Bench near exit"));
}

void OsmEditingTest::draftsOsmNotesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    NotesServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto path = directory.filePath(QStringLiteral("notes.json"));
    OsmNotes notes(path, settings, server.endpoint());
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("osmNotes"), QVariant::fromValue(&notes)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.159547, 56.92607}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tapAt = [&](const QPoint &position) {
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        return control && control->isEnabled() && CheckedTouch::tapControl(window, touch, control);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("osmNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY(layersReady(window));
    QVERIFY(tap("showNearbyOsmNotes"));
    QTRY_VERIFY(notes.nearbyEnabled());
    auto *page = item("osmNotesPage");
    QVERIFY(page && QMetaObject::invokeMethod(page, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(layersReady(window));
    QTRY_COMPARE(notes.pins().size(), 1);
    QTRY_VERIFY(!notes.loading());
    window->grabWindow();
    tapAt(sceneCenter(map));
    QTRY_VERIFY(item("osmNotesPage") && item("osmNotesPage")->isVisible());
    QVERIFY(layersReady(window));
    QCOMPARE(item("osmNotesPage")->property("noteId").toString(), QStringLiteral("41"));
    saveScreenshot(window, QStringLiteral("phone-osm-note.png"));
    QVERIFY(tap("osmNoteMessage"));
    item("osmNoteMessage")->setProperty("text", QStringLiteral("The ramp is on the other side."));
    QVERIFY(tap("saveOsmNoteComment"));
    QTRY_COMPARE(notes.details(QStringLiteral("41")).value(QStringLiteral("action")).toString(), QStringLiteral("MODIFY"));
    QVERIFY(QMetaObject::invokeMethod(item("osmNotesPage"), "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(layersReady(window));
    if (QTest::currentTestFailed()) return;

    const auto position = sceneCenter(map) + QPoint(40, 35);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *actionsSheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    QVERIFY(actionsSheet);
    tapPlaceAction(window, touch, "addOsmNote");
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(!actionsSheet->property("opened").toBool());
    QTRY_VERIFY(item("newOsmNoteText") && item("newOsmNoteText")->isVisible());
    auto *editor = window->findChild<QObject *>(QStringLiteral("newOsmNote"));
    QVERIFY(editor);
    QTRY_VERIFY(item("saveNewOsmNote") && item("saveNewOsmNote")->isVisible());
    auto *save = item("saveNewOsmNote");
    QTRY_VERIFY(!save->isEnabled());
    item("newOsmNoteText")->setProperty("text", QStringLiteral("   "));
    QCOMPARE(item("newOsmNoteText")->property("text").toString(), QStringLiteral("   "));
    QTRY_VERIFY(!save->isEnabled());
    item("newOsmNoteText")->setProperty("text", QStringLiteral("Discard this note"));
    QTRY_VERIFY(save->isEnabled());
    QTRY_VERIFY(item("cancelNewOsmNote") && item("cancelNewOsmNote")->isVisible()
                && item("cancelNewOsmNote")->isEnabled()
                && item("cancelNewOsmNote")->width() > 0 && item("cancelNewOsmNote")->height() > 0);
    auto *cancel = item("cancelNewOsmNote");
    QSignalSpy cancelClicked(cancel, SIGNAL(clicked()));
    QVERIFY(cancelClicked.isValid());
    tapAt(sceneCenter(cancel));
    QTRY_COMPARE(cancelClicked.size(), 1);
    QTRY_VERIFY(!editor->property("visible").toBool());
    QCOMPARE(notes.drafts().size(), 1);
    tapPlaceAction(window, touch, "addOsmNote");
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(!actionsSheet->property("opened").toBool());
    QTRY_VERIFY(item("newOsmNoteText") && item("newOsmNoteText")->isVisible());
    QCOMPARE(item("newOsmNoteText")->property("text").toString(), QString());
    QTRY_VERIFY(!save->isEnabled());
    item("newOsmNoteText")->setProperty("text", QStringLiteral("There is a marked crossing here."));
    QTRY_VERIFY(save->isEnabled() && save->width() > 0 && save->height() > 0);
    saveScreenshot(window, QStringLiteral("phone-new-osm-note.png"));
    QSignalSpy saveClicked(save, SIGNAL(clicked()));
    QVERIFY(saveClicked.isValid());
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto original = file.readAll();
    file.close();
    const QByteArray broken = "{\"items\":[{\"id\":\"-2\",\"action\":\"DELETE\"}]}";
    QVERIFY(MapDownloadFixtures::writeFile(path, broken));
    QVERIFY(tap("saveNewOsmNote"));
    QTRY_COMPARE(saveClicked.size(), 1);
    QVERIFY(!notes.error().isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), broken);
    file.close();
    QVERIFY(editor->property("visible").toBool());
    QCOMPARE(item("newOsmNoteText")->property("text").toString(),
             QStringLiteral("There is a marked crossing here."));
    QVERIFY(MapDownloadFixtures::writeFile(path, original));
    QVERIFY(tap("saveNewOsmNote"));
    QTRY_COMPARE(saveClicked.size(), 2);
    QTRY_COMPARE(notes.drafts().size(), 2);
    QCOMPARE(notes.details(QStringLiteral("-2")).value(QStringLiteral("text")).toString(),
             QStringLiteral("There is a marked crossing here."));
    QTRY_VERIFY(!editor->property("visible").toBool());
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    const auto draftLocation = notes.details(QStringLiteral("-2")).value(QStringLiteral("location")).toPointF();
    QVERIFY(!draftLocation.isNull());
    // The modified note 41 remains orange at the center. Restrict the check to
    // the separate point used to create the new draft, and require map detail.
    const auto draftFrameIs = [&](bool visible) {
        return matchesDraftPins(window, map, position, visible);
    };
    QTRY_VERIFY_WITH_TIMEOUT(draftFrameIs(true), 10000);
    QVERIFY(notes.removeDraft(QStringLiteral("-2")));
    QCOMPARE(notes.drafts().size(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(draftFrameIs(false), 10000);
    QVERIFY(notes.saveDraft(QStringLiteral("-2"), draftLocation, QStringLiteral("CREATE"),
                            QStringLiteral("There is a marked crossing here.")));
    QCOMPARE(notes.drafts().size(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(draftFrameIs(true), 10000);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QVERIFY(layersReady(window));
    auto *draftsPage = qobject_cast<QQuickItem *>(layers->property("currentItem").value<QObject *>());
    QVERIFY(draftsPage);
    QCOMPARE(draftsPage->objectName(), QStringLiteral("osmNotesPage"));
    QCOMPARE(draftsPage->property("noteId").toString(), QString());
    window->grabWindow();
    const auto newDraft = [&] {
        return sceneItem(draftsPage, QStringLiteral("osmNoteDraft-2"));
    };
    QTRY_VERIFY(newDraft() && newDraft()->isVisible());
    saveScreenshot(window, QStringLiteral("phone-osm-note-drafts.png"));
    tapAt(sceneCenter(newDraft()));
    QTRY_COMPARE(draftsPage->property("noteId").toString(), QStringLiteral("-2"));
}

namespace {
struct BulkNotes
{
    const QTemporaryDir directory;
    NotesServer server;
    QSettings settings{directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat};
    const QPointF location{0, 0};

    template<typename Scenario>
    void run(Scenario scenario)
    {
        QVERIFY(directory.isValid());
        QVERIFY(server.listen(QHostAddress::LocalHost));
        server.postBody = "<osm version=\"0.6\"><note lat=\"0\" lon=\"0\"><id>51</id>"
                          "<status>open</status><comments><comment><text>New entrance</text>"
                          "</comment></comments></note></osm>";
        OsmNotes notes(directory.filePath(QStringLiteral("notes.json")), settings, server.endpoint());
        OsmPoiEdits pois(directory.filePath(QStringLiteral("poi.sqlite")));
        OsmBulkUpload bulk(notes, pois);
        scenario(notes, bulk);
    }
};
}

void OsmEditingTest::publishesOsmBulkDrafts()
{
    BulkNotes fixture;
    fixture.run([&](OsmNotes &notes, OsmBulkUpload &bulk) {
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("New entrance")));
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Second entrance")));
        const QVariantMap first{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), QStringLiteral("-2")}};
        const QVariantMap second{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), QStringLiteral("-3")}};
        QVERIFY(!bulk.start({first, first}, {}));
        QVERIFY(!bulk.start({QVariantMap{{QStringLiteral("kind"), QStringLiteral("poi")}, {QStringLiteral("id"), QStringLiteral("-2")}}}, {}));
        QVERIFY(bulk.start({first, second}, {}));
        QVERIFY(!bulk.start({first}, {}));
        QTRY_VERIFY(!bulk.running());
        QCOMPARE(fixture.server.posts.size(), 2);
        QCOMPARE(bulk.results().size(), 2);
        QVERIFY(bulk.results().at(0).toMap().value(QStringLiteral("remoteConfirmed")).toBool());
        QVERIFY(bulk.results().at(0).toMap().value(QStringLiteral("localRemoved")).toBool());
        QVERIFY(notes.drafts().isEmpty());

        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Cancel me")));
        {
            // A second instance must reload before writing and may not silently publish
            // a draft changed after the first instance selected it.
            OsmNotes other(fixture.directory.filePath(QStringLiteral("notes.json")), fixture.settings, fixture.server.endpoint());
            const auto id = QStringLiteral("-2");
            const auto snapshot = notes.details(id);
            QVERIFY(other.saveDraft(id, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Edited elsewhere")));
            QVERIFY(!notes.publishIfUnchanged(id, snapshot, false));
            QCOMPARE(fixture.server.posts.size(), 2);
            QCOMPARE(OsmNotes(fixture.directory.filePath(QStringLiteral("notes.json")), fixture.settings).details(id)
                         .value(QStringLiteral("text")).toString(), QStringLiteral("Edited elsewhere"));
            QVERIFY(notes.saveDraft(id, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Cancel me")));
            QVERIFY(other.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Independent addition")));
            QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Another addition")));
            const OsmNotes fresh(fixture.directory.filePath(QStringLiteral("notes.json")), fixture.settings);
            QCOMPARE(fresh.drafts().size(), 3);
        }
        QVERIFY(bulk.start({first}, {}));
        bulk.cancel();
        QTRY_VERIFY(!bulk.running());
        QCOMPARE(fixture.server.posts.size(), 2);
        QVERIFY(!notes.drafts().isEmpty());
        QVERIFY(bulk.results().isEmpty());
    });
}

void OsmEditingTest::refusesAmbiguousNoteRetry()
{
    BulkNotes fixture;
    fixture.run([&](OsmNotes &notes, OsmBulkUpload &bulk) {
        const QVariantMap first{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), QStringLiteral("-2")}};
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Cancel me")));
        QVERIFY(bulk.start({first}, {}));
        bulk.cancel();
        QTRY_VERIFY(!bulk.running());
        QVERIFY(fixture.server.posts.isEmpty());
        QVERIFY(bulk.results().isEmpty());
        QVERIFY(!notes.drafts().isEmpty());

        // A timeout is ambiguous: preserve the draft and refuse automatic retry.
        fixture.server.postStatus = "408 Request Timeout";
        QVERIFY(bulk.start({first}, {}));
        QTRY_VERIFY(!bulk.running());
        QCOMPARE(fixture.server.posts.size(), 1);
        QCOMPARE(bulk.results().size(), 1);
        QVERIFY(!bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
        QVERIFY(notes.details(QStringLiteral("-2")).value(QStringLiteral("publicationUncertain")).toBool());
        fixture.server.postStatus = "200 OK";
        QVERIFY(bulk.start({first}, {}));
        QTRY_VERIFY(!bulk.running());
        QCOMPARE(fixture.server.posts.size(), 1);
        QVERIFY(!bulk.results().first().toMap().value(QStringLiteral("error")).toString().isEmpty());

        const OsmNotes reopened(fixture.directory.filePath(QStringLiteral("notes.json")), fixture.settings);
        QVERIFY(reopened.details(QStringLiteral("-2")).value(QStringLiteral("publicationUncertain")).toBool());
    });
}

void OsmEditingTest::protectsEditedQueuedNote()
{
    BulkNotes fixture;
    fixture.run([&](OsmNotes &notes, OsmBulkUpload &bulk) {
        // A queued draft edited during another upload must not publish the new content silently.
        fixture.server.postStatus = "200 OK";
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("First queued")));
        const auto queued = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Second queued")));
        const auto changed = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
        const QVariantMap queuedItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), queued}};
        const QVariantMap changedItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), changed}};
        bool edited = false;
        const auto connection = connect(&bulk, &OsmBulkUpload::changed, &bulk, [&] {
            if (!edited && bulk.results().size() == 1) {
                edited = true;
                QVERIFY(notes.saveDraft(changed, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Edited after selection")));
            }
        });
        QVERIFY(bulk.start({queuedItem, changedItem}, {}));
        QTRY_VERIFY(!bulk.running());
        disconnect(connection);
        QVERIFY(edited);
        QCOMPARE(fixture.server.posts.size(), 1);
        QCOMPARE(bulk.results().size(), 2);
        QVERIFY(!bulk.results().last().toMap().value(QStringLiteral("error")).toString().isEmpty());
        QCOMPARE(notes.details(changed).value(QStringLiteral("text")).toString(), QStringLiteral("Edited after selection"));

        const OsmNotes reopened(fixture.directory.filePath(QStringLiteral("notes.json")), fixture.settings);
        QCOMPARE(reopened.details(changed).value(QStringLiteral("text")).toString(), QStringLiteral("Edited after selection"));
        QVERIFY(reopened.details(queued).isEmpty());
    });
}

void OsmEditingTest::stopsAfterConfirmedNote()
{
    BulkNotes fixture;
    fixture.run([&](OsmNotes &notes, OsmBulkUpload &bulk) {
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Edited after selection")));
        const auto changed = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
        const QVariantMap changedItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), changed}};
        // Stopping after a completed upload leaves the remaining draft untouched.
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Upload before stopping")));
        const auto beforeStop = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
        const QVariantMap beforeStopItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), beforeStop}};
        bool stopped = false;
        const auto stopConnection = connect(&bulk, &OsmBulkUpload::changed, &bulk, [&] {
            if (!stopped && bulk.results().size() == 1) {
                stopped = true;
                bulk.cancel();
            }
        });
        QVERIFY(bulk.start({beforeStopItem, changedItem}, {}));
        QTRY_VERIFY(!bulk.running());
        disconnect(stopConnection);
        QVERIFY(stopped);
        QCOMPARE(fixture.server.posts.size(), 1);
        QCOMPARE(bulk.results().size(), 1);
        QCOMPARE(notes.details(changed).value(QStringLiteral("text")).toString(), QStringLiteral("Edited after selection"));

        const OsmNotes reopened(fixture.directory.filePath(QStringLiteral("notes.json")), fixture.settings);
        QVERIFY(reopened.details(beforeStop).isEmpty());
        QCOMPARE(reopened.details(changed).value(QStringLiteral("text")).toString(), QStringLiteral("Edited after selection"));
    });
}

void OsmEditingTest::retriesOnlyRejectedNote()
{
    BulkNotes fixture;
    fixture.run([&](OsmNotes &notes, OsmBulkUpload &bulk) {
        // A definite rejection of one item does not prevent the next item from uploading.
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Rejected note")));
        const auto rejected = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Successful note")));
        const auto successful = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
        const QVariantMap rejectedItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), rejected}};
        const QVariantMap successfulItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), successful}};
        fixture.server.postStatus = "403 Forbidden";
        const auto failureConnection = connect(&bulk, &OsmBulkUpload::changed, &bulk, [&] {
            if (bulk.results().size() == 1)
                fixture.server.postStatus = "200 OK";
        });
        QVERIFY(bulk.start({rejectedItem, successfulItem}, {}));
        QTRY_VERIFY(!bulk.running());
        disconnect(failureConnection);
        QCOMPARE(fixture.server.posts.size(), 2);
        QCOMPARE(bulk.results().size(), 2);
        QVERIFY(!bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
        QVERIFY(bulk.results().last().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
        QVERIFY(!notes.details(rejected).isEmpty());
        QVERIFY(!notes.details(rejected).value(QStringLiteral("publicationUncertain")).toBool());
        QVERIFY(notes.details(successful).isEmpty());

        // Retrying the original mixed selection must not resend its completed item.
        QVERIFY(bulk.start({rejectedItem, successfulItem}, {}));
        QTRY_VERIFY(!bulk.running());
        QCOMPARE(fixture.server.posts.size(), 3);
        QCOMPARE(bulk.results().size(), 2);
        QVERIFY(bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
        QVERIFY(bulk.results().first().toMap().value(QStringLiteral("localRemoved")).toBool());
        QVERIFY(!bulk.results().last().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
        QVERIFY(!bulk.results().last().toMap().value(QStringLiteral("error")).toString().isEmpty());
        const auto rejectedRequest = QUrlQuery(QUrl::fromEncoded(fixture.server.posts.at(0)))
                                         .queryItemValue(QStringLiteral("text"));
        const auto successfulRequest = QUrlQuery(QUrl::fromEncoded(fixture.server.posts.at(1)))
                                           .queryItemValue(QStringLiteral("text"));
        const auto retryRequest = QUrlQuery(QUrl::fromEncoded(fixture.server.posts.at(2)))
                                      .queryItemValue(QStringLiteral("text"));
        QCOMPARE(rejectedRequest, QStringLiteral("Rejected note%0A%0A#osmlin"));
        QCOMPARE(successfulRequest, QStringLiteral("Successful note%0A%0A#osmlin"));
        QCOMPARE(retryRequest, rejectedRequest);
        QVERIFY(notes.details(rejected).isEmpty());
        QVERIFY(notes.details(successful).isEmpty());

        const OsmNotes reopened(fixture.directory.filePath(QStringLiteral("notes.json")), fixture.settings);
        QVERIFY(reopened.drafts().isEmpty());
    });
}

void OsmEditingTest::skipsStaleNoteBeforeDispatch()
{
    BulkNotes fixture;
    fixture.run([&](OsmNotes &notes, OsmBulkUpload &bulk) {
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Edited after selection")));
        const auto changed = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
        const QVariantMap changedItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), changed}};
        // A second writer can change the selected note before the queue dispatches.
        // Reject that stale item, but still publish the next unchanged one.
        QVERIFY(notes.saveDraft({}, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Unchanged note")));
        const auto unchanged = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
        const QVariantMap unchangedItem{{QStringLiteral("kind"), QStringLiteral("note")},
                                        {QStringLiteral("id"), unchanged}};
        OsmNotes writer(fixture.directory.filePath(QStringLiteral("notes.json")), fixture.settings, fixture.server.endpoint());
        QVERIFY(bulk.start({changedItem, unchangedItem}, {}));
        QVERIFY(writer.saveDraft(changed, fixture.location, QStringLiteral("CREATE"), QStringLiteral("Newer draft")));
        QTRY_VERIFY(!bulk.running());
        QCOMPARE(bulk.results().size(), 2);
        const auto staleResult = bulk.results().first().toMap();
        QCOMPARE(staleResult.value(QStringLiteral("id")).toString(), changed);
        QVERIFY(!staleResult.value(QStringLiteral("remoteConfirmed")).toBool());
        QVERIFY(!staleResult.value(QStringLiteral("localRemoved")).toBool());
        QVERIFY(!staleResult.value(QStringLiteral("error")).toString().isEmpty());
        QVERIFY(bulk.results().last().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
        QCOMPARE(fixture.server.posts.size(), 1);
        QCOMPARE(QUrlQuery(QUrl::fromEncoded(fixture.server.posts.last())).queryItemValue(QStringLiteral("text")),
                 QStringLiteral("Unchanged note%0A%0A#osmlin"));
        const OsmNotes reopened(fixture.directory.filePath(QStringLiteral("notes.json")), fixture.settings);
        QCOMPARE(reopened.details(changed).value(QStringLiteral("text")).toString(), QStringLiteral("Newer draft"));
        QVERIFY(reopened.details(unchanged).isEmpty());
    });
}

static void seedBulkNotes(OsmNotes &notes)
{
    const auto description = QStringLiteral("New entrance. ").repeated(9).trimmed();
    QVERIFY(notes.saveDraft({}, {0, 0}, QStringLiteral("CREATE"), description));
    for (int index = 0; index < 8; ++index) {
        const auto text = QStringLiteral("Other draft %1. ").arg(index + 1).repeated(12).trimmed();
        QVERIFY(notes.saveDraft({}, {0, 0}, QStringLiteral("CREATE"), text));
    }
}

template<typename Find, typename Tap>
static void openBulkNotes(QQuickWindow *window, const Find &item, const Tap &tap)
{
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QVERIFY(tap("compactMapMenu"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QTRY_VERIFY(item("compactDrawerAction-osmBulkUploadAction"));
    auto *drawerEntry = item("compactDrawerAction-osmBulkUploadAction");
    revealControl(drawerEntry);
    QVERIFY(tap("compactDrawerAction-osmBulkUploadAction"));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("osmBulkUploadPage"));
}

void OsmEditingTest::publishesOsmBulkWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    NotesServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.postBody = "<osm version=\"0.6\"><note lat=\"0\" lon=\"0\"><id>51</id>"
                      "<status>open</status><comments><comment><text>New entrance</text>"
                      "</comment></comments></note></osm>";
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    OsmNotes notes(directory.filePath(QStringLiteral("notes.json")), settings, server.endpoint());
    OsmPoiEdits pois(directory.filePath(QStringLiteral("poi.sqlite")));
    OsmBulkUpload bulk(notes, pois);
    seedBulkNotes(notes);
    if (QTest::currentTestFailed())
        return;
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("osmNotes"), QVariant::fromValue(&notes)},
                                           {QStringLiteral("osmPoiEdits"), QVariant::fromValue(&pois)},
                                           {QStringLiteral("osmBulkUpload"), QVariant::fromValue(&bulk)}});
    QVERIFY(window);
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        return control && control->isEnabled() && CheckedTouch::tapControl(window, touch, control);
    };
    openBulkNotes(window, item, tap);
    if (QTest::currentTestFailed())
        return;
    auto *scroll = item("osmBulkUploadPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll);
    QTRY_VERIFY(scroll->property("contentHeight").toReal() > scroll->height());
    saveScreenshot(window, QStringLiteral("phone-osm-bulk-selection.png"));
    const auto scrollToEnd = [&] {
        const auto start = scroll->mapToScene({scroll->width() * 0.75, scroll->height() - 12}).toPoint();
        const auto end = scroll->mapToScene({scroll->width() * 0.75, 12}).toPoint();
        for (int gesture = 0; gesture < 6 && !scroll->property("atYEnd").toBool(); ++gesture) {
            QTest::touchEvent(window, touch).press(0, start, window);
            for (int step = 1; step <= 8; ++step) {
                QTest::qWait(20);
                QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
            }
            QTest::touchEvent(window, touch).release(0, end, window);
            QTRY_VERIFY(!scroll->property("moving").toBool());
        }
        QTRY_VERIFY(scroll->property("atYEnd").toBool());
    };
    scrollToEnd();
    saveScreenshot(window, QStringLiteral("phone-osm-bulk-selection-scrolled.png"));
    QVERIFY(tap("osmBulkNote-2"));
    QVERIFY(tap("osmBulkUploadStart"));
    QTRY_VERIFY(item("acceptOsmBulkUpload") && item("acceptOsmBulkUpload")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(server.posts.isEmpty());
    saveScreenshot(window, QStringLiteral("phone-osm-bulk-confirmation.png"));
    QVERIFY(visibleItemWithText(window, QStringLiteral("1 selected draft will be sent to OpenStreetMap. "
                                                       "You can stop after the current upload.")));
    QVERIFY(notes.saveDraft(QStringLiteral("-2"), {0, 0}, QStringLiteral("CREATE"), QStringLiteral("Revised entrance")));
    QVERIFY(tap("acceptOsmBulkUpload"));
    QTRY_COMPARE(bulk.results().size(), 1);
    QTRY_VERIFY(!bulk.running());
    QVERIFY(server.posts.isEmpty());
    QVERIFY(bulk.results().first().toMap().value(QStringLiteral("error")).toString()
                .contains(QStringLiteral("changed after selection")));

    QVERIFY(layersReady(window));
    scrollToEnd();
    QVERIFY(tap("osmBulkNote-2"));
    QVERIFY(tap("osmBulkUploadStart"));
    QTRY_VERIFY(item("acceptOsmBulkUpload") && item("acceptOsmBulkUpload")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(tap("acceptOsmBulkUpload"));
    QTRY_COMPARE(server.posts.size(), 1);
    QTRY_VERIFY(!bulk.running());
    QVERIFY(notes.draft(QStringLiteral("-2")).isEmpty());
    QCOMPARE(notes.drafts().size(), 8);
    QVERIFY(bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    scrollToEnd();
    saveScreenshot(window, QStringLiteral("phone-osm-bulk-result.png"));

    QVERIFY(tap("osmBulkNote-3"));
    QVERIFY(tap("osmBulkNote-4"));
    QVERIFY(tap("osmBulkUploadStart"));
    auto *confirmation = window->findChild<QObject *>(QStringLiteral("osmBulkUploadConfirmation"));
    QVERIFY(confirmation);
    QTRY_VERIFY(confirmation->property("opened").toBool());
    QVERIFY(layersReady(window));
    QVERIFY(visibleItemWithText(window, QStringLiteral("2 selected drafts will be sent to OpenStreetMap. "
                                                       "You can stop after the current upload.")));
    QCOMPARE(server.posts.size(), 1);
    saveScreenshot(window, QStringLiteral("phone-osm-bulk-confirmation-multiple.png"));
}

#ifdef OSMLIN_OSM_OAUTH
static void signInAfterCancellation(OsmAccount &account, NotesServer &server, QNetworkAccessManager &network)
{
    const auto requestCallback = [&](const QUrlQuery &query, const QString &state) {
        QUrl callback(query.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
        callback.setQuery(QUrlQuery({{QStringLiteral("code"), QStringLiteral("test-code")},
                                     {QStringLiteral("state"), state}}));
        auto *reply = network.get(QNetworkRequest(callback));
        QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    };

    account.signIn();
    QVERIFY(account.signingIn());
    const QUrlQuery canceledQuery(account.authorizationUrl());
    const auto canceledState = canceledQuery.queryItemValue(QStringLiteral("state"));
    QVERIFY(!canceledState.isEmpty());
    account.signOut();
    QVERIFY(!account.signingIn());
    QVERIFY(account.authorizationUrl().isEmpty());

    account.signIn();
    const QUrlQuery query(account.authorizationUrl());
    const auto state = query.queryItemValue(QStringLiteral("state"));
    const auto challenge = query.queryItemValue(QStringLiteral("code_challenge")).toLatin1();
    QVERIFY(!state.isEmpty() && state != canceledState);
    QCOMPARE(challenge.size(), 43);
    QCOMPARE(query.queryItemValue(QStringLiteral("code_challenge_method")), QStringLiteral("S256"));
    auto scopes = query.queryItemValue(QStringLiteral("scope"), QUrl::FullyDecoded).split(u' ');
    scopes.sort();
    QCOMPARE(scopes, (QStringList{QStringLiteral("write_api"), QStringLiteral("write_gpx"), QStringLiteral("write_notes")}));
    const QUrl redirect(query.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
    QCOMPARE(redirect.host(), QStringLiteral("127.0.0.1"));
    QCOMPARE(redirect.path(), QStringLiteral("/osmlin/oauth"));
    QVERIFY(redirect.port() > 0);
    requestCallback(query, state);
    QTRY_VERIFY2(account.signedIn(), qPrintable(account.error()));
    QCOMPARE(server.tokenRequests.size(), 1);
    const auto exchange = server.tokenRequests.first();
    QCOMPARE(exchange.queryItemValue(QStringLiteral("code")), QStringLiteral("test-code"));
    QCOMPARE(exchange.queryItemValue(QStringLiteral("client_id")), QStringLiteral("test-client"));
    QVERIFY(!exchange.hasQueryItem(QStringLiteral("client_secret")));
    QCOMPARE(QCryptographicHash::hash(exchange.queryItemValue(QStringLiteral("code_verifier")).toLatin1(),
                                      QCryptographicHash::Sha256)
                 .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals), challenge);
}
#endif

void OsmEditingTest::signsInToOsmAndPublishesEdits()
{
#ifndef OSMLIN_OSM_OAUTH
    QSKIP("Qt NetworkAuth 6.9 or later is unavailable.");
#else
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    NotesServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto endpoint = server.endpoint();
    OsmAccount account(QStringLiteral("test-client"), endpoint.resolved(QUrl(QStringLiteral("/oauth2/authorize"))),
                       endpoint.resolved(QUrl(QStringLiteral("/oauth2/token"))));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto path = directory.filePath(QStringLiteral("notes.json"));
    OsmNotes notes(path, settings, endpoint, &account);
    const auto id = QStringLiteral("41");
    const QPointF location(24.159547, 56.92607);
    QVERIFY(notes.saveDraft(id, location, QStringLiteral("MODIFY"), QStringLiteral("Surveyed + ramp")));
    QVERIFY(!notes.publishSignedInDraft(id, false));
    QVERIFY(server.posts.isEmpty());
    QVERIFY(account.available());
    QNetworkAccessManager network;
    signInAfterCancellation(account, server, network);
    if (QTest::currentTestFailed())
        return;

    const QByteArray open = "<osm><note lat=\"56.92607\" lon=\"24.159547\"><id>41</id><status>open</status>"
                            "<comments><comment><user>Surveyor</user><text>Surveyed</text></comment></comments></note></osm>";
    auto closed = open;
    closed.replace("<status>open", "<status>closed");
    server.postBody = open;
    QVERIFY(notes.publishSignedInDraft(id, false));
    QTRY_VERIFY(notes.publishingDraftId().isEmpty());
    QCOMPARE(server.posts.size(), 1);
    const auto comment = QUrl::fromEncoded(server.posts.first());
    QCOMPARE(comment.path(), QStringLiteral("/api/0.6/notes/41/comment"));
    QCOMPARE(QUrlQuery(comment).queryItemValue(QStringLiteral("text"), QUrl::FullyDecoded),
             QStringLiteral("Surveyed + ramp\n\n#osmlin"));
    QVERIFY(notes.drafts().isEmpty());
    QCOMPARE(notes.details(id).value(QStringLiteral("title")).toString(), QStringLiteral("Surveyed"));

    QVERIFY(notes.saveDraft(id, location, QStringLiteral("DELETE"), {}));
    QVERIFY(notes.publishSignedInDraft(id, false));
    QTRY_VERIFY(notes.publishingDraftId().isEmpty());
    QCOMPARE(server.posts.at(1), "/api/0.6/notes/41/close");
    QVERIFY(OsmNotes(path, settings).details(id).value(QStringLiteral("publicationUncertain")).toBool());
    QVERIFY(!notes.publishSignedInDraft(id, false));
    QVERIFY(!notes.saveDraft(id, location, QStringLiteral("MODIFY"), QStringLiteral("Changed")));
    server.postBody = closed;
    QVERIFY(notes.publishSignedInDraft(id, true));
    QTRY_VERIFY(notes.publishingDraftId().isEmpty());
    QVERIFY(notes.drafts().isEmpty());
    QVERIFY(notes.details(id).value(QStringLiteral("closed")).toBool());

    QVERIFY(notes.saveDraft(id, location, QStringLiteral("REOPEN"), QStringLiteral("Still missing")));
    server.postStatus = "401 Unauthorized";
    QVERIFY(notes.publishSignedInDraft(id, false));
    QTRY_VERIFY(notes.publishingDraftId().isEmpty());
    QVERIFY(!OsmNotes(path, settings).details(id).value(QStringLiteral("publicationUncertain")).toBool());
    server.postStatus = "200 OK";
    server.postBody = open;
    QVERIFY(notes.publishSignedInDraft(id, false));
    QTRY_VERIFY(notes.publishingDraftId().isEmpty());
    QCOMPARE(QUrl::fromEncoded(server.posts.last()).path(), QStringLiteral("/api/0.6/notes/41/reopen"));
    QVERIFY(notes.drafts().isEmpty());
    QVERIFY(!notes.details(id).value(QStringLiteral("closed")).toBool());
    QCOMPARE(server.postAuthorizations, QList<QByteArray>(5, "Bearer test-access"));
    account.signOut();
    QVERIFY(!account.signedIn());
#endif
}

void OsmEditingTest::publishesOsmNotesWithTouch_data()
{
    QTest::addColumn<bool>("signedIn");
    QTest::newRow("anonymous") << false;
#ifdef OSMLIN_OSM_OAUTH
    QTest::newRow("with-account") << true;
#endif
}

static void preparePublicationDraft(OsmNotes &notes, NotesServer &server, OsmAccount &account, bool signedIn)
{
    if (signedIn) {
        account.signIn();
        const QUrlQuery authorization(account.authorizationUrl());
        QUrl callback(authorization.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
        callback.setQuery(QUrlQuery({{QStringLiteral("code"), QStringLiteral("test-code")},
                                     {QStringLiteral("state"), authorization.queryItemValue(QStringLiteral("state"))}}));
        QNetworkAccessManager network;
        network.get(QNetworkRequest(callback));
        QTRY_VERIFY2(account.signedIn(), qPrintable(account.error()));

        server.postBody = publishedNoteResponse;
        server.postBody.replace("<id>51</id>", "<id>41</id>");
        QVERIFY(notes.saveDraft(QStringLiteral("41"), {24.159547, 56.92607}, QStringLiteral("MODIFY"),
                                QStringLiteral("New entrance")));
    } else {
        QVERIFY(notes.saveDraft({}, {24.159547, 56.92607}, QStringLiteral("CREATE"), QStringLiteral("New entrance")));
    }
}

void OsmEditingTest::publishesOsmNotesWithTouch()
{
    QFETCH(bool, signedIn);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    NotesServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto endpoint = server.endpoint();
    OsmAccount account(QStringLiteral("test-client"), endpoint.resolved(QUrl(QStringLiteral("/oauth2/authorize"))),
                       endpoint.resolved(QUrl(QStringLiteral("/oauth2/token"))));
    OsmNotes notes(directory.filePath(QStringLiteral("notes.json")), settings, endpoint, signedIn ? &account : nullptr);
    preparePublicationDraft(notes, server, account, signedIn);
    if (QTest::currentTestFailed())
        return;
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("osmNotes"), QVariant::fromValue(&notes)}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        return control && control->isEnabled() && CheckedTouch::tapControl(window, touch, control);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("osmNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QVERIFY(tap(signedIn ? "osmNoteDraft41" : "osmNoteDraft-2"));
    const auto *publish = signedIn ? "publishSignedInOsmNote" : "publishOsmNote";
    QTRY_VERIFY(item(publish) && item(publish)->isVisible());
    QVERIFY(tap(publish));
    QTRY_VERIFY(item("acceptPublishOsmNote") && item("acceptPublishOsmNote")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(server.posts.isEmpty());
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, signedIn ? QStringLiteral("phone-publish-osm-note-with-account.png")
                                   : QStringLiteral("phone-publish-osm-note-confirmation.png"));
    server.postStatus = "403 Forbidden";
    QVERIFY(tap("acceptPublishOsmNote"));
    QTRY_COMPARE(server.posts.size(), 1);
    QTRY_VERIFY(!notes.publicationError().isEmpty());
    auto *status = item("osmNotePublicationStatus");
    QTRY_VERIFY(status && status->isVisible());
    auto *accessibleStatus = QAccessible::queryAccessibleInterface(status);
    QVERIFY(accessibleStatus);
    QCOMPARE(accessibleStatus->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleStatus->text(QAccessible::Name), notes.publicationError());
    QVERIFY(!notes.drafts().isEmpty());
    server.postStatus = "200 OK";
    QVERIFY(tap(publish));
    QTRY_VERIFY(item("acceptPublishOsmNote") && item("acceptPublishOsmNote")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(tap("acceptPublishOsmNote"));
    QTRY_COMPARE(server.posts.size(), 2);
    QCOMPARE(server.postAuthorizations.first(), signedIn ? QByteArray("Bearer test-access") : QByteArray());
    QTRY_COMPARE(item("osmNotesPage")->property("noteId").toString(),
                 signedIn ? QStringLiteral("41") : QStringLiteral("51"));
    QTRY_VERIFY2(notes.drafts().isEmpty(), qPrintable(notes.publicationError()));
    QTRY_VERIFY(item("osmNotePublicationStatus")->isVisible());
    QCOMPARE(item("osmNotePublicationStatus")->property("text").toString(), QStringLiteral("Published to OpenStreetMap."));
    QCOMPARE(accessibleStatus->role(), QAccessible::StaticText);
    QCOMPARE(accessibleStatus->text(QAccessible::Name), QStringLiteral("Published to OpenStreetMap."));
    QTRY_VERIFY(item("osmNotePublicationStatus")->height() >= 20);
    QVERIFY(layersReady(window));
    if (!signedIn)
        saveScreenshot(window, QStringLiteral("phone-published-osm-note.png"));
}
