#include <OsmAndCore/QtExtensions.h>

#include "mapview/editing/OsmEditingTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "editing/OsmNotes.h"
#include "editing/OsmBulkUpload.h"
#include "editing/OsmPoiEdits.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QByteArray>
#include <QAccessible>
#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
const QByteArray noteResponse =
    "<osm version=\"0.6\">"
    "<note lat=\"56.92607\" lon=\"24.159547\"><id>41</id><status>open</status><comments>"
    "<comment><user>Surveyor</user><text>Missing entrance &amp; ramp</text></comment></comments></note>"
    "<note lat=\"56.927\" lon=\"24.160\"><id>42</id><status>closed</status><comments>"
    "<comment><text>Already fixed</text></comment></comments></note></osm>";

const QByteArray publishedNoteResponse =
    "<osm version=\"0.6\">"
    "<note lat=\"56.92607\" lon=\"24.159547\"><id>51</id><status>open</status><comments>"
    "<comment><text>New entrance</text></comment></comments></note></osm>";

class NotesServer : public QTcpServer
{
public:
    NotesServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto *socket = nextPendingConnection();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, header = QByteArray()]() mutable {
                    header += socket->readAll();
                    const auto end = header.indexOf("\r\n\r\n");
                    if (end < 0)
                        return;
                    const auto lines = header.left(end).split('\n');
                    qsizetype length = 0;
                    QByteArray authorization;
                    for (const auto &line : lines) {
                        if (line.toLower().startsWith("content-length:"))
                            length = line.mid(15).trimmed().toLongLong();
                        if (line.toLower().startsWith("authorization:"))
                            authorization = line.mid(14).trimmed();
                    }
                    if (header.size() < end + 4 + length)
                        return;
                    const auto request = lines.first().split(' ');
                    const auto url = QUrl::fromEncoded(request.value(1));
                    if (url.path() == QStringLiteral("/oauth2/token")) {
                        tokenRequests.append(QUrlQuery(QString::fromLatin1(header.mid(end + 4, length))));
                        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                                      "Connection: close\r\nContent-Length: "
                                      + QByteArray::number(tokenBody.size()) + "\r\n\r\n" + tokenBody);
                        socket->disconnectFromHost();
                        return;
                    }
                    const bool publishing = request.value(0) == "POST";
                    if (publishing) {
                        posts.append(request.value(1));
                        postAuthorizations.append(authorization);
                    } else {
                        boxes.append(QUrlQuery(url).queryItemValue(QStringLiteral("bbox")));
                    }
                    const auto responseBody = publishing ? postBody : body;
                    const auto status = publishing ? postStatus : QByteArray("200 OK");
                    socket->write("HTTP/1.1 " + status + "\r\nContent-Type: text/xml\r\n"
                                  + (publishing ? postHeaders : QByteArray())
                                  + "Connection: close\r\nContent-Length: "
                                  + QByteArray::number(responseBody.size()) + "\r\n\r\n" + responseBody);
                    socket->disconnectFromHost();
                });
            }
        });
    }

    QUrl endpoint() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/api/0.6/notes").arg(serverPort()));
    }

    QByteArray body = noteResponse;
    QByteArray postBody = publishedNoteResponse;
    QByteArray postStatus = "200 OK";
    QByteArray postHeaders;
    QByteArray tokenBody = R"({"access_token":"test-access","token_type":"Bearer","scope":"write_notes write_api write_gpx"})";
    QList<QUrlQuery> tokenRequests;
    QStringList boxes;
    QList<QByteArray> posts;
    QList<QByteArray> postAuthorizations;
};
}

