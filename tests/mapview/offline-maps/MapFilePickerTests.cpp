#include <OsmAndCore/QtExtensions.h>

#include "OfflineMapsTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QQmlApplicationEngine>
#include <QTemporaryDir>

#include <algorithm>

void OfflineMapsTest::opensSelectedAndInstalledMapsFromPicker()
{
    using namespace MapViewTestSupport;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile sourceMap(testMap().toLocalFile());
    QVERIFY(sourceMap.open(QIODevice::ReadOnly));
    const auto mapBytes = sourceMap.readAll();
    sourceMap.close();
    const auto installedPath = directory.filePath(QStringLiteral("Installed.obf"));
    QVERIFY(MapDownloadFixtures::writeFile(installedPath, mapBytes));

    MapDownloads downloads(directory.path());
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *action = window->findChild<QObject *>(QStringLiteral("openMapsAction"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("mapFileDialog"));
    auto *picker = window->findChild<QObject *>(QStringLiteral("mapFilePicker"));
    QVERIFY(action);
    QVERIFY(dialog);
    QVERIFY(picker);
    QCOMPARE(dialog->parent(), picker);
    auto *drawer = window->property("globalDrawer").value<QObject *>();
    QVERIFY(drawer);
    const auto compactActions = drawer->property("compactActions").toList();
    QVERIFY(std::any_of(compactActions.cbegin(), compactActions.cend(), [action](const QVariant &item) {
        return item.value<QObject *>() == action;
    }));
    QCOMPARE(action->property("text").toString(), QStringLiteral("Open maps…"));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    const auto selectedAPath = directory.filePath(QStringLiteral("Selected-a.obf"));
    const auto selectedBPath = directory.filePath(QStringLiteral("Selected-b.obf"));
    QVERIFY(MapDownloadFixtures::writeFile(selectedAPath, mapBytes));
    QVERIFY(MapDownloadFixtures::writeFile(selectedBPath, mapBytes));
    const QList<QUrl> selected{
        QUrl::fromLocalFile(selectedAPath),
        QUrl::fromLocalFile(selectedBPath),
    };
    // Qt's FileDialog.selectedFiles is read-only, so exercise the acceptance handler
    // with fixture URLs rather than pretending to select files in the native dialog.
    QMetaObject::invokeMethod(picker, "acceptSelectedMaps", Q_ARG(QVariant, QVariant::fromValue(selected)));
    const QList<QUrl> expected{selected[0], selected[1], QUrl::fromLocalFile(installedPath)};
    QTRY_COMPARE(map->openedMaps(), expected);

    QVERIFY(dialog->parent()->setProperty("downloads", QVariant{}));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    const auto selectedCPath = directory.filePath(QStringLiteral("Selected-c.obf"));
    QVERIFY(MapDownloadFixtures::writeFile(selectedCPath, mapBytes));
    const QList<QUrl> withoutDownloads{QUrl::fromLocalFile(selectedCPath)};
    QMetaObject::invokeMethod(picker, "acceptSelectedMaps",
                              Q_ARG(QVariant, QVariant::fromValue(withoutDownloads)));
    QTRY_COMPARE(map->openedMaps(), withoutDownloads);
}
