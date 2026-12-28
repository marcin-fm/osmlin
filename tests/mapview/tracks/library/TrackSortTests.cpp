#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "places/Favorites.h"
#include "tracks/TrackList.h"
#include "tracks/Tracks.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

using namespace MapViewTestSupport;

static void writeDatedTracks(const QTemporaryDir &directory)
{
    const auto writeTrack = [&](const QString &name, double longitude, double length,
                                const QString &created, const QString &end, int modifiedDay) {
        QFile file(directory.filePath(name + QStringLiteral(".gpx")));
        if (!file.open(QIODevice::ReadWrite)) return false;
        const auto gpx = QStringLiteral(
            "<gpx version=\"1.1\"><metadata><time>%1</time></metadata><trk><trkseg>"
            "<trkpt lat=\"56\" lon=\"%2\"><time>2020-01-01T00:00:00Z</time></trkpt>"
            "<trkpt lat=\"56\" lon=\"%3\"><time>2020-01-01T%4Z</time></trkpt>"
            "</trkseg></trk></gpx>")
            .arg(created).arg(longitude).arg(longitude + length).arg(end).toUtf8();
        if (file.write(gpx) != gpx.size()) return false;
        if (!file.flush()) return false;
        return file.setFileTime(QDateTime(QDate(2025, 1, modifiedDay), QTime(0, 0), QTimeZone::UTC),
                                QFileDevice::FileModificationTime);
    };
    QVERIFY(writeTrack("Zulu", 24, .02, "2024-01-01T00:00:00Z", "00:00:30", 3));
    QVERIFY(writeTrack("Alpha", 25, .01, "2024-01-02T00:00:00Z", "00:01:00", 2));
    QVERIFY(writeTrack("Beta", 26, .03, {}, "00:00:10", 1));
    QVERIFY(writeTrack("Gamma", 26.75, .015, "2024-01-02T00:00:00Z", "00:00:20", 2));
}

static QStringList visibleTrackNames(TrackList &view)
{
    QStringList result;
    const auto role = view.roleNames().key("name");
    for (int i = 0; i < view.rowCount(); ++i)
        result.append(view.data(view.index(i, 0), role).toString());
    return result;
}

void MapViewTest::sortsSavedTracks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    writeDatedTracks(directory);
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(directory.path());
    TrackList view;
    view.setTracks(&tracks);
    QAbstractItemModelTester tester(&view, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QCOMPARE(tracks.sortMode(), Tracks::LastModified);
    QCOMPARE(visibleTrackNames(view), (QStringList{"Zulu", "Alpha", "Gamma", "Beta"}));
    const QList<QPair<Tracks::SortMode, QStringList>> sorts{
        {Tracks::NameAscending, {"Alpha", "Beta", "Gamma", "Zulu"}},
        {Tracks::NameDescending, {"Zulu", "Gamma", "Beta", "Alpha"}},
        {Tracks::DateAscending, {"Alpha", "Gamma", "Zulu", "Beta"}},
        {Tracks::DateDescending, {"Beta", "Zulu", "Alpha", "Gamma"}},
        {Tracks::DistanceAscending, {"Alpha", "Gamma", "Zulu", "Beta"}},
        {Tracks::DistanceDescending, {"Beta", "Zulu", "Gamma", "Alpha"}},
        {Tracks::DurationAscending, {"Beta", "Gamma", "Zulu", "Alpha"}},
        {Tracks::DurationDescending, {"Alpha", "Zulu", "Gamma", "Beta"}},
    };
    for (const auto &[mode, expected] : sorts) {
        QVERIFY(tracks.setSortMode(mode));
        QCOMPARE(visibleTrackNames(view), expected);
    }
    view.setReference({56, 24});
    QVERIFY(tracks.setSortMode(Tracks::Nearest));
    QCOMPARE(visibleTrackNames(view), (QStringList{"Zulu", "Alpha", "Beta", "Gamma"}));
    view.setReference({56, 26});
    QCOMPARE(visibleTrackNames(view), (QStringList{"Beta", "Gamma", "Alpha", "Zulu"}));
    view.setReference({});
    QVERIFY(tracks.setSortMode(Tracks::NearestToMapCenter));
    QCOMPARE(visibleTrackNames(view), (QStringList{"Alpha", "Beta", "Gamma", "Zulu"}));

    QVERIFY(tracks.setSortMode(Tracks::NameAscending));
    QCOMPARE(visibleTrackNames(view), (QStringList{"Alpha", "Beta", "Gamma", "Zulu"}));
    const int row = tracks.rowForFile(QStringLiteral("Zulu.gpx"));
    QCOMPARE(tracks.renameTrack(row, QStringLiteral("Aardvark")), QStringLiteral("Aardvark"));
    QCOMPARE(visibleTrackNames(view), (QStringList{"Aardvark", "Alpha", "Beta", "Gamma"}));
    QCOMPARE(tracks.rowForFile(QStringLiteral("Aardvark.gpx")), row);
    QVERIFY(tracks.removeTrack(row));
    QCOMPARE(visibleTrackNames(view), (QStringList{"Alpha", "Beta", "Gamma"}));
    Tracks reopened(directory.path());
    QCOMPARE(reopened.sortMode(), Tracks::NameAscending);

    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("selection.ini"))));
    QVERIFY(QDir().mkdir(directory.filePath(QStringLiteral("selection.ini"))));
    QVERIFY(!tracks.setSortMode(Tracks::NameDescending));
    QVERIFY(!tracks.error().isEmpty());
    QCOMPARE(tracks.sortMode(), Tracks::NameAscending);
    QCOMPARE(visibleTrackNames(view), (QStringList{"Alpha", "Beta", "Gamma"}));
}

