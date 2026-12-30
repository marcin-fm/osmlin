#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "TrackFilterTestFixture.h"

#include <QAccessible>
#include <QFile>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

namespace {
bool filterFitsWindow(QQuickWindow *window, QQuickItem *scroll, QQuickItem *footer)
{
    const auto *panel = scroll->parentItem();
    const QRectF viewport(QPointF(), window->size());
    const auto bounds = panel->mapRectToScene(panel->boundingRect());
    const auto body = scroll->mapRectToScene(scroll->boundingRect());
    const auto actions = footer->mapRectToScene(footer->boundingRect());
    return viewport.adjusted(1, 1, -1, -1).contains(bounds)
        && qAbs(bounds.center().x() - viewport.center().x()) <= 1
        && bounds.adjusted(8, 0, -8, 0).contains(body)
        && bounds.contains(actions) && actions.top() >= body.bottom();
}

template<typename Item, typename Tap>
void verifyFilterRanges(QQuickWindow *window, QObject *dialog, QQuickItem *flick,
                        const Item &item, const Tap &tap)
{
    using namespace MapViewTestSupport;
    using namespace TrackFilterTestSupport;
    const auto filterToggleLayoutIsReady = [window, flick](QQuickItem *toggle, QQuickItem *description,
                                                           bool expanded) {
        if (!toggle || !description || !toggle->isVisible() || !toggle->isEnabled())
            return false;
        auto *row = toggle->parentItem();
        if (!row || toggle->width() <= 0 || toggle->height() <= 0 || row->width() <= 0)
            return false;
        if (qAbs(toggle->width() - row->width()) >= 1.0 || description->isVisible() != expanded)
            return false;
        if (expanded ? row->height() <= toggle->height() : qAbs(row->height() - toggle->height()) >= 1.0)
            return false;
        const auto center = sceneCenter(toggle);
        return flick->boundingRect().contains(flick->mapFromScene(center))
            && QRect(QPoint(), window->size()).contains(center);
    };
    for (const auto *key : {"speed", "altitude"}) {
        const QByteArray toggleName = QByteArray("gpsFilterEnable-") + key;
        const QByteArray descriptionName = QByteArray("gpsFilterDescription-") + key;
        QPointer<QQuickItem> toggle = item(toggleName.constData());
        QPointer<QQuickItem> description = item(descriptionName.constData());
        QTRY_VERIFY_WITH_TIMEOUT(filterToggleLayoutIsReady(toggle, description, false), 5000);
        tap(sceneCenter(toggle));
        QTRY_VERIFY(toggle && toggle->property("checked").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(filterToggleLayoutIsReady(toggle, description, true), 5000);
        QVERIFY(description->property("text").toString().contains(QStringLiteral("selected range")));
        QVERIFY(!window->grabWindow().isNull());
        QTRY_VERIFY_WITH_TIMEOUT(filterToggleLayoutIsReady(toggle, description, true), 5000);
        tap(sceneCenter(toggle));
        QTRY_VERIFY(toggle && !toggle->property("checked").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(filterToggleLayoutIsReady(toggle, description, false), 5000);
    }
    QPointer<QQuickItem> hdopToggle = item("gpsFilterEnable-hdop");
    QPointer<QQuickItem> hdopDescription = item("gpsFilterDescription-hdop");
    QTRY_VERIFY_WITH_TIMEOUT(filterToggleLayoutIsReady(hdopToggle, hdopDescription, false), 5000);
    tap(sceneCenter(hdopToggle));
    QTRY_VERIFY(hdopToggle && hdopToggle->property("checked").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(filterToggleLayoutIsReady(hdopToggle, hdopDescription, true), 5000);
    QTRY_VERIFY(item("gpsFilterAvailableRange-hdop") && item("gpsFilterAvailableRange-hdop")->isVisible());
    auto *availableRange = item("gpsFilterAvailableRange-hdop");
    QCOMPARE(availableRange->property("text").toString(),
             QStringLiteral("Available range: 1.00 to 9.00"));
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-guidance.png"));
    auto *hdopMaximum = item("gpsFilterMaximum-hdop");
    QVERIFY(hdopMaximum && hdopMaximum->setProperty("text", QStringLiteral("0.1")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "refresh"));
    auto *summary = item("gpsFilterSummary");
    QVERIFY(summary && summary->isVisible());
    QTRY_COMPARE(summary->property("text").toString(), QStringLiteral("0 of 6 track points kept"));
    auto *emptyCopyName = item("gpsFilterCopyName");
    QVERIFY(emptyCopyName);
    QCOMPARE(emptyCopyName->property("validationError").toString(), QString());
    auto *emptySave = item("saveFilteredTrack");
    QVERIFY(emptySave && !emptySave->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(filterToggleLayoutIsReady(hdopToggle, hdopDescription, true), 5000);
    tap(sceneCenter(hdopToggle));
    QTRY_VERIFY(hdopToggle && !hdopToggle->property("checked").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(filterToggleLayoutIsReady(hdopToggle, hdopDescription, false), 5000);
}
}

void MapViewTest::filtersTrackWithTouch()
{
    using namespace MapViewTestSupport;
    using namespace TrackFilterTestSupport;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(directory, tracks));
    QVERIFY(tracks.createFolder({}, QStringLiteral("Trips")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 640},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QVERIFY(!tracks.importGpx(QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.gpx")))));
    auto *error = item("tracksError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), tracks.error());
    const auto tap = [&](const QPoint &position) {
        QVERIFY(QRect(QPoint(), window->size()).contains(position));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("openTrackGpsFilter") && item("openTrackGpsFilter")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(item("openTrackGpsFilter")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("trackGpsFilterDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *slider = item("gpsFilterSmoothing");
    QVERIFY(slider && slider->isVisible());
    auto *smoothingDescription = item("gpsFilterSmoothingDescription");
    QVERIFY(smoothingDescription && smoothingDescription->isVisible());
    QVERIFY(smoothingDescription->property("text").toString().contains(QStringLiteral("oversimplify")));
    auto *scroll = item("gpsFilterScroll");
    QVERIFY(scroll);
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick && flick->property("atYEnd").isValid());
    auto *footer = dialog->property("footer").value<QQuickItem *>();
    QVERIFY(footer && footer->isVisible());
    QTRY_VERIFY(filterFitsWindow(window, scroll, footer));
    verifyFilterRanges(window, dialog, flick, item, tap);
    if (QTest::currentTestFailed())
        return;
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    auto *handle = qobject_cast<QQuickItem *>(slider->property("handle").value<QObject *>());
    QVERIFY(handle && handle->isVisible());
    const QPoint start = sceneCenter(handle);
    const QPoint end = sceneCenter(slider);
    QVERIFY(QRect(QPoint(), window->size()).contains(start));
    QVERIFY(QRect(QPoint(), window->size()).contains(end));
    auto drag = QTest::touchEvent(window, touch, false);
    drag.press(0, start, window).commit();
    drag.move(0, (start + end) / 2, window).commit();
    drag.move(0, end, window).commit();
    drag.release(0, end, window).commit();
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter.png"));
    QTRY_VERIFY(slider->property("value").toDouble() > 25);
    QTRY_VERIFY(item("gpsFilterSummary")->property("text").toString().startsWith(QStringLiteral("4 of 6")));
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter.png"));
    auto *save = item("saveFilteredTrack");
    QVERIFY(save && save->isVisible() && save->isEnabled());
    const auto scrollToBottom = [&] {
        if (flick->property("atYEnd").toBool())
            return;
        const QPoint top = flick->mapToScene({flick->width() * 0.9, flick->height() * 0.2}).toPoint();
        const QPoint bottom = flick->mapToScene({flick->width() * 0.9, flick->height() * 0.8}).toPoint();
        auto swipe = QTest::touchEvent(window, touch, false);
        swipe.press(0, bottom, window).commit();
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(16);
            swipe.move(0, bottom + (top - bottom) * step / 8, window).commit();
        }
        swipe.release(0, top, window).commit();
        QTRY_VERIFY(flick->property("atYEnd").toBool() && !flick->property("moving").toBool());
    };
    scrollToBottom();
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-bottom.png"));
    auto *copyName = item("gpsFilterCopyName");
    QVERIFY(copyName);
    QCOMPARE(copyName->property("text").toString(), QStringLiteral("morning-copy"));
    QVERIFY(copyName->setProperty("text", QStringLiteral("morning")));
    auto *copyError = item("gpsFilterError");
    QTRY_VERIFY(copyError && copyError->isVisible());
    QTRY_VERIFY(!save->isEnabled());
    auto *accessibleCopyError = QAccessible::queryAccessibleInterface(copyError);
    QVERIFY(accessibleCopyError);
    QCOMPARE(accessibleCopyError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleCopyError->text(QAccessible::Name),
             QStringLiteral("A track with that name already exists."));
    QCOMPARE(tracks.rowCount(), 1);
    scrollToBottom();
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-copy-name-error.png"));

    for (const auto &invalid : {QStringLiteral("  "), QStringLiteral("../invalid")}) {
        QVERIFY(copyName->setProperty("text", invalid));
        QTRY_COMPARE(copyError->property("text").toString(), QStringLiteral("Enter a valid track name."));
        QVERIFY(!save->isEnabled());
    }

    // A file added after editing the name is still rejected at save time.
    QVERIFY(copyName->setProperty("text", QStringLiteral("late collision")));
    QTRY_VERIFY(save->isEnabled() && !copyError->isVisible());
    QFile lateCollision(directory.filePath(QStringLiteral("tracks/late collision.gpx")));
    QVERIFY(lateCollision.open(QIODevice::WriteOnly));
    QCOMPARE(lateCollision.write("existing file"), 13);
    lateCollision.close();
    scrollToBottom();
    tap(sceneCenter(save));
    QTRY_VERIFY(copyError->isVisible());
    QCOMPARE(accessibleCopyError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.error(), QStringLiteral("A track with that name already exists."));
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(lateCollision.open(QIODevice::ReadOnly));
    QCOMPARE(lateCollision.readAll(), QByteArrayLiteral("existing file"));
    lateCollision.close();
    QVERIFY(lateCollision.remove());

    QVERIFY(copyName->setProperty("text", QStringLiteral("morning")));
    QTRY_VERIFY(!save->isEnabled() && copyError->isVisible());
    scrollToBottom();
    auto *destination = item("gpsFilterCopyDestination");
    QVERIFY(destination && destination->isVisible());
    auto *accessibleDestination = QAccessible::queryAccessibleInterface(destination);
    QVERIFY(accessibleDestination);
    QCOMPARE(accessibleDestination->text(QAccessible::Name), QStringLiteral("Destination"));
    auto *popup = destination->property("popup").value<QObject *>();
    QVERIFY(popup);
    tap(sceneCenter(destination));
    QTRY_VERIFY(popup->property("opened").toBool());
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    QTRY_VERIFY(sceneItem(choices, QStringLiteral("gpsFilterDestination-Trips")));
    tap(sceneCenter(sceneItem(choices, QStringLiteral("gpsFilterDestination-Trips"))));
    QTRY_COMPARE(destination->property("currentValue").toString(), QStringLiteral("Trips"));
    QTRY_VERIFY(!popup->property("visible").toBool());
    QTRY_VERIFY(save->isEnabled() && !copyError->isVisible());
    scrollToBottom();
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-copy-destination.png"));

    auto *newFolder = item("gpsFilterOpenNewFolder");
    QVERIFY(newFolder && newFolder->isVisible());
    tap(sceneCenter(newFolder));
    auto *newFolderDialog = window->findChild<QObject *>(QStringLiteral("gpsFilterNewFolderDialog"));
    QVERIFY(newFolderDialog);
    QTRY_VERIFY(newFolderDialog->property("opened").toBool());
    auto *folderName = item("gpsFilterNewFolderName");
    auto *createFolder = item("gpsFilterCreateFolder");
    auto *folderError = item("gpsFilterFolderError");
    QVERIFY(folderName && createFolder && folderError);
    auto *accessibleFolderError = QAccessible::queryAccessibleInterface(folderError);
    QVERIFY(accessibleFolderError);
    QCOMPARE(accessibleFolderError->role(), QAccessible::AlertMessage);
    const auto previousError = tracks.error();
    QVERIFY(!previousError.isEmpty());
    QVERIFY(folderName->setProperty("text", QStringLiteral(".")));
    tap(sceneCenter(createFolder));
    QTRY_VERIFY(folderError->isVisible());
    QCOMPARE(folderError->property("text").toString(), QStringLiteral("Enter a valid track folder name."));
    QCOMPARE(tracks.error(), previousError);
    QVERIFY(folderName->setProperty("text", QStringLiteral("../escape")));
    tap(sceneCenter(createFolder));
    QTRY_VERIFY(folderError->isVisible());
    QCOMPARE(accessibleFolderError->text(QAccessible::Name),
             QStringLiteral("Enter a valid track folder name."));
    QCOMPARE(tracks.error(), previousError);
    QCOMPARE(destination->property("currentValue").toString(), QStringLiteral("Trips"));
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-new-folder-error.png"));
    QVERIFY(folderName->setProperty("text", QStringLiteral("Trips")));
    QTRY_VERIFY(!folderError->isVisible());
    tap(sceneCenter(createFolder));
    QTRY_VERIFY(folderError->isVisible());
    QCOMPARE(accessibleFolderError->text(QAccessible::Name),
             QStringLiteral("Could not create the folder. The name may already be in use."));
    QCOMPARE(tracks.error(), previousError);
    QCOMPARE(destination->property("currentValue").toString(), QStringLiteral("Trips"));
    QVERIFY(folderName->setProperty("text", QStringLiteral("  New trip  ")));
    QTRY_VERIFY(!folderError->isVisible());
    tap(sceneCenter(createFolder));
    QTRY_VERIFY(!newFolderDialog->property("visible").toBool());
    QCOMPARE(tracks.error(), previousError);
    QTRY_COMPARE(destination->property("currentValue").toString(), QStringLiteral("New trip"));
    QVERIFY(tracks.folders().contains(QStringLiteral("New trip")));
    scrollToBottom();
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-new-folder-selected.png"));
    tap(sceneCenter(save));
    QTRY_COMPARE(tracks.rowCount(), 2);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(tracks.rowForFile(QStringLiteral("New trip/morning.gpx")) >= 0);

    const auto importAndOpen = [&](const QString &name, const QByteArray &points) {
        QFile source(directory.filePath(name + QStringLiteral(".gpx")));
        QVERIFY(source.open(QIODevice::WriteOnly));
        const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>)"
            + points + "</trkseg></trk></gpx>";
        QCOMPARE(source.write(gpx), gpx.size());
        source.close();
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "start", Q_ARG(QString, name + QStringLiteral(".gpx")),
                                          Q_ARG(QString, name)));
        QTRY_VERIFY(dialog->property("opened").toBool());
    };
    const auto checkAvailability = [&](const QByteArray &key, bool available) {
        const auto *label = item((QByteArray("gpsFilterNoData-") + key).constData());
        const auto *toggle = item((QByteArray("gpsFilterEnable-") + key).constData());
        QVERIFY(label && toggle);
        QCOMPARE(label->isVisible(), !available);
        QCOMPARE(toggle->isVisible(), available);
        if (!available)
            QVERIFY(label->property("text").toString().endsWith(QStringLiteral(": No data")));
    };
    importAndOpen(QStringLiteral("no-data"), R"(<trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/>)");
    for (const auto *key : {"speed", "altitude", "hdop"})
        checkAvailability(key, false);
    QVERIFY(slider->isVisible());
    QCOMPARE(dialog->property("summary").toMap().value(QStringLiteral("retained")).toInt(), 2);
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-no-data.png"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());

    importAndOpen(QStringLiteral("altitude-only"),
                  R"(<trkpt lat="0" lon="0"><ele>4</ele></trkpt><trkpt lat="0" lon="0.001"><ele>7</ele></trkpt>)");
    checkAvailability("speed", false);
    checkAvailability("altitude", true);
    checkAvailability("hdop", false);
    QCOMPARE(dialog->property("summary").toMap().value(QStringLiteral("retained")).toInt(), 2);
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-mixed-data.png"));

    window->resize(1000, 720);
    QTRY_VERIFY(window->width() == 1000 && filterFitsWindow(window, scroll, footer));
    QVERIFY(scroll->width() < window->width() * 0.75);
    saveScreenshot(window, QStringLiteral("desktop-track-gps-filter.png"));

    window->resize(390, 400);
    QTRY_VERIFY(window->height() == 400 && filterFitsWindow(window, scroll, footer));
    QTRY_VERIFY(flick->property("atYBeginning").toBool() && !flick->property("atYEnd").toBool());
    scrollToBottom();
    for (auto *button : {newFolder, save})
        QTRY_VERIFY(flick->boundingRect().contains(button->mapRectToItem(flick, button->boundingRect())));
    saveScreenshot(window, QStringLiteral("short-track-gps-filter-bottom.png"));
}
