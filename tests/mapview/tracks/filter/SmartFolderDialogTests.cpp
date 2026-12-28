#include <OsmAndCore/QtExtensions.h>

#include "mapview/tracks/SmartTrackFolderTest.h"
#include "mapview/TestSupport.h"
#include "fixtures/WaypointGroup.h"
#include "mapview/CheckedTouch.h"
#include "tracks/Tracks.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

static void verifyFilterAccessibility(QQuickWindow *window, QPointingDevice *touch, QObject *dialog)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [window, touch, &item](const char *name) -> bool {
        return CheckedTouch::tapControl(window, touch, item(name));
    };
    auto *folder = item("filterFolder-");
    QTRY_VERIFY(folder && folder->isVisible());
    auto *accessibleFolder = QAccessible::queryAccessibleInterface(folder);
    QVERIFY(accessibleFolder);
    QCOMPARE(accessibleFolder->role(), QAccessible::CheckBox);
    QCOMPARE(accessibleFolder->text(QAccessible::Name), QStringLiteral("Track folder: All folders"));
    QVERIFY(!accessibleFolder->state().checked);
    QVERIFY(tap("filterFolder-"));
    QTRY_VERIFY(accessibleFolder->state().checked);
    QVERIFY(tap("filterFolder-"));
    QTRY_VERIFY(!accessibleFolder->state().checked);
    struct FilterControl { const char *name; const char *label; QAccessible::Role role; };
    const FilterControl controls[] = {
        {"filter-cities-", "Nearest city: Not specified", QAccessible::CheckBox},
        {"filter-colors-", "Color: Not specified", QAccessible::CheckBox},
        {"filter-widths-", "Width: Not specified", QAccessible::CheckBox},
        {"filterTrackFromDate", "From date (YYYY-MM-DD)", QAccessible::EditableText},
        {"filterTrackToDate", "To date (YYYY-MM-DD)", QAccessible::EditableText},
        {"filterTrackMinDistance", "Minimum distance (km)", QAccessible::EditableText},
        {"filterTrackMaxDistance", "Maximum distance (km)", QAccessible::EditableText},
        {"filterTrackMinDuration", "Minimum duration (min)", QAccessible::EditableText},
        {"filterTrackMaxDuration", "Maximum duration (min)", QAccessible::EditableText},
        {"filterTrackMinAltitude", "Lower bound for maximum altitude (m)", QAccessible::EditableText},
        {"filterTrackMaxAltitude", "Upper bound for maximum altitude (m)", QAccessible::EditableText},
        {"filterMinimumMovingTime", "Minimum Time in motion (min)", QAccessible::EditableText},
        {"filterMaximumMovingTime", "Maximum Time in motion (min)", QAccessible::EditableText},
        {"filterMinimumHeartRate", "Minimum Average heart rate (bpm)", QAccessible::EditableText},
        {"filterMaximumHeartRate", "Maximum Average heart rate (bpm)", QAccessible::EditableText},
    };
    for (const auto &[name, expected, role] : controls) {
        auto *control = item(name);
        QVERIFY2(control, name);
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(expected));
        QCOMPARE(accessible->role(), role);
    }
    QTRY_VERIFY(item("filterActivity-") && item("filterActivity-")->isVisible());
    auto *activity = QAccessible::queryAccessibleInterface(item("filterActivity-"));
    QVERIFY(activity);
    QCOMPARE(activity->role(), QAccessible::CheckBox);
    QCOMPARE(activity->text(QAccessible::Name), QStringLiteral("Activity: No activity"));
    QVERIFY(!activity->state().checked);
    QVERIFY(tap("filterActivity-"));
    QTRY_VERIFY(dialog->property("selectedActivities").toStringList().contains(""));
    QTRY_VERIFY(activity->state().checked);
    QVERIFY(tap("filterActivity-"));
    QTRY_VERIFY(!dialog->property("selectedActivities").toStringList().contains(""));
    QTRY_VERIFY(!activity->state().checked);
}

