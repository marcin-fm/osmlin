#include <OsmAndCore/QtExtensions.h>

#include "SmartTrackBrowsingTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "tracks/TrackList.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void SmartTrackBrowsingTest::backsOutOfSmartFolderBrowsing()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    const auto source = directory.filePath("River.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, R"(<gpx><metadata>
        <time>2024-06-01T12:00:00Z</time></metadata>
        <wpt lat="56" lon="24"><name>River</name></wpt></gpx>)"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.smartFolders()->save({}, "Outdoors", {}));
    QVERIFY(tracks.smartFolders()->setOrganization("Outdoors", "YEAR_OF_CREATION", 0));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 1200},
        {QStringLiteral("height"), 900}, {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
        MainWindowReady::Exposed);
    QVERIFY(window);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("tracksAction"), "trigger"));
    QVERIFY(layersReady(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    QTRY_VERIFY(item("smartTrackFolder-Outdoors"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("smartTrackFolder-Outdoors")));
    QTRY_VERIFY(item("organizedTrackGroup-2024-01-01"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("organizedTrackGroup-2024-01-01")));
    auto *page = item("tracksPage");
    QVERIFY(page);
    QTRY_VERIFY(!page->property("organizedGroup").isNull());
    auto *select = window->findChild<QObject *>("selectTracksAction");
    auto *back = window->findChild<QObject *>("backFromTracksAction");
    QVERIFY(select && back && QMetaObject::invokeMethod(select, "trigger"));
    QTRY_VERIFY(page->property("selecting").toBool());
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(!page->property("selecting").toBool());
    QVERIFY(!page->property("organizedGroup").isNull());
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(page->property("organizedGroup").isNull());
    QVERIFY(page->property("filtering").toBool());
    QVERIFY(tracks.smartFolders()->remove("Outdoors"));
    QTRY_VERIFY(!page->property("supportedSmartFolder").toBool());
    QCOMPARE(page->property("smartFolder").toString(), QStringLiteral("Outdoors"));
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(!page->property("filtering").toBool());
    QVERIFY(page->property("supportedSmartFolder").toBool());
    QVERIFY(page->property("smartFolder").toString().isEmpty());
}
