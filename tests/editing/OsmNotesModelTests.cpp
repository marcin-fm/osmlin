#include "editing/OsmAccount.h"
#include "editing/OsmNotes.h"
#include "editing/NotesServer.h"

#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

using namespace OsmNotesTestSupport;

class OsmNotesModelTest : public QObject
{
    Q_OBJECT

private slots:
    void storesOsmNoteDrafts();
    void cancelsNearbyOsmNotesWhenViewportBecomesInvalid();
    void loadsNearbyOsmNotes();
    void publishesOsmNoteDrafts();
};

void OsmNotesModelTest::storesOsmNoteDrafts()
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
    QCOMPARE(restored.details(QStringLiteral("-2")).value(QStringLiteral("text")).toString(), QStringLiteral("Ramp"));
    QCOMPARE(OsmNotes(path, settings).drafts().size(), 2);

    const QByteArray broken = "{\"items\":[{\"id\":\"-2\",\"action\":\"DELETE\"}]}";
    QFile fixture(path);
    QVERIFY(fixture.open(QIODevice::WriteOnly));
    QCOMPARE(fixture.write(broken), broken.size());
    fixture.close();
    QVERIFY(!restored.removeDraft(QStringLiteral("-2")));
    QVERIFY(restored.details(QStringLiteral("-2")).isEmpty());
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    QCOMPARE(fixture.readAll(), broken);
    fixture.close();

    OsmNotes damaged(path, settings);
    QVERIFY(!damaged.error().isEmpty());
    QVERIFY(!damaged.saveDraft({}, location, QStringLiteral("CREATE"), QStringLiteral("Do not overwrite")));
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    QCOMPARE(fixture.readAll(), broken);
}

void OsmNotesModelTest::cancelsNearbyOsmNotesWhenViewportBecomesInvalid()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    NotesServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.holdGetResponses = true;
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    OsmNotes notes(directory.filePath(QStringLiteral("notes.json")), settings, server.endpoint());
    notes.setProfile(QStringLiteral("pedestrian"));
    notes.setNearbyEnabled(true);
    const QGeoRectangle viewport({56.97, 24.10}, {56.90, 24.21});
    notes.setViewport(viewport, 16);

    QTRY_COMPARE(server.boxes.size(), 1);
    QVERIFY(!server.heldGetDisconnected);
    QVERIFY(notes.loading());
    notes.setViewport(viewport, OsmNotes::MinimumNearbyZoom - 1);
    QVERIFY(!notes.loading());
    QTRY_VERIFY(server.heldGetDisconnected);
    QVERIFY(notes.pins().isEmpty());

    server.holdGetResponses = false;
    notes.setViewport(viewport, 16);
    QVERIFY(notes.loading());
    QTRY_VERIFY(!notes.loading());
    QCOMPARE(server.boxes.size(), 2);
    QCOMPARE(server.boxes.last(), server.boxes.first());
    QCOMPARE(notes.pins().size(), 1);
    QCOMPARE(notes.pins().first().id, QStringLiteral("41"));
}

void OsmNotesModelTest::loadsNearbyOsmNotes()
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

void OsmNotesModelTest::publishesOsmNoteDrafts()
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

QTEST_GUILESS_MAIN(OsmNotesModelTest)

#include "OsmNotesModelTests.moc"
