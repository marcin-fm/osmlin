#include <OsmAndCore/QtExtensions.h>

#include "mapview/MainWindow.h"
#include "mapview/editing/OsmEditingTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "editing/OsmGpxUpload.h"
#include "editing/OsmBulkUpload.h"
#include "editing/OsmNotes.h"
#include "editing/OsmPoiEdits.h"
#include "tracks/Tracks.h"

#include <QAccessible>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <QtTest>
#include <zlib.h>

using namespace MapViewTestSupport;

namespace {
class PoiServer : public QTcpServer
{
public:
    struct Request {
        QByteArray line, authorization, body, contentType;
    };

    PoiServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto *socket = nextPendingConnection();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, data = QByteArray()]() mutable {
                    data += socket->readAll();
                    const auto end = data.indexOf("\r\n\r\n");
                    if (end < 0)
                        return;
                    const auto lines = data.left(end).split('\n');
                    Request request;
                    request.line = lines.first().trimmed();
                    qsizetype length = 0;
                    for (const auto &line : lines) {
                        if (line.toLower().startsWith("content-length:"))
                            length = line.mid(15).trimmed().toLongLong();
                        if (line.toLower().startsWith("authorization:"))
                            request.authorization = line.mid(14).trimmed();
                        if (line.toLower().startsWith("content-type:"))
                            request.contentType = line.mid(13).trimmed();
                    }
                    if (data.size() < end + 4 + length)
                        return;
                    request.body = data.mid(end + 4, length);
                    auto status = QByteArray("200 OK");
                    QByteArray response;
                    if (request.line.startsWith("POST /oauth2/token ")) {
                        response = R"({"access_token":"test-access","token_type":"Bearer","scope":"write_notes write_api write_gpx"})";
                    } else {
                        requests.append(request);
                        if (request.line.startsWith("GET /api/0.6/node/")) {
                            response = node;
                        } else if (request.line.startsWith("PUT /api/0.6/changeset/create ")) {
                            response = "789";
                        } else if (request.line.startsWith("POST /api/0.6/changeset/789/upload ")) {
                            response = diff;
                            status = uploadStatus;
                        } else if (request.line.startsWith("PUT /api/0.6/changeset/789/close ")) {
                            status = closeStatus;
                        } else if (request.line.startsWith("POST /api/0.6/gpx/create ")) {
                            status = traceStatuses.isEmpty() ? QByteArray("200 OK") : traceStatuses.takeFirst();
                            response = status.startsWith("200 ") ? traceResponse : QByteArray("Test rejection");
                        } else {
                            status = "404 Not Found";
                        }
                    }
                    socket->write("HTTP/1.1 " + status + "\r\nContent-Type: "
                                  + (request.line.startsWith("POST /oauth2/token ") ? "application/json" : "text/xml")
                                  + "\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(response.size()) + "\r\n\r\n" + response);
                    socket->disconnectFromHost();
                });
            }
        });
    }

    QUrl url(const QString &path) const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(serverPort()) + path);
    }

    OsmAccount makeAccount() const
    {
        return OsmAccount(QStringLiteral("test-client"), url(QStringLiteral("/oauth2/authorize")),
                          url(QStringLiteral("/oauth2/token")));
    }

    void signIn(OsmAccount &account)
    {
        account.signIn();
        const QUrlQuery authorization(account.authorizationUrl());
        QUrl callback(authorization.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
        callback.setQuery(QUrlQuery({{QStringLiteral("code"), QStringLiteral("test-code")},
                                     {QStringLiteral("state"), authorization.queryItemValue(QStringLiteral("state"))}}));
        QNetworkAccessManager network;
        network.get(QNetworkRequest(callback));
        QTRY_VERIFY2(account.signedIn(), qPrintable(account.error()));
    }

    QList<Request> requests;
    QByteArray node = "<osm><node id=\"41\" version=\"6\" lat=\"56.93\" lon=\"24.16\">"
                      "<tag k=\"amenity\" v=\"cafe\"/><tag k=\"name\" v=\"Server name\"/>"
                      "<tag k=\"old_name\" v=\"Obsolete\"/><tag k=\"wheelchair\" v=\"yes\"/>"
                      "</node></osm>";
    QByteArray diff = "<diffResult><node old_id=\"-2\" new_id=\"51\" new_version=\"1\"/></diffResult>";
    QByteArray uploadStatus = "200 OK";
    QByteArray closeStatus = "200 OK";
    QList<QByteArray> traceStatuses;
    QByteArray traceResponse = "12345";
};

bool importTrace(Tracks &tracks, const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="56.926" lon="24.159"><time>2024-06-05T12:00:00Z</time></trkpt>
        <trkpt lat="56.927" lon="24.159"><time>2024-06-05T12:01:00Z</time></trkpt></trkseg></trk></gpx>)";
    if (file.write(gpx) != gpx.size())
        return false;
    file.close();
    return tracks.importGpx(QUrl::fromLocalFile(path));
}