void MapViewTest::rejectsInvalidSavedTrackSortModes()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    const QVariantMap validModes{{QStringLiteral("Trips"), QStringLiteral("NameDescending")},
                                 {QStringLiteral("Trips/Spring"), QStringLiteral("DurationDescending")}};
    settings.setValue(QStringLiteral("sortMode"), QStringLiteral("NameDescending"));
    settings.setValue(QStringLiteral("folderSortModes"), validModes);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);

    Tracks valid(directory.path());
    QCOMPARE(valid.sortMode(), Tracks::NameDescending);
    QCOMPARE(valid.folderSortMode(QStringLiteral("Trips")), Tracks::NameDescending);
    QCOMPARE(valid.folderSortMode(QStringLiteral("Trips/Spring")), Tracks::DurationDescending);

    for (const auto &saved : {QStringLiteral("UnknownMode"), QStringLiteral("ValueDescending")}) {
        settings.setValue(QStringLiteral("sortMode"), saved);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
        Tracks reopened(directory.path());
        QCOMPARE(reopened.sortMode(), Tracks::LastModified);
    }

    for (const auto &folder : {QStringLiteral("Trips"), QStringLiteral("Trips/Spring")}) {
        const auto neighbor = folder == QStringLiteral("Trips")
            ? QStringLiteral("Trips/Spring") : QStringLiteral("Trips");
        const auto neighborMode = folder == QStringLiteral("Trips")
            ? Tracks::DurationDescending : Tracks::NameDescending;
        for (const auto &saved : {QStringLiteral("UnknownMode"), QStringLiteral("ValueDescending")}) {
            auto modes = validModes;
            modes.insert(folder, saved);
            settings.setValue(QStringLiteral("folderSortModes"), modes);
            settings.sync();
            QCOMPARE(settings.status(), QSettings::NoError);
            Tracks reopened(directory.path());
            QCOMPARE(reopened.folderSortMode(folder), Tracks::NameAscending);
            QCOMPARE(reopened.folderSortMode(neighbor), neighborMode);
        }
    }
}

void MapViewTest::rejectsInvalidSavedSmartFolderSortModes()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    QVERIFY(tracks.smartFolders()->save({}, QStringLiteral("Outdoors"), {}));

    TrackList list;
    list.setTracks(&tracks);
    list.setSmartFolder(QStringLiteral("Outdoors"));
    list.setOrganization({{QStringLiteral("type"), QStringLiteral("YEAR_OF_CREATION")}});
    QVERIFY(list.setSortMode(Tracks::ValueDescending));

    const auto path = directory.filePath(QStringLiteral("smart-folders.json"));
    QFile input(path);
    QVERIFY(input.open(QIODevice::ReadOnly));
    auto folders = QJsonDocument::fromJson(input.readAll()).object();
    input.close();
    auto folder = folders.value(QStringLiteral("Outdoors")).toObject();
    auto modes = folder.value(QStringLiteral("sortModes")).toObject();
    QCOMPARE(modes.value(QStringLiteral("OrganizedByValue")).toString(),
             QStringLiteral("ValueDescending"));

    for (const auto &saved : {QStringLiteral("UnknownMode"), QStringLiteral("NameDescending")}) {
        modes.insert(QStringLiteral("OrganizedByValue"), saved);
        folder.insert(QStringLiteral("sortModes"), modes);
        folders.insert(QStringLiteral("Outdoors"), folder);
        QVERIFY(MapDownloadFixtures::writeFile(path, QJsonDocument(folders).toJson()));

        Tracks reopened(directory.path());
        QVERIFY(reopened.smartFolders()->names().contains(QStringLiteral("Outdoors")));
        TrackList result;
        result.setTracks(&reopened);
        result.setSmartFolder(QStringLiteral("Outdoors"));
        result.setOrganization({{QStringLiteral("type"), QStringLiteral("YEAR_OF_CREATION")}});
        const auto options = result.sortOptions();
        QCOMPARE(options.size(), 2);
        QCOMPARE(options.first().toMap().value(QStringLiteral("mode")).toInt(), int(Tracks::ValueDescending));
        QCOMPARE(options.last().toMap().value(QStringLiteral("mode")).toInt(), int(Tracks::ValueAscending));
        QCOMPARE(result.sortMode(), Tracks::ValueAscending);
    }
}

