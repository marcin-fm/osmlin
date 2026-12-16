#include "mapview/editing/OsmEditingTest.h"

#include "map/MapView.h"
#include "editing/OsmNotes.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "editing/NotesServer.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;
using namespace OsmNotesTestSupport;

namespace {
enum class Cleanup { CloseMap, DetachProvider };

void checkNearbyCleanup(Cleanup cleanup)
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    NotesServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    OsmNotes notes(directory.filePath(QStringLiteral("notes.json")), settings, server.endpoint());
    notes.setProfile(QStringLiteral("default"));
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

    if (cleanup == Cleanup::CloseMap) {
        map->restoreMaps({}, center, 16);
        QTRY_VERIFY(!map->mapAvailable());
    } else {
        server.holdGetResponses = true;
        notes.refresh();
        QTRY_COMPARE(server.boxes.size(), 2);
        QVERIFY(notes.loading());
        QVERIFY(!server.heldGetDisconnected);
        QCOMPARE(notes.details(QStringLiteral("41")), fetched);
        QCOMPARE(map->osmNotes(), &notes);

        QSignalSpy changed(map, &MapView::osmNotesChanged);
        QVERIFY(changed.isValid());
        map->setOsmNotes(&notes);
        QCOMPARE(changed.count(), 0);
        QVERIFY(notes.loading());
        QVERIFY(!server.heldGetDisconnected);

        map->setOsmNotes(nullptr);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(map->osmNotes(), nullptr);
        QTRY_VERIFY(server.heldGetDisconnected);
        QCOMPARE(server.boxes.size(), 2);
        QVERIFY(map->mapAvailable());
    }
    QTRY_VERIFY(!notes.loading());
    QTRY_VERIFY(notes.details(QStringLiteral("41")).isEmpty());
    QVERIFY(notes.nearbyEnabled());
    QCOMPARE(settings.value(QStringLiteral("profiles/default/osmNotes/nearby")).toBool(), true);
    QCOMPARE(notes.draft(QStringLiteral("-2")), draft);
}
} // namespace

void OsmEditingTest::clearsNearbyOsmNotesWhenMapCloses()
{
    checkNearbyCleanup(Cleanup::CloseMap);
}

void OsmEditingTest::clearsNearbyOsmNotesWhenProviderIsDetached()
{
    checkNearbyCleanup(Cleanup::DetachProvider);
}