void OsmEditingTest::storesOsmNoteDrafts()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("osm/notes.json"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QPointF location(24.159547, 56.92607);
    {
        OsmNotes notes(path, settings);
        QVERIFY(!notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral(" \t")));
        QVERIFY(!notes.saveDraft({}, {200, 56}, QStringLiteral("CREATE"), QStringLiteral("Invalid location")));
        QVERIFY(!notes.saveDraft(QStringLiteral("-2"), location, QStringLiteral("REOPEN"), {}));
        QVERIFY(!notes.saveDraft({}, location, QStringLiteral("CREATE"), QString(1001, QLatin1Char('a'))));
        QVERIFY(!notes.error().isEmpty());
        QVERIFY(!QFile::exists(path));
        QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral(" Entrance ")));
        QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Crossing")));
        QVERIFY(notes.saveDraft(QStringLiteral("-2"), location, QStringLiteral("CREATE"), QStringLiteral("Ramp")));
        QVERIFY(notes.saveDraft(QStringLiteral("41"), location, QStringLiteral("MODIFY"), QStringLiteral("Surveyed")));
        QVERIFY(notes.saveDraft(QStringLiteral("41"), location, QStringLiteral("DELETE"), {}));
        QCOMPARE(notes.drafts().size(), 3);
        QCOMPARE(notes.details(QStringLiteral("-2")).value(QStringLiteral("text")).toString(), QStringLiteral("Ramp"));
        QCOMPARE(notes.details(QStringLiteral("-3")).value(QStringLiteral("text")).toString(), QStringLiteral("Crossing"));
        QVERIFY(notes.error().isEmpty());
    }
    OsmNotes restored(path, settings);
    QCOMPARE(restored.pins().size(), 3);
    QCOMPARE(restored.details(QStringLiteral("41")).value(QStringLiteral("action")).toString(), QStringLiteral("DELETE"));
    QCOMPARE(restored.details(QStringLiteral("41")).value(QStringLiteral("location")).toPointF(), location);
    QVERIFY(restored.removeDraft(QStringLiteral("41")));
    QVERIFY(!restored.removeDraft(QStringLiteral("41")));
    QCOMPARE(OsmNotes(path, settings).drafts().size(), 2);

    const QByteArray broken = "{\"items\":[{\"id\":\"-2\",\"action\":\"DELETE\"}]}";
    QVERIFY(MapDownloadFixtures::writeFile(path, broken));
    OsmNotes damaged(path, settings);
    QVERIFY(!damaged.error().isEmpty());
    QVERIFY(!damaged.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Do not overwrite")));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), broken);
}