QMap<QByteArray, QByteArray> traceParts(const PoiServer::Request &request)
{
    const QByteArray prefix("multipart/form-data; boundary=");
    if (!request.contentType.startsWith(prefix))
        return {};
    auto boundary = request.contentType.mid(prefix.size());
    if (boundary.startsWith('"') && boundary.endsWith('"'))
        boundary = boundary.mid(1, boundary.size() - 2);
    const auto delimiter = QByteArray("--") + boundary;
    const QByteArray formName("form-data; name=\"");
    QMap<QByteArray, QByteArray> parts;
    auto position = request.body.indexOf(delimiter);
    while (position >= 0) {
        const auto start = position + delimiter.size();
        if (request.body.mid(start, 4) == "--\r\n")
            return parts;
        const auto headerEnd = request.body.indexOf("\r\n\r\n", start);
        const auto nameStart = request.body.indexOf(formName, start);
        if (headerEnd < 0 || nameStart < 0 || nameStart >= headerEnd)
            return {};
        const auto nameEnd = request.body.indexOf('"', nameStart + formName.size());
        position = request.body.indexOf("\r\n" + delimiter, headerEnd + 4);
        if (nameEnd < 0 || position < 0)
            return {};
        parts.insert(request.body.mid(nameStart + formName.size(), nameEnd - nameStart - formName.size()),
                     request.body.mid(headerEnd + 4, position - headerEnd - 4));
        position += 2;
    }
    return {};
}

QByteArray traceXml(QByteArray gzip)
{
    QByteArray xml(8192, '\0');
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef *>(gzip.data());
    stream.avail_in = static_cast<uInt>(gzip.size());
    stream.next_out = reinterpret_cast<Bytef *>(xml.data());
    stream.avail_out = static_cast<uInt>(xml.size());
    if (inflateInit2(&stream, 16 + MAX_WBITS) != Z_OK)
        return {};
    const auto result = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
    return result == Z_STREAM_END ? xml.left(stream.total_out) : QByteArray();
}
}

static void verifyPoiBackup(const QUrl &backup, const QVariantMap &updated, const QVariantMap &cafe)
{
    QFile backupFile(backup.toLocalFile());
    QVERIFY(backupFile.open(QIODevice::ReadOnly));
    const auto items = QJsonDocument::fromJson(backupFile.readAll()).object().value("items").toArray();
    QCOMPARE(items.size(), 3);
    bool foundExisting = false;
    for (const auto &item : items) {
        const auto entry = item.toObject();
        const auto entity = entry.value("entity").toObject();
        if (entity.value("id").toInteger() == 9007199254740993LL) {
            foundExisting = true;
            QCOMPARE(entity.value("type").toString(), QStringLiteral("NODE"));
            QCOMPARE(entity.value("action").toString(), QStringLiteral("modify"));
            QCOMPARE(entity.value("tags").toObject().toVariantMap(), updated);
            QCOMPARE(entry.value("original").toObject().toVariantMap(), cafe);
            QVERIFY(!entry.value("publicationUncertain").toBool());
        }
    }
    QVERIFY(foundExisting);
}

static void verifyChangedNode(QXmlStreamReader &xml, const QString &action, const QString &id,
                              const QVariantMap &tags)
{
    QVERIFY(xml.readNextStartElement());
    QCOMPARE(xml.name(), action);
    QVERIFY(xml.readNextStartElement());
    QCOMPARE(xml.name(), QStringLiteral("node"));
    QCOMPARE(xml.attributes().value(u"id"), id);
    QCOMPARE(xml.attributes().value(u"lat").toDouble(), 56.92607);
    QCOMPARE(xml.attributes().value(u"lon").toDouble(), 24.159547);
    QVariantMap readTags;
    while (xml.readNextStartElement()) {
        QCOMPARE(xml.name(), QStringLiteral("tag"));
        readTags.insert(xml.attributes().value(u"k").toString(), xml.attributes().value(u"v").toString());
        xml.skipCurrentElement();
    }
    QCOMPARE(readTags, tags);
    QVERIFY(!xml.readNextStartElement());
}

static void verifyPoiChanges(const QUrl &output, const QVariantMap &existing, const QVariantMap &deletion,
                             const QVariantMap &updated, const QVariantMap &cafe)
{
    QFile file(output.toLocalFile());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QXmlStreamReader xml(&file);
    QVERIFY(xml.readNextStartElement());
    QCOMPARE(xml.name(), QStringLiteral("osmChange"));
    verifyChangedNode(xml, QStringLiteral("create"), QStringLiteral("-2"), cafe);
    if (QTest::currentTestFailed())
        return;
    verifyChangedNode(xml, QStringLiteral("modify"), existing.value("id").toString(), updated);
    if (QTest::currentTestFailed())
        return;
    verifyChangedNode(xml, QStringLiteral("delete"), deletion.value("id").toString(), cafe);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!xml.readNextStartElement());
    QVERIFY(!xml.hasError());
}