namespace {
QObject *sortTracksAction(QQuickWindow *window)
{
    return window->findChild<QObject *>(QStringLiteral("sortTracksAction"));
}

QObject *trackSortDialog(QQuickWindow *window)
{
    return window->findChild<QObject *>(QStringLiteral("trackSortDialog"));
}

QObject *openSortDialog(QQuickWindow *window)
{
    auto *action = sortTracksAction(window);
    if (!action || !QMetaObject::invokeMethod(action, "trigger")) return nullptr;
    auto *dialog = trackSortDialog(window);
    if (!dialog) return nullptr;
    if (!QTest::qWaitFor([&] { return dialog->property("opened").toBool(); }, 5000)) {
        QTest::qFail("Sort dialog did not open", __FILE__, __LINE__);
        return nullptr;
    }
    return dialog;
}

void checkSortKeyboardAndDismissal(QQuickWindow *window, Tracks &tracks)
{
    auto *sortActionObject = sortTracksAction(window);
    QVERIFY(sortActionObject);
    QQuickItem *sortButton = nullptr;
    for (auto *control : window->findChildren<QQuickItem *>()) {
        if (control->isVisible() && control->property("action").value<QObject *>() == sortActionObject) {
            sortButton = control;
            break;
        }
    }
    QVERIFY(sortButton);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(sortButton));
    auto *keyboardDialog = trackSortDialog(window);
    QVERIFY(keyboardDialog);
    QTRY_VERIFY(keyboardDialog->property("opened").toBool());
    auto *keyboardOption = sceneItem(window->contentItem(), QStringLiteral("trackSortOption1"));
    QVERIFY(keyboardOption);
    for (int i = 0; i < 24 && window->activeFocusItem() != keyboardOption; ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY2(window->activeFocusItem() == keyboardOption, "Sort option is not keyboard reachable");
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!keyboardDialog->property("visible").toBool());
    QCOMPARE(tracks.sortMode(), Tracks::NearestToMapCenter);
    QTRY_COMPARE(window->activeFocusItem(), sortButton);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(keyboardDialog->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!keyboardDialog->property("visible").toBool());
    QTRY_COMPARE(window->activeFocusItem(), sortButton);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(sortButton));
    QTRY_VERIFY(keyboardDialog->property("opened").toBool());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QTRY_VERIFY(!keyboardDialog->property("visible").toBool());
    QTRY_COMPARE(window->activeFocusItem(), sortButton);
}
}