void OsmEditingTest::loadsNearbyOsmNotes()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    NotesServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    OsmNotes notes(directory.filePath(QStringLiteral("notes.json")), settings, server.endpoint());
    notes.setProfile(QStringLiteral("pedestrian"));
    const QGeoRectangle riga({56.97, 24.10}, {56.90, 24.21});
    notes.setViewport(riga, 7);
    notes.setNearbyEnabled(true);
    QVERIFY(!notes.loading());
    notes.setViewport(riga, 16);
    QVERIFY(notes.loading());
    notes.setViewport({{56.96, 24.11}, {56.91, 24.20}}, 16);
    QTRY_VERIFY(!notes.loading());
    QCOMPARE(server.boxes.size(), 1);
    QCOMPARE(server.boxes.first(), QStringLiteral("24.0450000,56.8650000,24.2650000,57.0050000"));
    QCOMPARE(notes.pins().size(), 1);
    QCOMPARE(notes.pins().first().id, QStringLiteral("41"));
    const auto note = notes.details(QStringLiteral("41"));
    const auto comment = note.value(QStringLiteral("comments")).toList().constFirst().toMap();
    QCOMPARE(comment.value(QStringLiteral("user")).toString(), QStringLiteral("Surveyor"));
    QCOMPARE(comment.value(QStringLiteral("text")).toString(), QStringLiteral("Missing entrance & ramp"));
    notes.setShowClosed(true);
    QCOMPARE(notes.pins().size(), 2);
    QVERIFY(notes.pins().at(1).closed);
    QVERIFY(notes.saveDraft(QStringLiteral("41"), note.value(QStringLiteral("location")).toPointF(),
                           QStringLiteral("MODIFY"), QStringLiteral("Surveyed")));
    QCOMPARE(notes.pins().size(), 2);
    QVERIFY(notes.pins().first().draft);
    QCOMPARE(notes.details(QStringLiteral("41")).value(QStringLiteral("comments")).toList().size(), 1);
    notes.setProfile(QStringLiteral("car"));
    QVERIFY(!notes.nearbyEnabled() && !notes.showClosed());
    QCOMPARE(notes.pins().size(), 1);
    notes.setProfile(QStringLiteral("pedestrian"));
    QVERIFY(notes.nearbyEnabled() && notes.showClosed());
    QTRY_VERIFY(!notes.loading());
    QCOMPARE(server.boxes.size(), 2);

    server.body = "<osm><note";
    notes.refresh();
    QTRY_VERIFY(!notes.loading());
    QVERIFY(!notes.error().isEmpty());
    QCOMPARE(notes.pins().size(), 1);
    server.body = "<osm/>";
    notes.refresh();
    notes.setViewport({{1, 179.5}, {-1, -179.5}}, 9);
    QTRY_VERIFY(!notes.loading());
    QCOMPARE(server.boxes.size(), 6);
    QCOMPARE(server.boxes.at(4), QStringLiteral("179.0000000,-2.0000000,180.0000000,2.0000000"));
    QCOMPARE(server.boxes.at(5), QStringLiteral("-180.0000000,-2.0000000,-179.0000000,2.0000000"));
    QVERIFY(notes.error().isEmpty());
    QCOMPARE(notes.pins().size(), 1);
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
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("osmNotes"), QVariant::fromValue(&notes)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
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
        QVERIFY2(control && control->isVisible(), name);
        tapAt(sceneCenter(control));
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("osmNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    waitForLayers(window);
    tap("showNearbyOsmNotes");
    QTRY_VERIFY(notes.nearbyEnabled());
    auto *page = item("osmNotesPage");
    QVERIFY(page && QMetaObject::invokeMethod(page, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    QTRY_COMPARE(notes.pins().size(), 1);
    QTRY_VERIFY(!notes.loading());
    window->grabWindow();
    tapAt(sceneCenter(map));
    QTRY_VERIFY(item("osmNotesPage") && item("osmNotesPage")->isVisible());
    waitForLayers(window);
    QCOMPARE(item("osmNotesPage")->property("noteId").toString(), QStringLiteral("41"));
    saveScreenshot(window, QStringLiteral("phone-osm-note.png"));
    tap("osmNoteMessage");
    item("osmNoteMessage")->setProperty("text", QStringLiteral("The ramp is on the other side."));
    tap("saveOsmNoteComment");
    QTRY_COMPARE(notes.details(QStringLiteral("41")).value(QStringLiteral("action")).toString(), QStringLiteral("MODIFY"));
    QVERIFY(QMetaObject::invokeMethod(item("osmNotesPage"), "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);

    const auto position = sceneCenter(map) + QPoint(40, 35);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *actionsSheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    QVERIFY(actionsSheet);
    tapPlaceAction(window, touch, "addOsmNote");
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
    tap("saveNewOsmNote");
    QTRY_COMPARE(saveClicked.size(), 1);
    QVERIFY(!notes.error().isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), broken);
    file.close();
    QVERIFY(editor->property("visible").toBool());
    QCOMPARE(item("newOsmNoteText")->property("text").toString(),
             QStringLiteral("There is a marked crossing here."));
    QVERIFY(MapDownloadFixtures::writeFile(path, original));
    tap("saveNewOsmNote");
    QTRY_COMPARE(saveClicked.size(), 2);
    QTRY_COMPARE(notes.drafts().size(), 2);
    QCOMPARE(notes.details(QStringLiteral("-2")).value(QStringLiteral("text")).toString(),
             QStringLiteral("There is a marked crossing here."));
    QTRY_VERIFY(!editor->property("visible").toBool());
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    waitForLayers(window);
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

void OsmEditingTest::publishesOsmNoteDrafts()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    NotesServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto path = directory.filePath(QStringLiteral("notes.json"));
    OsmNotes notes(path, settings, server.endpoint());
    QSignalSpy finished(&notes, &OsmNotes::publicationFinished);
    const auto draftId = QStringLiteral("-2");
    const auto noteId = QStringLiteral("51");
    const auto commentId = QStringLiteral("41");
    const auto uncertain = QStringLiteral("publicationUncertain");
    const QPointF location(24.159547, 56.92607);
    const auto text = QStringLiteral("Ieeja + lifts & rampas? #ē");
    QVERIFY(notes.saveDraft(commentId, location, QStringLiteral("MODIFY"), QStringLiteral("Comment")));
    QVERIFY(!notes.publishNewDraft(commentId, false));
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), text));

    server.postStatus = "403 Forbidden";
    QVERIFY(notes.publishNewDraft(draftId, false));
    QCOMPARE(notes.publishingDraftId(), draftId);
    QVERIFY(!notes.publishNewDraft(draftId, true));
    QVERIFY(!notes.saveDraft(draftId, location, QStringLiteral("CREATE"), QStringLiteral("Changed")));
    QVERIFY(!notes.removeDraft(draftId));
    QVERIFY(OsmNotes(path, settings).details(draftId).value(uncertain).toBool());
    {
        OsmNotes other(path, settings, server.endpoint());
        QVERIFY(!other.saveDraft(draftId, location, QStringLiteral("CREATE"), QStringLiteral("Concurrent edit")));
        QVERIFY(!other.removeDraft(draftId));
        QVERIFY(!other.publishNewDraft(draftId, true));
    }
    QTRY_VERIFY(notes.publishingDraftId().isEmpty());
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.at(0).at(0).toString(), draftId);
    QCOMPARE(finished.at(0).at(1).toBool(), false);
    QCOMPARE(finished.at(0).at(2).toBool(), false);
    QVERIFY(finished.at(0).at(3).toString().contains(QStringLiteral("403")));
    QCOMPARE(server.posts.size(), 1);
    QVERIFY(server.posts.first().startsWith("/api/0.6/notes?lat=56.9260700&lon=24.1595470&text="));
    QVERIFY(server.posts.first().contains("%2B"));
    QVERIFY(server.posts.first().contains("%26"));
    const auto target = QUrl::fromEncoded(server.posts.first());
    QCOMPARE(QUrlQuery(target).queryItemValue(QStringLiteral("text"), QUrl::FullyDecoded),
             text + QStringLiteral("\n\n#osmlin"));
    QVERIFY(notes.publicationError().contains(QStringLiteral("403")));
    QVERIFY(!OsmNotes(path, settings).details(draftId).value(uncertain).toBool());

    server.postStatus = "307 Temporary Redirect";
    server.postHeaders = "Location: " + server.endpoint().toEncoded() + "/redirected\r\n";
    QVERIFY(notes.publishNewDraft(draftId, false));
    QTRY_VERIFY(notes.publishingDraftId().isEmpty());
    QCOMPARE(server.posts.size(), 2);
    QVERIFY(!notes.publicationError().isEmpty());
    {
        OsmNotes restarted(path, settings, server.endpoint());
        QVERIFY(restarted.details(draftId).value(uncertain).toBool());
        QVERIFY(!restarted.publishNewDraft(draftId, false));
    }

    server.postStatus = "200 OK";
    server.postHeaders.clear();
    server.postBody = noteResponse;
    QVERIFY(notes.publishNewDraft(draftId, true));
    QTRY_VERIFY(notes.publishingDraftId().isEmpty());
    QCOMPARE(server.posts.size(), 3);
    QVERIFY(notes.details(draftId).value(uncertain).toBool());
    QVERIFY(!notes.publicationError().isEmpty());
    QVERIFY(!notes.publishNewDraft(draftId, false));

    server.postBody = publishedNoteResponse;
    QString published;
    connect(&notes, &OsmNotes::notePublished, &notes, [&published, &draftId](const QString &oldId, const QString &newId) {
        QCOMPARE(oldId, draftId);
        published = newId;
    });
    QVERIFY(notes.publishNewDraft(draftId, true));
    QTRY_COMPARE(published, noteId);
    QCOMPARE(finished.size(), 4);
    QCOMPARE(finished.last().at(0).toString(), draftId);
    QCOMPARE(finished.last().at(1).toBool(), true);
    QCOMPARE(finished.last().at(2).toBool(), true);
    QVERIFY(finished.last().at(3).toString().isEmpty());
    QVERIFY(notes.publicationError().isEmpty());
    QCOMPARE(notes.pins().size(), 1);
    QVERIFY(notes.details(draftId).isEmpty());
    QVERIFY(OsmNotes(path, settings).details(draftId).isEmpty());
    QCOMPARE(notes.details(noteId).value(QStringLiteral("location")).toPointF(), location);
    QCOMPARE(notes.details(noteId).value(QStringLiteral("title")).toString(), QStringLiteral("New entrance"));
    QCOMPARE(server.posts.size(), 4);

    // A request timeout does not prove that the server rejected the note.
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Another entrance")));
    server.postStatus = "408 Request Timeout";
    QVERIFY(notes.publishNewDraft(draftId, false));
    QTRY_VERIFY(notes.publishingDraftId().isEmpty());
    OsmNotes restarted(path, settings, server.endpoint());
    QVERIFY(restarted.details(draftId).value(uncertain).toBool());
    QVERIFY(!restarted.publishNewDraft(draftId, false));
    server.postStatus = "200 OK";
    QVERIFY(restarted.publishNewDraft(draftId, true));
    QTRY_VERIFY(restarted.publishingDraftId().isEmpty());
    QVERIFY(restarted.details(draftId).isEmpty());
}