void SmartTrackFolderTest::managesSmartTrackFoldersWithTouch()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto river = directory.filePath(QStringLiteral("River.gpx"));
    const auto coast = directory.filePath(QStringLiteral("Coast.gpx"));
    QVERIFY(writeFile(river, waypointGroupGpx));
    QVERIFY(writeFile(coast, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(river)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(coast)));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 480}, {QStringLiteral("height"), 853},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window)
        window->showFullScreen();
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) -> bool {
        return CheckedTouch::tapControl(window, touch, item(name));
    };
    QTRY_VERIFY(item("filterTracks") && item("filterTracks")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(tap("filterTracks"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("trackFilterDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    verifyFilterAccessibility(window, touch, dialog);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tap("filterTrackName"));
    QVERIFY(item("filterTrackName")->setProperty("text", QStringLiteral("river")));
    QVERIFY(item("filterTrackMinDistance")->setProperty("text", QStringLiteral("-1")));
    QVERIFY(tap("applyTrackFilters"));
    QTRY_VERIFY(!dialog->property("error").toString().isEmpty());
    auto *error = item("trackFilterError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), dialog->property("error").toString());
    QVERIFY(item("filterTrackMinDistance")->setProperty("text", QString()));
    saveScreenshot(window, QStringLiteral("phone-track-filters.png"));
    QVERIFY(tap("applyTrackFilters"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 1);
    QVERIFY(tap("filterTracks"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(item("filterTrackName")->property("text").toString(), QStringLiteral("river"));
    QVERIFY(tap("smartTrackFolderName"));
    QVERIFY(item("smartTrackFolderName")->setProperty("text", QStringLiteral("River walks")));
    QVERIFY(tap("saveSmartTrackFolder"));
    QTRY_COMPARE(tracks.smartFolders()->names(), QStringList{"River walks"});
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QSignalSpy backClicked(item("closeTrackResults"), SIGNAL(clicked()));
    QVERIFY(backClicked.isValid());
    QVERIFY(tap("closeTrackResults"));
    QCOMPARE(backClicked.count(), 1);
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 2);
    QTRY_VERIFY(item("smartTrackFolder-River walks") && item("smartTrackFolder-River walks")->isVisible());
    QVERIFY(tap("smartTrackFolder-River walks"));
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 1);
    QVERIFY(layersReady(window));
    saveScreenshot(window, QStringLiteral("phone-smart-track-results.png"));
    QTest::qWait(300);
    QVERIFY(tap("filterTracks"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(item("filterTrackName")->property("text").toString(), QStringLiteral("river"));
    QVERIFY(item("filterTrackName")->setProperty("text", QStringLiteral("coast")));
    QVERIFY(tap("saveSmartTrackFolder"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QCOMPARE(tracks.smartFolders()->criteria("River walks").value("name").toString(), QStringLiteral("coast"));
    {
        Tracks reopened(directory.filePath(QStringLiteral("tracks")));
        QCOMPARE(reopened.smartFolders()->criteria("River walks").value("name").toString(), QStringLiteral("coast"));
    }
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 1);
    saveScreenshot(window, QStringLiteral("phone-smart-track-folder.png"));
    QVERIFY(tap("deleteSmartTrackFolder"));
    QTRY_VERIFY(item("confirmDeleteSmartTrackFolder") && item("confirmDeleteSmartTrackFolder")->isVisible());
    const auto store = directory.filePath(QStringLiteral("tracks/smart-folders.json"));
    const auto parkedStore = directory.filePath(QStringLiteral("tracks/smart-folders.json.parked"));
    QVERIFY(QFile::rename(store, parkedStore));
    QVERIFY(QDir().mkdir(store));
    QVERIFY(tap("confirmDeleteSmartTrackFolder"));
    auto *deleteError = item("deleteSmartTrackFolderError");
    QTRY_VERIFY(deleteError && deleteError->isVisible());
    auto *accessibleDeleteError = QAccessible::queryAccessibleInterface(deleteError);
    QVERIFY(accessibleDeleteError);
    QCOMPARE(accessibleDeleteError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleDeleteError->text(QAccessible::Name), tracks.smartFolders()->error());
    QCOMPARE(tracks.smartFolders()->names(), QStringList{"River walks"});
    QCOMPARE(tracks.rowCount(), 2);
    QVERIFY(QDir().rmdir(store));
    QVERIFY(QFile::rename(parkedStore, store));
    QVERIFY(tap("confirmDeleteSmartTrackFolder"));
    QTRY_VERIFY(tracks.smartFolders()->names().isEmpty());
    QCOMPARE(tracks.rowCount(), 2);
}