void MapViewTest::sortsSavedTracksWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("tracks"));
    QVERIFY(QDir().mkdir(path));
    const auto writeTrack = [&](const QString &name, double longitude) {
        QFile file(QDir(path).filePath(name + QStringLiteral(".gpx")));
        if (!file.open(QIODevice::WriteOnly)) return false;
        const auto gpx = QStringLiteral("<gpx version=\"1.1\"><trk><trkseg>"
                                        "<trkpt lat=\"56.926\" lon=\"%1\"/>"
                                        "<trkpt lat=\"56.927\" lon=\"%1\"/>"
                                        "</trkseg></trk></gpx>").arg(longitude).toUtf8();
        return file.write(gpx) == gpx.size();
    };
    const QPointF riga(24.1595, 56.926);
    QVERIFY(writeTrack("Near map", riga.x()));
    QVERIFY(writeTrack("Near fix", 25));
    Tracks tracks(path);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 1200}, {QStringLiteral("height"), 900},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                           {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                           {QStringLiteral("location"), QVariant::fromValue(&location)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, riga, 16);
    QTRY_COMPARE(map->zoom(), 16);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        if (!control || !control->isVisible()) return false;
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        return true;
    };
    const auto first = [&]() -> QQuickItem * {
        QQuickItem *entry = nullptr;
        if (auto *list = item("trackFiles"))
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, 0));
        return entry;
    };
    const auto firstName = [&] {
        return first() ? first()->property("name").toString() : QString();
    };
    const auto sort = [&](const char *option) {
        auto *dialog = openSortDialog(window);
        if (!dialog)
            return false;
        if (dialog->property("compact").toBool()) {
            auto *overlay = dialog->property("parent").value<QQuickItem *>();
            if (!overlay) {
                QTest::qFail("Compact sort dialog has no overlay parent", __FILE__, __LINE__);
                return false;
            }
            if (dialog->property("width").toReal() != overlay->width()) {
                QTest::qFail("Compact sort dialog width does not match overlay", __FILE__, __LINE__);
                return false;
            }
            if (qAbs(dialog->property("y").toReal() + dialog->property("height").toReal()
                     - overlay->height()) >= 1) {
                QTest::qFail("Compact sort dialog is not aligned to overlay bottom", __FILE__, __LINE__);
                return false;
            }
        }
        saveScreenshot(window, QStringLiteral("phone-track-sort.png"));
        if (!tap(item(option))) return false;
        if (!QTest::qWaitFor([&] { return !dialog->property("visible").toBool(); }, 5000)) {
            QTest::qFail("Sort dialog did not close", __FILE__, __LINE__);
            return false;
        }
        return true;
    };

    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
    waitForLayers(window);
    checkSortKeyboardAndDismissal(window, tracks);
    if (QTest::currentTestFailed())
        return;
    auto *sortDialog = openSortDialog(window);
    QVERIFY(sortDialog);
    const auto originalSort = tracks.sortMode();
    auto *selectedOption = item(qPrintable(QStringLiteral("trackSortOption%1").arg(originalSort)));
    QVERIFY(selectedOption && selectedOption->property("checked").toBool());
    if (sortDialog->property("compact").toBool()) {
        auto *selectedIcon = item(qPrintable(QStringLiteral("trackSortIcon%1").arg(originalSort)));
        QVERIFY(selectedIcon && selectedIcon->isVisible());
        QCOMPARE(selectedIcon->property("color"), sortDialog->property("accent"));
    } else {
        auto *selectedCheck = item(qPrintable(QStringLiteral("trackSortCheck%1").arg(originalSort)));
        QVERIFY(selectedCheck && selectedCheck->isVisible());
    }
    auto *lastModifiedDivider = item("trackSortDivider2");
    QVERIFY(lastModifiedDivider);
    QVERIFY(lastModifiedDivider->isVisible());
    QVERIFY(tap(item("cancelTrackSort")));
    QTRY_VERIFY(!sortDialog->property("visible").toBool());
    QCOMPARE(tracks.sortMode(), originalSort);
    QVERIFY(sort("trackSortOption1"));
    QCOMPARE(tracks.sortMode(), Tracks::NearestToMapCenter);
    QTRY_COMPARE(firstName(), QStringLiteral("Near map"));
    QVERIFY(sort("trackSortOption0"));
    QCOMPARE(tracks.sortMode(), Tracks::Nearest);
    QTRY_COMPARE(source->starts, 1);
    QTRY_COMPARE(firstName(), QStringLiteral("Near map"));
    source->report({25, riga.y()}, 1);
    QTRY_COMPARE(firstName(), QStringLiteral("Near fix"));
    QVERIFY(!location.following());

    QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "closeRequested"));
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("myPlacesAction")), "trigger"));
    QTRY_VERIFY(item("myPlacesTracksTab") && item("myPlacesTracksTab")->isVisible());
    waitForLayers(window);
    QVERIFY(tap(item("myPlacesTracksTab")));
    QTRY_COMPARE(firstName(), QStringLiteral("Near fix"));
    QVERIFY(sort("trackSortOption1"));
    QTRY_COMPARE(firstName(), QStringLiteral("Near map"));
    QVERIFY(tap(sceneItem(first(), QStringLiteral("trackShown"))));
    QTRY_VERIFY(!tracks.isShown(tracks.rowForFile(QStringLiteral("Near map.gpx"))));
    QVERIFY(tracks.isShown(tracks.rowForFile(QStringLiteral("Near fix.gpx"))));
    const auto point = first()->mapToScene({40, first()->height() / 2}).toPoint();
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    QCOMPARE(item("trackOverviewPage")->property("title").toString(), QStringLiteral("Near map"));
}