void OsmEditingTest::persistsAndExportsOsmPoiDrafts()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto database = directory.filePath(QStringLiteral("poi.sqlite"));
    const auto output = QUrl::fromLocalFile(directory.filePath(QStringLiteral("drafts.osc")));
    const auto backup = QUrl::fromLocalFile(directory.filePath(QStringLiteral("drafts.json")));
    const QPointF location(24.159547, 56.92607);
    const QVariantMap cafe{{"amenity", QStringLiteral("cafe")}};
    const QVariantMap existing{{"id", QStringLiteral("9007199254740993")}, {"location", location}, {"tags", cafe}};
    const QVariantMap deletion{{"id", QStringLiteral("42")}, {"location", location}, {"tags", cafe}};
    auto updated = cafe;
    updated.insert(QStringLiteral("name"), QStringLiteral("Coffee & Friends"));

    {
        OsmPoiEdits edits(database);
        QCOMPARE(edits.typeTags(QStringLiteral("cafe")), cafe);
        QCOMPARE(edits.typeTags(QStringLiteral("charging_station")),
                 (QVariantMap{{"amenity", QStringLiteral("charging_station")}}));
        QCOMPARE(edits.typeTags(QStringLiteral("embassy")),
                 (QVariantMap{{"office", QStringLiteral("diplomatic")}, {"diplomatic", QStringLiteral("embassy")}}));
        QVERIFY(edits.types().contains(QVariantMap{{"id", QStringLiteral("fast_food")},
                                                   {"title", QStringLiteral("Fast food")}}));
        QVERIFY(edits.typeTags(QStringLiteral("ford")).isEmpty());
        QVERIFY(edits.typeTags(QStringLiteral("toll_booth")).isEmpty());
        QVERIFY(edits.typeTags(QStringLiteral("not_a_poi_type")).isEmpty());
        QVERIFY(!edits.exportChanges(output));
        QVERIFY(!edits.exportBackup(backup));
        QVERIFY(!edits.save({{"location", QPointF(0, 100)}}, cafe));
        QVERIFY(!edits.save({{"location", location}}, {{"amenity", 5}}));
        QVERIFY(edits.drafts().isEmpty());
        QVERIFY2(edits.save({{"location", location}}, cafe), qPrintable(edits.error()));
        QVERIFY2(edits.save({{"location", location}}, updated), qPrintable(edits.error()));
        QCOMPARE(edits.draft(QStringLiteral("-2")).value("tags").toMap(), cafe);
        QVERIFY(edits.markDeleted(edits.draft(QStringLiteral("-3"))));
        QVERIFY(edits.draft(QStringLiteral("-3")).isEmpty());
        QVERIFY(edits.save(existing, updated));
        QVERIFY(edits.save(existing, cafe));
        QVERIFY(edits.draft(existing.value("id").toString()).isEmpty());
        QVERIFY(edits.save(existing, updated));
        QVERIFY(edits.markDeleted(deletion));
    }

    OsmPoiEdits reopened(database);
    QCOMPARE(reopened.drafts().size(), 3);
    const auto changed = reopened.draft(existing.value("id").toString());
    QCOMPARE(changed.value("changedTags").toStringList(), QStringList{QStringLiteral("name")});
    QCOMPARE(changed.value("original").toMap(), cafe);
    QVERIFY(!reopened.exportBackup(QUrl(QStringLiteral("https://example.com/drafts.json"))));
    QVERIFY(!reopened.exportBackup(QUrl::fromLocalFile(directory.filePath("missing/drafts.json"))));
    QVERIFY2(reopened.exportBackup(backup), qPrintable(reopened.error()));
    verifyPoiBackup(backup, updated, cafe);
    if (QTest::currentTestFailed())
        return;
    QVERIFY2(reopened.exportChanges(output), qPrintable(reopened.error()));
    verifyPoiChanges(output, existing, deletion, updated, cafe);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(reopened.discard(QStringLiteral("-2")));
    QVERIFY(!reopened.discard(QStringLiteral("-2")));
}