void OsmEditingTest::publishesOsmBulkDrafts()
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
    const QPointF location(0, 0);
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("New entrance")));
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Second entrance")));
    const QVariantMap first{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), QStringLiteral("-2")}};
    const QVariantMap second{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), QStringLiteral("-3")}};
    QVERIFY(!bulk.start({first, first}, {}));
    QVERIFY(!bulk.start({QVariantMap{{QStringLiteral("kind"), QStringLiteral("poi")}, {QStringLiteral("id"), QStringLiteral("-2")}}}, {}));
    QVERIFY(bulk.start({first, second}, {}));
    QVERIFY(!bulk.start({first}, {}));
    QTRY_VERIFY(!bulk.running());
    QCOMPARE(server.posts.size(), 2);
    QCOMPARE(bulk.results().size(), 2);
    QVERIFY(bulk.results().at(0).toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(bulk.results().at(0).toMap().value(QStringLiteral("localRemoved")).toBool());
    QVERIFY(notes.drafts().isEmpty());

    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Cancel me")));
    {
        // A second instance must reload before writing and may not silently publish
        // a draft changed after the first instance selected it.
        OsmNotes other(directory.filePath(QStringLiteral("notes.json")), settings, server.endpoint());
        const auto id = QStringLiteral("-2");
        const auto snapshot = notes.details(id);
        QVERIFY(other.saveDraft(id, location, QStringLiteral("CREATE"), QStringLiteral("Edited elsewhere")));
        QVERIFY(!notes.publishIfUnchanged(id, snapshot, false));
        QCOMPARE(server.posts.size(), 2);
        QCOMPARE(OsmNotes(directory.filePath(QStringLiteral("notes.json")), settings).details(id)
                     .value(QStringLiteral("text")).toString(), QStringLiteral("Edited elsewhere"));
        QVERIFY(notes.saveDraft(id, location, QStringLiteral("CREATE"), QStringLiteral("Cancel me")));
        QVERIFY(other.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Independent addition")));
        QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Another addition")));
        const OsmNotes fresh(directory.filePath(QStringLiteral("notes.json")), settings);
        QCOMPARE(fresh.drafts().size(), 3);
    }
    QVERIFY(bulk.start({first}, {}));
    bulk.cancel();
    QTRY_VERIFY(!bulk.running());
    QCOMPARE(server.posts.size(), 2);
    QVERIFY(!notes.drafts().isEmpty());
    QVERIFY(bulk.results().isEmpty());

    // A timeout is ambiguous: preserve the draft and refuse automatic retry.
    server.postStatus = "408 Request Timeout";
    QVERIFY(bulk.start({first}, {}));
    QTRY_VERIFY(!bulk.running());
    QCOMPARE(server.posts.size(), 3);
    QCOMPARE(bulk.results().size(), 1);
    QVERIFY(!bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(notes.details(QStringLiteral("-2")).value(QStringLiteral("publicationUncertain")).toBool());
    server.postStatus = "200 OK";
    QVERIFY(bulk.start({first}, {}));
    QTRY_VERIFY(!bulk.running());
    QCOMPARE(server.posts.size(), 3);
    QVERIFY(!bulk.results().first().toMap().value(QStringLiteral("error")).toString().isEmpty());

    // A queued draft edited during another upload must not publish the new content silently.
    server.postStatus = "200 OK";
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("First queued")));
    const auto queued = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Second queued")));
    const auto changed = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
    const QVariantMap queuedItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), queued}};
    const QVariantMap changedItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), changed}};
    bool edited = false;
    const auto connection = connect(&bulk, &OsmBulkUpload::changed, &bulk, [&] {
        if (!edited && bulk.results().size() == 1) {
            edited = true;
            QVERIFY(notes.saveDraft(changed, location, QStringLiteral("CREATE"), QStringLiteral("Edited after selection")));
        }
    });
    QVERIFY(bulk.start({queuedItem, changedItem}, {}));
    QTRY_VERIFY(!bulk.running());
    disconnect(connection);
    QVERIFY(edited);
    QCOMPARE(server.posts.size(), 4);
    QCOMPARE(bulk.results().size(), 2);
    QVERIFY(!bulk.results().last().toMap().value(QStringLiteral("error")).toString().isEmpty());
    QCOMPARE(notes.details(changed).value(QStringLiteral("text")).toString(), QStringLiteral("Edited after selection"));

    // Stopping after a completed upload leaves the remaining draft untouched.
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Upload before stopping")));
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
    QCOMPARE(server.posts.size(), 5);
    QCOMPARE(bulk.results().size(), 1);
    QCOMPARE(notes.details(changed).value(QStringLiteral("text")).toString(), QStringLiteral("Edited after selection"));

    // A definite rejection of one item does not prevent the next item from uploading.
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Rejected note")));
    const auto rejected = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Successful note")));
    const auto successful = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
    const QVariantMap rejectedItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), rejected}};
    const QVariantMap successfulItem{{QStringLiteral("kind"), QStringLiteral("note")}, {QStringLiteral("id"), successful}};
    server.postStatus = "403 Forbidden";
    const auto failureConnection = connect(&bulk, &OsmBulkUpload::changed, &bulk, [&] {
        if (bulk.results().size() == 1)
            server.postStatus = "200 OK";
    });
    QVERIFY(bulk.start({rejectedItem, successfulItem}, {}));
    QTRY_VERIFY(!bulk.running());
    disconnect(failureConnection);
    QCOMPARE(server.posts.size(), 7);
    QCOMPARE(bulk.results().size(), 2);
    QVERIFY(!bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(bulk.results().last().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(!notes.details(rejected).isEmpty());
    QVERIFY(!notes.details(rejected).value(QStringLiteral("publicationUncertain")).toBool());
    QVERIFY(notes.details(successful).isEmpty());

    // Retrying the original mixed selection must not resend its completed item.
    QVERIFY(bulk.start({rejectedItem, successfulItem}, {}));
    QTRY_VERIFY(!bulk.running());
    QCOMPARE(server.posts.size(), 8);
    QCOMPARE(bulk.results().size(), 2);
    QVERIFY(bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(bulk.results().first().toMap().value(QStringLiteral("localRemoved")).toBool());
    QVERIFY(!bulk.results().last().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(!bulk.results().last().toMap().value(QStringLiteral("error")).toString().isEmpty());
    const auto rejectedRequest = QUrlQuery(QUrl::fromEncoded(server.posts.at(5)))
                                     .queryItemValue(QStringLiteral("text"));
    const auto successfulRequest = QUrlQuery(QUrl::fromEncoded(server.posts.at(6)))
                                       .queryItemValue(QStringLiteral("text"));
    const auto retryRequest = QUrlQuery(QUrl::fromEncoded(server.posts.at(7)))
                                  .queryItemValue(QStringLiteral("text"));
    QCOMPARE(rejectedRequest, QStringLiteral("Rejected note%0A%0A#osmlin"));
    QCOMPARE(successfulRequest, QStringLiteral("Successful note%0A%0A#osmlin"));
    QCOMPARE(retryRequest, rejectedRequest);
    QVERIFY(notes.details(rejected).isEmpty());
    QVERIFY(notes.details(successful).isEmpty());

    // A second writer can change the selected note before the queue dispatches.
    // Reject that stale item, but still publish the next unchanged one.
    QVERIFY(notes.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Unchanged note")));
    const auto unchanged = notes.drafts().first().toMap().value(QStringLiteral("id")).toString();
    const QVariantMap unchangedItem{{QStringLiteral("kind"), QStringLiteral("note")},
                                    {QStringLiteral("id"), unchanged}};
    OsmNotes writer(directory.filePath(QStringLiteral("notes.json")), settings, server.endpoint());
    QVERIFY(bulk.start({changedItem, unchangedItem}, {}));
    QVERIFY(writer.saveDraft(changed, location, QStringLiteral("CREATE"), QStringLiteral("Newer draft")));
    QTRY_VERIFY(!bulk.running());
    QCOMPARE(bulk.results().size(), 2);
    const auto staleResult = bulk.results().first().toMap();
    QCOMPARE(staleResult.value(QStringLiteral("id")).toString(), changed);
    QVERIFY(!staleResult.value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(!staleResult.value(QStringLiteral("localRemoved")).toBool());
    QVERIFY(!staleResult.value(QStringLiteral("error")).toString().isEmpty());
    QVERIFY(bulk.results().last().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QCOMPARE(server.posts.size(), 9);
    QCOMPARE(QUrlQuery(QUrl::fromEncoded(server.posts.last())).queryItemValue(QStringLiteral("text")),
             QStringLiteral("Unchanged note%0A%0A#osmlin"));
    const OsmNotes reopened(directory.filePath(QStringLiteral("notes.json")), settings);
    QCOMPARE(reopened.details(changed).value(QStringLiteral("text")).toString(), QStringLiteral("Newer draft"));
    QVERIFY(reopened.details(unchanged).isEmpty());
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
    const auto description = QStringLiteral("New entrance. ").repeated(9).trimmed();
    QVERIFY(notes.saveDraft({}, {0, 0}, QStringLiteral("CREATE"), description));
    for (int index = 0; index < 8; ++index) {
        const auto text = QStringLiteral("Other draft %1. ").arg(index + 1).repeated(12).trimmed();
        QVERIFY(notes.saveDraft({}, {0, 0}, QStringLiteral("CREATE"), text));
    }
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("osmNotes"), QVariant::fromValue(&notes)},
                                 {QStringLiteral("osmPoiEdits"), QVariant::fromValue(&pois)},
                                 {QStringLiteral("osmBulkUpload"), QVariant::fromValue(&bulk)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    tap("compactMapMenu");
    QTRY_VERIFY(drawer->property("opened").toBool());
    QTRY_VERIFY(item("compactDrawerAction-osmBulkUploadAction"));
    auto *drawerEntry = item("compactDrawerAction-osmBulkUploadAction");
    revealControl(drawerEntry);
    tap("compactDrawerAction-osmBulkUploadAction");
    QTRY_VERIFY(!drawer->property("opened").toBool());
    waitForLayers(window);
    QTRY_VERIFY(item("osmBulkUploadPage"));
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
    tap("osmBulkNote-2");
    tap("osmBulkUploadStart");
    QTRY_VERIFY(item("acceptOsmBulkUpload") && item("acceptOsmBulkUpload")->isVisible());
    waitForLayers(window);
    QVERIFY(server.posts.isEmpty());
    saveScreenshot(window, QStringLiteral("phone-osm-bulk-confirmation.png"));
    QVERIFY(notes.saveDraft(QStringLiteral("-2"), {0, 0}, QStringLiteral("CREATE"), QStringLiteral("Revised entrance")));
    tap("acceptOsmBulkUpload");
    QTRY_COMPARE(bulk.results().size(), 1);
    QTRY_VERIFY(!bulk.running());
    QVERIFY(server.posts.isEmpty());
    QVERIFY(bulk.results().first().toMap().value(QStringLiteral("error")).toString()
                .contains(QStringLiteral("changed after selection")));

    waitForLayers(window);
    scrollToEnd();
    tap("osmBulkNote-2");
    tap("osmBulkUploadStart");
    QTRY_VERIFY(item("acceptOsmBulkUpload") && item("acceptOsmBulkUpload")->isVisible());
    waitForLayers(window);
    tap("acceptOsmBulkUpload");
    QTRY_COMPARE(server.posts.size(), 1);
    QTRY_VERIFY(!bulk.running());
    QVERIFY(notes.draft(QStringLiteral("-2")).isEmpty());
    QCOMPARE(notes.drafts().size(), 8);
    QVERIFY(bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    scrollToEnd();
    saveScreenshot(window, QStringLiteral("phone-osm-bulk-result.png"));
}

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
    const auto requestCallback = [&](const QUrlQuery &query, const QString &state) {
        QUrl callback(query.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
        callback.setQuery(QUrlQuery({{QStringLiteral("code"), QStringLiteral("test-code")},
                                     {QStringLiteral("state"), state}}));
        auto *reply = network.get(QNetworkRequest(callback));
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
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
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("osmNotes"), QVariant::fromValue(&notes)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("osmNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    tap(signedIn ? "osmNoteDraft41" : "osmNoteDraft-2");
    const auto *publish = signedIn ? "publishSignedInOsmNote" : "publishOsmNote";
    QTRY_VERIFY(item(publish) && item(publish)->isVisible());
    tap(publish);
    QTRY_VERIFY(item("acceptPublishOsmNote") && item("acceptPublishOsmNote")->isVisible());
    waitForLayers(window);
    QVERIFY(server.posts.isEmpty());
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, signedIn ? QStringLiteral("phone-publish-osm-note-with-account.png")
                                   : QStringLiteral("phone-publish-osm-note-confirmation.png"));
    server.postStatus = "403 Forbidden";
    tap("acceptPublishOsmNote");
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
    tap(publish);
    QTRY_VERIFY(item("acceptPublishOsmNote") && item("acceptPublishOsmNote")->isVisible());
    waitForLayers(window);
    tap("acceptPublishOsmNote");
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
    waitForLayers(window);
    if (!signedIn)
        saveScreenshot(window, QStringLiteral("phone-published-osm-note.png"));
}
