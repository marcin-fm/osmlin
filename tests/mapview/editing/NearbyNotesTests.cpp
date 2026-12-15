#include "mapview/editing/OsmEditingTest.h"

#include "map/MapView.h"
#include "editing/OsmNotes.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/editing/NotesServer.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;
using namespace OsmNotesTestSupport;

void OsmEditingTest::cancelsNearbyOsmNotesWhenViewportBecomesInvalid()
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

void OsmEditingTest::clearsNearbyOsmNotesWhenMapCloses()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    NotesServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    OsmNotes notes(directory.filePath(QStringLiteral("notes.json")), settings, server.endpoint());
    notes.setNearbyEnabled(true);

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("osmNotes"), QVariant::fromValue(&notes)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);

    const QPointF center(24.159547, 56.92607);
    const auto fixture = testMap();
    map->restoreMaps({fixture}, center, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(!notes.details(QStringLiteral("41")).isEmpty());
    QTRY_VERIFY(!notes.loading());
    QCOMPARE(server.boxes.size(), 1);
    QVERIFY(notes.nearbyEnabled());
    QVERIFY(notes.draft(QStringLiteral("41")).isEmpty());
    const auto fetched = notes.details(QStringLiteral("41"));
    QCOMPARE(fetched.value(QStringLiteral("id")).toString(), QStringLiteral("41"));
    QCOMPARE(fetched.value(QStringLiteral("title")).toString(), QStringLiteral("Missing entrance & ramp"));

    QVERIFY(notes.saveDraft({}, center, QStringLiteral("CREATE"), QStringLiteral("Local crossing draft")));
    const auto draft = notes.draft(QStringLiteral("-2"));
    QCOMPARE(draft.value(QStringLiteral("id")).toString(), QStringLiteral("-2"));
    QCOMPARE(draft.value(QStringLiteral("action")).toString(), QStringLiteral("CREATE"));
    QCOMPARE(draft.value(QStringLiteral("text")).toString(), QStringLiteral("Local crossing draft"));

    map->restoreMaps({}, center, 16);
    QTRY_VERIFY(!map->mapAvailable());
    QTRY_VERIFY(!notes.loading());
    QVERIFY(notes.nearbyEnabled());
    QTRY_VERIFY(notes.details(QStringLiteral("41")).isEmpty());
    QCOMPARE(notes.draft(QStringLiteral("-2")), draft);
}