template<typename Tap>
static void openPoiDraftsFromDrawer(QQuickWindow *window, const Tap &tap)
{
    auto *action = window->findChild<QObject *>(QStringLiteral("osmPoiEditsAction"));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *icon = sceneItem(content, QStringLiteral("compactDrawerAction-osmPoiEditsAction-icon"));
    QVERIFY(icon);
    QCOMPARE(icon->property("source").toUrl(), QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/drawer-edit.svg")));
    QVERIFY(icon->property("isMask").toBool());
    QVERIFY(QFile::exists(QStringLiteral(":/qt/qml/Osmlin/drawer-edit.svg")));
    auto *drawerEntry = sceneItem(content, QStringLiteral("compactDrawerAction-osmPoiEditsAction"));
    QVERIFY(drawerEntry);
    revealControl(drawerEntry);
    tap("compactDrawerAction-osmPoiEditsAction");
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QVERIFY(action);
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-osm-poi-drafts.png"));
}

template<typename Find, typename Tap>
static void saveCafeAfterInvalidTags(QQuickWindow *window, OsmPoiEdits &edits, const Find &item, const Tap &tap)
{
    QVERIFY(item("osmPoiName")->setProperty("text", QStringLiteral("Coffee & Friends")));
    QVERIFY(item("osmPoiTags")->setProperty("text", QStringLiteral("missing separator")));
    tap("saveOsmPoiDraft");
    QCOMPARE(edits.drafts().size(), 0);
    auto *error = item("osmPoiEditorError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QVERIFY(!error->property("text").toString().isEmpty());
    QCOMPARE(accessibleError->text(QAccessible::Name), error->property("text").toString());
    QVERIFY(item("osmPoiTags")->setProperty("text", QStringLiteral("amenity=cafe")));
    saveScreenshot(window, QStringLiteral("phone-osm-poi-editor.png"));
    tap("saveOsmPoiDraft");
    QTRY_COMPARE(edits.drafts().size(), 1);
}

void OsmEditingTest::draftsOsmPoiWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    OsmPoiEdits edits(directory.filePath(QStringLiteral("poi.sqlite")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                           {"osmPoiEdits", QVariant::fromValue(&edits)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), name);
        const auto position = sceneCenter(item(name));
        QVERIFY2(window->contentItem()->contains(position), name);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    const auto position = sceneCenter(map) + QPoint(40, 35);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *actionsSheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    QVERIFY(actionsSheet);
    tapPlaceAction(window, touch, "editOsmPoi");
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(!actionsSheet->property("opened").toBool());
    QTRY_VERIFY(item("osmPoiName") && item("osmPoiName")->isVisible());
    saveCafeAfterInvalidTags(window, edits, item, tap);
    if (QTest::currentTestFailed())
        return;
    openPoiDraftsFromDrawer(window, tap);
    if (QTest::currentTestFailed())
        return;
    tap("editOsmPoiDraft");
    QTRY_VERIFY(item("osmPoiName") && item("osmPoiName")->isVisible());
    QCOMPARE(item("osmPoiName")->property("text").toString(), QStringLiteral("Coffee & Friends"));
    QVERIFY(item("osmPoiName")->setProperty("text", QStringLiteral("River Café")));
    tap("saveOsmPoiDraft");
    QTRY_COMPARE(edits.draft(QStringLiteral("-2")).value("tags").toMap().value("name").toString(),
                 QStringLiteral("River Café"));
}

#ifdef OSMLIN_OSM_OAUTH
static void verifyRejectedCreation(PoiServer &server, OsmPoiEdits &edits, QSignalSpy &finished,
                                   const QString &id, const QString &comment)
{
    // A definite rejection leaves an editable draft and still closes the changeset.
    server.uploadStatus = "409 Conflict";
    QVERIFY(edits.publish(id, comment, false));
    QTRY_VERIFY(edits.publishingId().isEmpty());
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.last().at(0).toString(), id);
    QCOMPARE(finished.last().at(1).toBool(), false);
    QCOMPARE(finished.last().at(2).toBool(), false);
    QVERIFY(finished.last().at(3).toString().contains(QStringLiteral("409")));
    QCOMPARE(server.requests.size(), 3);
    QCOMPARE(server.requests.at(0).line, "PUT /api/0.6/changeset/create HTTP/1.1");
    QVERIFY(server.requests.at(0).body.contains("v=\"Surveyed caf\xc3\xa9 &amp; entrance\""));
    QCOMPARE(server.requests.at(1).line, "POST /api/0.6/changeset/789/upload HTTP/1.1");
    QVERIFY(server.requests.at(1).body.contains("<create><node id=\"-2\""));
    QVERIFY(!server.requests.at(1).body.contains("node id=\"-2\" version="));
    QCOMPARE(server.requests.at(2).line, "PUT /api/0.6/changeset/789/close HTTP/1.1");
    QVERIFY(edits.error().contains(QStringLiteral("409")));
    QVERIFY(!edits.draft(id).value("publicationUncertain").toBool());
}

#endif

void OsmEditingTest::publishesOsmPoiDrafts()
{
#ifndef OSMLIN_OSM_OAUTH
    QSKIP("Qt NetworkAuth 6.9 or later is unavailable.");
#else
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PoiServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    auto account = server.makeAccount();
    const auto api = server.url(QStringLiteral("/api/0.6/"));
    const auto database = directory.filePath(QStringLiteral("poi.sqlite"));
    OsmPoiEdits edits(database, &account, api);
    QSignalSpy finished(&edits, &OsmPoiEdits::publicationFinished);
    const QPointF location(24.159547, 56.92607);
    const QVariantMap cafe{{"amenity", QStringLiteral("cafe")}};
    const auto id = QStringLiteral("-2");
    const auto comment = QStringLiteral("Surveyed café & entrance");
    QVERIFY(edits.save({{"location", location}}, cafe));
    QVERIFY(!edits.publish(id, comment, false));
    server.signIn(account);
    QVERIFY(!edits.publish(id, QStringLiteral(" "), false));
    QVERIFY(server.requests.isEmpty());

    verifyRejectedCreation(server, edits, finished, id, comment);
    if (QTest::currentTestFailed())
        return;
    // A malformed success retains the uncertainty across app restarts.
    server.uploadStatus = "200 OK";
    server.diff = "<diffResult><node old_id=\"-3\" new_id=\"51\" new_version=\"1\"/></diffResult>";
    QVERIFY(edits.publish(id, comment, false));
    OsmPoiEdits second(database, &account, api);
    QVERIFY(!second.publish(id, comment, false));
    QVERIFY(!second.discard(id));
    QTRY_VERIFY(edits.publishingId().isEmpty());
    QVERIFY(OsmPoiEdits(database).draft(id).value("publicationUncertain").toBool());
    QVERIFY(!edits.publish(id, comment, false));
    QVERIFY(!edits.save(edits.draft(id), cafe));

    // The node was published even if closing that changeset failed.
    server.diff = "<diffResult><node old_id=\"-2\" new_id=\"51\" new_version=\"1\"/></diffResult>";
    server.closeStatus = "503 Service Unavailable";
    QVERIFY(edits.publish(id, comment, true));
    QTRY_VERIFY(edits.publishingId().isEmpty());
    QCOMPARE(finished.size(), 3);
    QCOMPARE(finished.last().at(0).toString(), id);
    QCOMPARE(finished.last().at(1).toBool(), true);
    QCOMPARE(finished.last().at(2).toBool(), true);
    QVERIFY(finished.last().at(3).toString().contains(QStringLiteral("789")));
    QVERIFY(edits.drafts().isEmpty());
    QCOMPARE(edits.publicationStatus(), QStringLiteral("Published to OpenStreetMap."));
    QVERIFY(edits.error().contains(QStringLiteral("789")));

    server.requests.clear();
    server.closeStatus = "200 OK";
    const auto existingId = QStringLiteral("41");
    auto original = cafe;
    original.insert(QStringLiteral("name"), QStringLiteral("Mapped name"));
    original.insert(QStringLiteral("old_name"), QStringLiteral("Obsolete"));
    const QVariantMap existing{{"id", existingId}, {"location", location}, {"tags", original}};
    auto update = cafe;
    update.insert(QStringLiteral("name"), QStringLiteral("Coffee & Friends"));
    QVERIFY(edits.save(existing, update));
    // A concurrent edit of the same tag must not be overwritten.
    QVERIFY(edits.publish(existingId, comment, false));
    QTRY_VERIFY(edits.publishingId().isEmpty());
    QCOMPARE(server.requests.size(), 1);
    QVERIFY(edits.error().contains(QStringLiteral("name")));
    QVERIFY(!edits.draft(existingId).value("publicationUncertain").toBool());
    QCOMPARE(edits.conflict().value("key").toString(), QStringLiteral("name"));
    QVERIFY(edits.resolveConflict(true));
    QCOMPARE(edits.draft(existingId).value("original").toMap().value("name").toString(), QStringLiteral("Server name"));
    QCOMPARE(OsmPoiEdits(database).draft(existingId).value("tags").toMap().value("name").toString(),
             QStringLiteral("Coffee & Friends"));
    server.requests.clear();
    server.diff = "<diffResult><node old_id=\"41\" new_id=\"41\" new_version=\"7\"/></diffResult>";
    QVERIFY(edits.publish(existingId, comment, false));
    QTRY_VERIFY(edits.publishingId().isEmpty());
    QVERIFY2(edits.drafts().isEmpty(), qPrintable(edits.error()));
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(server.requests.first().line, "GET /api/0.6/node/41 HTTP/1.1");
    const auto payload = server.requests.at(2).body;
    QVERIFY(payload.contains("<modify><node id=\"41\" lat=\"56.93\" lon=\"24.16\" changeset=\"789\" version=\"6\""));
    QVERIFY(payload.contains("k=\"name\" v=\"Coffee &amp; Friends\""));
    QVERIFY(payload.contains("k=\"wheelchair\" v=\"yes\""));
    QVERIFY(!payload.contains("old_name"));
    for (const auto &request : server.requests)
        QCOMPARE(request.authorization, "Bearer test-access");

    QVERIFY(edits.markDeleted(existing));
    server.diff = "<diffResult><node old_id=\"41\"/></diffResult>";
    QVERIFY(edits.publish(existingId, comment, false));
    QTRY_VERIFY(edits.publishingId().isEmpty());
    QVERIFY2(edits.drafts().isEmpty(), qPrintable(edits.error()));
    QVERIFY(server.requests.at(6).body.contains("<delete><node id=\"41\""));

    QVERIFY(edits.save(existing, update));
    server.requests.clear();
    server.node.replace("id=\"41\"", "id=\"42\"");
    QVERIFY(edits.publish(existingId, comment, false));
    QTRY_VERIFY(edits.publishingId().isEmpty());
    QCOMPARE(server.requests.size(), 1);
    QCOMPARE(edits.drafts().size(), 1);
    QVERIFY(!edits.draft(existingId).value("publicationUncertain").toBool());
#endif
}

#ifdef OSMLIN_OSM_OAUTH
struct BulkPoiDrafts
{
    BulkPoiDrafts(const QTemporaryDir &directory, PoiServer &server, OsmAccount &account)
        : settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat),
          notes(directory.filePath(QStringLiteral("notes.json")), settings),
          pois(directory.filePath(QStringLiteral("poi.sqlite")), &account,
               server.url(QStringLiteral("/api/0.6/"))),
          bulk(notes, pois)
    {}

    QSettings settings;
    OsmNotes notes;
    OsmPoiEdits pois;
    OsmBulkUpload bulk;
};

static void checkConcurrentDraftEdit(const QTemporaryDir &directory, PoiServer &server,
                                     OsmAccount &account, BulkPoiDrafts &drafts)
{
    auto &pois = drafts.pois;
    auto &bulk = drafts.bulk;
    // Another process may edit the database without updating this object's cached draft.
    QVERIFY(pois.save({{"location", QPointF(0, 0)}},
                      {{"amenity", QStringLiteral("cafe")}, {"name", QStringLiteral("Original")}}));
    const auto stale = pois.drafts().constLast().toMap();
    const auto staleId = stale.value(QStringLiteral("id")).toString();
    OsmPoiEdits other(directory.filePath(QStringLiteral("poi.sqlite")), &account,
                      server.url(QStringLiteral("/api/0.6/")));
    QVERIFY(other.save(stale, {{"amenity", QStringLiteral("cafe")}, {"name", QStringLiteral("Changed elsewhere")}}));
    const QVariantMap staleItem{{QStringLiteral("kind"), QStringLiteral("poi")}, {QStringLiteral("id"), staleId}};
    QVERIFY(bulk.start({staleItem}, QStringLiteral("Survey")));
    QTRY_VERIFY(!bulk.running());
    QCOMPARE(server.requests.size(), 12);
    QCOMPARE(bulk.results().size(), 1);
    QVERIFY(bulk.results().first().toMap().value(QStringLiteral("error")).toString().contains(QStringLiteral("changed")));
    QCOMPARE(pois.draft(staleId).value(QStringLiteral("tags")).toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Changed elsewhere"));
}
#endif

void OsmEditingTest::publishesOsmBulkPoiDrafts()
{
#ifndef OSMLIN_OSM_OAUTH
    QSKIP("Qt NetworkAuth 6.9 or later is unavailable.");
#else
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PoiServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    auto account = server.makeAccount();
    server.signIn(account);
    if (QTest::currentTestFailed())
        return;
    BulkPoiDrafts drafts(directory, server, account);
    auto &pois = drafts.pois;
    auto &bulk = drafts.bulk;
    QVERIFY(pois.save({{"location", QPointF(0, 0)}},
                      {{"amenity", QStringLiteral("cafe")}, {"name", QStringLiteral("River Café")}}));
    const auto id = pois.drafts().constFirst().toMap().value(QStringLiteral("id")).toString();
    const QVariantMap selection{{QStringLiteral("kind"), QStringLiteral("poi")}, {QStringLiteral("id"), id}};
    QVERIFY(!bulk.start({selection}, QStringLiteral("  ")));
    QVERIFY(server.requests.isEmpty());
    QVERIFY(bulk.start({selection}, QStringLiteral("Survey")));
    QTRY_VERIFY(!bulk.running());
    QCOMPARE(server.requests.size(), 3);
    QVERIFY(bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(bulk.results().first().toMap().value(QStringLiteral("localRemoved")).toBool());
    QVERIFY(pois.draft(id).isEmpty());

    QVERIFY(pois.save({{"location", QPointF(0, 0)}},
                      {{"amenity", QStringLiteral("cafe")}, {"name", QStringLiteral("Another café")}}));
    const auto secondId = pois.drafts().constFirst().toMap().value(QStringLiteral("id")).toString();
    const QVariantMap second{{QStringLiteral("kind"), QStringLiteral("poi")}, {QStringLiteral("id"), secondId}};
    server.uploadStatus = "408 Request Timeout";
    QVERIFY(bulk.start({second}, QStringLiteral("Survey")));
    QTRY_VERIFY(!bulk.running());
    QCOMPARE(server.requests.size(), 6);
    QVERIFY(!bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(pois.draft(secondId).value(QStringLiteral("publicationUncertain")).toBool());
    server.uploadStatus = "200 OK";
    QVERIFY(bulk.start({second}, QStringLiteral("Survey")));
    QTRY_VERIFY(!bulk.running());
    QCOMPARE(server.requests.size(), 6);
    QVERIFY(!bulk.results().first().toMap().value(QStringLiteral("error")).toString().isEmpty());

    // A definite POI upload rejection must not stop the next queued POI.
    QVERIFY(pois.save({{"location", QPointF(0, 0)}},
                      {{"amenity", QStringLiteral("cafe")}, {"name", QStringLiteral("Rejected POI")}}));
    const auto rejectedId = pois.drafts().constLast().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(pois.save({{"location", QPointF(0, 0)}},
                      {{"amenity", QStringLiteral("cafe")}, {"name", QStringLiteral("Accepted POI")}}));
    const auto acceptedId = pois.drafts().constLast().toMap().value(QStringLiteral("id")).toString();
    const QVariantMap rejected{{QStringLiteral("kind"), QStringLiteral("poi")}, {QStringLiteral("id"), rejectedId}};
    const QVariantMap accepted{{QStringLiteral("kind"), QStringLiteral("poi")}, {QStringLiteral("id"), acceptedId}};
    server.uploadStatus = "403 Forbidden";
    const auto failureConnection = connect(&bulk, &OsmBulkUpload::changed, &bulk, [&] {
        if (bulk.results().size() == 1) {
            server.uploadStatus = "200 OK";
            server.diff = "<diffResult><node old_id=\"" + acceptedId.toUtf8()
                          + "\" new_id=\"52\" new_version=\"1\"/></diffResult>";
        }
    });
    QVERIFY(bulk.start({rejected, accepted}, QStringLiteral("Survey")));
    QTRY_VERIFY(!bulk.running());
    disconnect(failureConnection);
    QCOMPARE(server.requests.size(), 12);
    QCOMPARE(bulk.results().size(), 2);
    QVERIFY(!bulk.results().first().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(bulk.results().last().toMap().value(QStringLiteral("remoteConfirmed")).toBool());
    QVERIFY(bulk.results().last().toMap().value(QStringLiteral("localRemoved")).toBool());
    QVERIFY(!pois.draft(rejectedId).isEmpty());
    QVERIFY(!pois.draft(rejectedId).value(QStringLiteral("publicationUncertain")).toBool());
    QVERIFY(pois.draft(acceptedId).isEmpty());
    QVERIFY(server.requests.at(7).body.contains("Rejected POI"));
    QVERIFY(server.requests.at(10).body.contains("Accepted POI"));

    checkConcurrentDraftEdit(directory, server, account, drafts);
#endif
}

#ifdef OSMLIN_OSM_OAUTH
static void saveCafeForPublication(OsmPoiEdits &edits)
{
    QVERIFY(edits.save({{"location", QPointF(24.159547, 56.92607)}},
                       {{"amenity", QStringLiteral("cafe")}, {"name", QStringLiteral("River Café")}}));
}

static void verifyPoiRetryRequests(const PoiServer &server)
{
    QCOMPARE(server.requests.size(), 6);
    QCOMPARE(server.requests.at(0).line, "PUT /api/0.6/changeset/create HTTP/1.1");
    QCOMPARE(server.requests.at(1).line, "POST /api/0.6/changeset/789/upload HTTP/1.1");
    QCOMPARE(server.requests.at(2).line, "PUT /api/0.6/changeset/789/close HTTP/1.1");
    QCOMPARE(server.requests.at(3).line, "PUT /api/0.6/changeset/create HTTP/1.1");
    QCOMPARE(server.requests.at(4).line, "POST /api/0.6/changeset/789/upload HTTP/1.1");
    QCOMPARE(server.requests.at(5).line, "PUT /api/0.6/changeset/789/close HTTP/1.1");
}

#endif

void OsmEditingTest::publishesOsmPoiWithTouch()
{
#ifndef OSMLIN_OSM_OAUTH
    QSKIP("Qt NetworkAuth 6.9 or later is unavailable.");
#else
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    PoiServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    auto account = server.makeAccount();
    server.signIn(account);
    if (QTest::currentTestFailed())
        return;
    OsmPoiEdits edits(directory.filePath(QStringLiteral("poi.sqlite")), &account,
                      server.url(QStringLiteral("/api/0.6/")));
    saveCafeForPublication(edits);
    if (QTest::currentTestFailed())
        return;
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                           {"osmPoiEdits", QVariant::fromValue(&edits)}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), name);
        const auto position = sceneCenter(item(name));
        QVERIFY2(window->contentItem()->contains(position), name);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("osmPoiEditsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    tap("publishOsmPoiDraft");
    QTRY_VERIFY(item("osmPoiChangesetComment") && item("osmPoiChangesetComment")->hasActiveFocus());
    QVERIFY(!item("confirmPublishOsmPoi")->isEnabled());
    QVERIFY(server.requests.isEmpty());
    for (const char ch : QByteArray("Surveyed the entrance"))
        QTest::keyClick(window, ch);
    QTRY_COMPARE(item("osmPoiChangesetComment")->property("text").toString(), QStringLiteral("Surveyed the entrance"));
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-publish-osm-poi.png"));
    server.uploadStatus = "403 Forbidden";
    tap("confirmPublishOsmPoi");
    QTRY_VERIFY(!edits.error().isEmpty());
    QTRY_VERIFY(edits.publishingId().isEmpty());
    auto *error = item("osmPoiPublicationError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), edits.error());
    QVERIFY(!edits.drafts().isEmpty());
    server.uploadStatus = "200 OK";
    tap("publishOsmPoiDraft");
    QTRY_VERIFY(item("osmPoiChangesetComment") && item("osmPoiChangesetComment")->hasActiveFocus());
    for (const char ch : QByteArray("Surveyed the entrance"))
        QTest::keyClick(window, ch);
    tap("confirmPublishOsmPoi");
    QTRY_VERIFY(edits.drafts().isEmpty());
    QTRY_VERIFY(edits.publishingId().isEmpty());
    verifyPoiRetryRequests(server);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("osmPoiPublicationStatus")->height() >= 20);
    QCOMPARE(item("osmPoiPublicationStatus")->property("text").toString(), QStringLiteral("Published to OpenStreetMap."));
    auto *status = QAccessible::queryAccessibleInterface(item("osmPoiPublicationStatus"));
    QVERIFY(status);
    QCOMPARE(status->role(), QAccessible::StaticText);
    QCOMPARE(status->text(QAccessible::Name), QStringLiteral("Published to OpenStreetMap."));
#endif
}

#ifdef OSMLIN_OSM_OAUTH
static void checkPartialTraceUpload(PoiServer &server, OsmAccount &account, OsmGpxUpload &upload,
                                    Tracks &tracks, const QStringList &files)
{
    QCOMPARE(upload.defaultActivity(files), QStringLiteral("car"));
    QCOMPARE(upload.visibility(), QStringLiteral("identifiable"));
    QVERIFY(!upload.upload(files, {}, {}, "trackable"));
    QVERIFY(server.requests.isEmpty());
    server.signIn(account);
    QVERIFY(!upload.upload(files, {}, {}, "private"));
    server.traceStatuses = {"200 OK", "422 Unprocessable Content"};
    QVERIFY(upload.upload(files, " ", "osmlin, car, survey, osmlin", "trackable"));
    QVERIFY(!upload.upload(files, {}, {}, "trackable"));
    QTRY_VERIFY(!upload.uploading());
    QCOMPARE(upload.status(), QStringLiteral("1 of 3 tracks uploaded to OpenStreetMap."));
    QCOMPARE(upload.failures().size(), 2);
    QCOMPARE(upload.savedUploads().size(), 2);
    QVERIFY(upload.failures().first().contains("HTTP 422"));
    QVERIFY(upload.failures().last().startsWith("Missing.gpx:"));
    QCOMPARE(server.requests.size(), 2);
    for (qsizetype i = 0; i < server.requests.size(); ++i) {
        const auto &request = server.requests.at(i);
        QCOMPARE(request.line, QByteArray("POST /api/0.6/gpx/create HTTP/1.1"));
        QCOMPARE(request.authorization, QByteArray("Bearer test-access"));
        const auto parts = traceParts(request);
        QCOMPARE(parts.size(), 4);
        QCOMPARE(parts.value("description"), i == 0 ? QByteArray("River") : QByteArray("Hill"));
        QCOMPARE(parts.value("tags"), i == 0 ? QByteArray("osmlin, car, survey") : QByteArray("osmlin, hiking, survey"));
        QCOMPARE(parts.value("visibility"), QByteArray("trackable"));
        const auto xml = traceXml(parts.value("file"));
        QVERIFY(xml.contains("2024-06-05T12:00:00Z"));
        QVERIFY(xml.contains("56.927"));
    }
    QCOMPARE(tracks.rowCount(), 2);
}

static void checkSavedTraceRetries(PoiServer &server, OsmAccount &account, Tracks &tracks,
                                   QSettings &settings, const QUrl &endpoint)
{
    OsmGpxUpload reopened(tracks, account, settings, endpoint);
    QCOMPARE(reopened.visibility(), QStringLiteral("trackable"));
    server.traceStatuses = {"503 Service Unavailable"};
    QVERIFY(reopened.upload({"River.gpx"}, "A description", "custom", "identifiable"));
    QTRY_VERIFY(!reopened.uploading());
    QCOMPARE(server.requests.size(), 3);
    QCOMPARE(traceParts(server.requests.last()).value("description"), QByteArray("A description"));
    QVERIFY(reopened.failures().first().contains("before retrying"));
    // Retry only after checking the previous attempt; successful earlier traces are not resent.
    server.traceStatuses = {"200 OK"};
    OsmGpxUpload restarted(tracks, account, settings, endpoint);
    QVERIFY(!restarted.retrySaved("River.gpx", false));
    QVERIFY(restarted.retrySaved("River.gpx", true));
    QTRY_VERIFY(!restarted.uploading());
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(restarted.status(), QStringLiteral("1 of 1 tracks uploaded to OpenStreetMap."));
    QVERIFY(restarted.failures().isEmpty());
    QVERIFY(restarted.dismissSaved("Hill.gpx"));
    QVERIFY(restarted.dismissSaved("Missing.gpx"));
    QVERIFY(restarted.savedUploads().isEmpty());

    // A successful HTTP status without a trace ID is not a confirmed upload.
    server.traceResponse = "not a trace id";
    QVERIFY(restarted.upload({"River.gpx"}, "Survey", {}, "trackable"));
    QTRY_VERIFY(!restarted.uploading());
    QCOMPARE(restarted.savedUploads().size(), 1);
    QCOMPARE(restarted.savedUploads().first().toMap().value("state").toString(), QStringLiteral("uncertain"));
    OsmGpxUpload afterMalformed(tracks, account, settings, endpoint);
    QVERIFY(!afterMalformed.retrySaved("River.gpx", false));
    server.traceResponse = "67890";
    QVERIFY(afterMalformed.retrySaved("River.gpx", true));
    QTRY_VERIFY(!afterMalformed.uploading());
    QVERIFY(afterMalformed.savedUploads().isEmpty());
}
#endif

#ifdef OSMLIN_OSM_OAUTH
static void importUploadPair(Tracks &tracks, const QTemporaryDir &directory, const QString &second)
{
    QVERIFY(importTrace(tracks, directory.filePath(QStringLiteral("River.gpx"))));
    QVERIFY(importTrace(tracks, directory.filePath(second)));
}

template<typename Find>
static void checkUploadFeedback(const PoiServer &server, OsmGpxUpload &upload, const Find &item)
{
    QTRY_COMPARE(server.requests.size(), 2);
    QTRY_VERIFY(!upload.uploading());
    QTRY_VERIFY(item("osmGpxUploadStatus") && item("osmGpxUploadStatus")->isVisible());
    QCOMPARE(item("osmGpxUploadStatus")->property("text").toString(),
             QStringLiteral("1 of 2 tracks uploaded to OpenStreetMap."));
    auto *status = QAccessible::queryAccessibleInterface(item("osmGpxUploadStatus"));
    QVERIFY(status);
    QCOMPARE(status->role(), QAccessible::StaticText);
    QCOMPARE(status->text(QAccessible::Name), upload.status());
    auto *failures = item("osmGpxUploadFailures");
    QTRY_VERIFY(failures && failures->isVisible());
    auto *accessibleFailures = QAccessible::queryAccessibleInterface(failures);
    QVERIFY(accessibleFailures);
    QCOMPARE(accessibleFailures->role(), QAccessible::AlertMessage);
    QVERIFY(!upload.failures().isEmpty());
    QCOMPARE(accessibleFailures->text(QAccessible::Name), upload.failures().join("\n"));
}

#endif

void OsmEditingTest::uploadsOsmGpxTraces()
{
#ifndef OSMLIN_OSM_OAUTH
    QSKIP("Qt NetworkAuth 6.9 or later is unavailable.");
#else
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    importUploadPair(tracks, directory, QStringLiteral("Hill.gpx"));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tracks.setActivity("River.gpx", "car"));
    QVERIFY(tracks.setActivity("Hill.gpx", "hiking"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    PoiServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    auto account = server.makeAccount();
    const auto endpoint = server.url(QStringLiteral("/api/0.6/gpx/create"));
    OsmGpxUpload upload(tracks, account, settings, endpoint);
    const QStringList files{"River.gpx", "Hill.gpx", "Missing.gpx", "River.gpx"};
    checkPartialTraceUpload(server, account, upload, tracks, files);
    if (QTest::currentTestFailed())
        return;
    checkSavedTraceRetries(server, account, tracks, settings, endpoint);
#endif
}

void OsmEditingTest::uploadsOsmGpxWithTouch()
{
#ifndef OSMLIN_OSM_OAUTH
    QSKIP("Qt NetworkAuth 6.9 or later is unavailable.");
#else
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    importUploadPair(tracks, directory, QStringLiteral("Coast.gpx"));
    if (QTest::currentTestFailed())
        return;
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    PoiServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.traceStatuses = {"422 Unprocessable Entity", "200 OK"};
    auto account = server.makeAccount();
    server.signIn(account);
    OsmGpxUpload upload(tracks, account, settings, server.url(QStringLiteral("/api/0.6/gpx/create")));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                           {"tracks", QVariant::fromValue(&tracks)},
                                           {"osmGpxUpload", QVariant::fromValue(&upload)}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), name);
        QVERIFY(!window->grabWindow().isNull());
        const auto position = sceneCenter(item(name));
        QVERIFY2(window->contentItem()->contains(position), name);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *select = window->findChild<QObject *>(QStringLiteral("selectTracksAction"));
    QVERIFY(select && QMetaObject::invokeMethod(select, "trigger"));
    tap("selectAllTracks");
    tap("selectedTracksOptions");
    tap("uploadSelectedTracksToOsm");
    QTRY_VERIFY(item("osmGpxUploadDescription") && item("osmGpxUploadDescription")->isVisible());
    QVERIFY(server.requests.isEmpty());
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-upload-osm-gpx.png"));
    tap("confirmOsmGpxUpload");
    checkUploadFeedback(server, upload, item);
#endif
}
