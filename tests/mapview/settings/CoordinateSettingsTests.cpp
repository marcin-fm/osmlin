#include "PreferencesTest.h"
#include "ProfilesTestSupport.h"
#include "map/MapView.h"
#include "mapview/CheckedTouch.h"
#include "mapview/FramePresentation.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/search/ClearActionGeometry.h"
#include "search/CoordinateFormats.h"
#include "search/MapSearch.h"
#include "search/ProjectedCoordinates.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QClipboard>
#include <QFile>
#include <QGeoCoordinate>
#include <QGuiApplication>
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

using namespace MapViewTestSupport;

namespace {
bool revealAndTap(QQuickWindow *window, QPointingDevice *touch, QQuickItem *control);
}

void PreferencesTest::keepsProjectedCoordinateFieldsReachable()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 600}, {QStringLiteral("height"), 240},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("advancedCoordinateSearch"));
    QVERIFY(layersReady(window));
    QVERIFY(revealAndTap(window, touch, item("advancedCoordinateSearch")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("coordinateSearchDialog"));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
    QVERIFY(dialog->setProperty("formatId", QStringLiteral("epsg:5825")));
    auto *first = item("coordinateSearchFirst");
    auto *second = item("coordinateSearchNorthing");
    auto *cancel = item("cancelCoordinateSearch");
    auto *show = item("showCoordinateSearch");
    QVERIFY(first && second && cancel && show);
    QVERIFY(layersReady(window));
    for (auto *field : {first, second}) {
        revealControl(field);
        QVERIFY(waitForFramePresentation(window));
        saveScreenshot(window, field == first ? QStringLiteral("coordinate-first-short.png")
                                              : QStringLiteral("coordinate-second-short.png"));
        QTRY_VERIFY(!field->mapRectToScene(field->boundingRect()).intersects(
            cancel->mapRectToScene(cancel->boundingRect())));
        QTRY_VERIFY(!field->mapRectToScene(field->boundingRect()).intersects(
            show->mapRectToScene(show->boundingRect())));
        const auto pos = field->mapToScene(QPointF(field->width() - 20, field->height() / 2)).toPoint();
        QTest::touchEvent(window, touch).press(0, pos, window);
        QTest::touchEvent(window, touch).release(0, pos, window);
        QTRY_VERIFY(field->hasActiveFocus());
        QVERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_1);
        QTRY_COMPARE(field->property("text").toString(), QStringLiteral("1"));
    }
    QVERIFY(show->isEnabled());
    QVERIFY(revealAndTap(window, touch, cancel));
    QTRY_VERIFY(!dialog->property("visible").toBool());
}

void PreferencesTest::roundTripsCoordinateFormats()
{
    const QPointF bern(7.43863, 46.95108);
    QCOMPARE(CoordinateFormats::format(QStringLiteral("builtin:ddd"), bern), QStringLiteral("46.95108° N, 7.43863° E"));
    QCOMPARE(CoordinateFormats::format(QStringLiteral("builtin:olc"), {8.524997, 47.36559}),
             QStringLiteral("8FVC9G8F+6XQ"));
    const auto fourDecimalMinutes = CoordinateFormats::format(QStringLiteral("builtin:ddm4"), bern);
    QCOMPARE(fourDecimalMinutes, QStringLiteral("46°57.0648′ N, 07°26.3178′ E"));
    QVERIFY(CoordinateFormats::format(QStringLiteral("builtin:ddd"), {181, 0}).isEmpty());
    const auto choices = CoordinateFormats::choices();
    QCOMPARE(choices.size(), 10);
    MapSearch search;
    const auto role = search.roleNames().key("placeLocation");
    for (const auto &choice : choices) {
        const auto id = choice.toMap().value(QStringLiteral("id")).toString();
        const auto formatted = CoordinateFormats::format(id, bern);
        QVERIFY2(!formatted.isEmpty(), qPrintable(id));
        search.setQuery(formatted);
        QCOMPARE(search.rowCount(), 1);
        const auto point = search.data(search.index(0), role).toPointF();
        const QGeoCoordinate found(point.y(), point.x());
        QVERIFY2(found.distanceTo(QGeoCoordinate(bern.y(), bern.x())) < 25, qPrintable(formatted));
    }
    search.setQuery(fourDecimalMinutes);
    QCOMPARE(search.rowCount(), 1);
    search.setQuery(QStringLiteral("46°xx′ N, 7°26.3178′ E"));
    QCOMPARE(search.rowCount(), 0);
    search.setQuery(QStringLiteral("91°57.0648′ N, 7°26.3178′ E"));
    QCOMPARE(search.rowCount(), 0);
    search.setQuery(QStringLiteral("46°60.0000′ N, 7°26.3178′ E"));
    QCOMPARE(search.rowCount(), 0);
}

void PreferencesTest::checksTaggedSwissGrids()
{
    // Android SwissGridApproximation values, displayed with grouped metres.
    const QPointF zurich(8.5417, 47.3769);
    const auto lv03 = QStringLiteral("683 304.03, 247 925.60");
    const auto lv95 = QStringLiteral("2 683 304.03, 1 247 925.60");
    QCOMPARE(CoordinateFormats::format(QStringLiteral("builtin:swiss_grid"), zurich), lv03);
    QCOMPARE(CoordinateFormats::format(QStringLiteral("builtin:swiss_grid_plus"), zurich), lv95);
    for (const auto &query : {QStringLiteral("LV03 ") + lv03, QStringLiteral("LV95 ") + lv95}) {
        const auto point = CoordinateFormats::parseGrid(query);
        QVERIFY2(point.has_value(), qPrintable(query));
        const QGeoCoordinate found(point->y(), point->x());
        QVERIFY2(found.distanceTo(QGeoCoordinate(zurich.y(), zurich.x())) < 25, qPrintable(query));
    }
    QVERIFY(!CoordinateFormats::parseGrid(QStringLiteral("LV03 ") + lv95));
    QVERIFY(!CoordinateFormats::parseGrid(QStringLiteral("LV95 ") + lv03));
}

void PreferencesTest::restoresNormalizedFormats()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    const auto degrees = QStringLiteral("builtin:ddd");
    const auto seconds = QStringLiteral("builtin:dms");
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.coordinateFormatIds(), CoordinateFormats::defaults());
    profiles.setCoordinateFormatIds({QStringLiteral("  BUILTIN:DMS "), QStringLiteral("missing"), seconds, degrees});
    QCOMPARE(profiles.coordinateFormatIds(), QStringList({seconds, degrees}));
    profiles.setAvailable(QStringLiteral("car"), true);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.coordinateFormatIds(), CoordinateFormats::defaults());
    profiles.setActive(QStringLiteral("default"));
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.coordinateFormatIds(), QStringList({seconds, degrees}));
    reopened.setCoordinateFormatIds({});
    QCOMPARE(reopened.coordinateFormatIds(), CoordinateFormats::defaults());
}

namespace {
bool revealAndTap(QQuickWindow *window, QPointingDevice *touch, QQuickItem *control)
{
    if (!control || !control->isVisible())
        return false;
    revealControl(control);
    return CheckedTouch::tapControl(window, touch, control);
}
}

namespace {
void reorderDraftFormats(QQuickWindow *window, QPointingDevice *touch)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QVERIFY(revealAndTap(window, touch, item("raiseFormat-builtin:dms")));
    QTRY_VERIFY(item("raiseFormat-builtin:dms") && item("raiseFormat-builtin:ddm4")
                && sceneCenter(item("raiseFormat-builtin:dms")).y()
                       < sceneCenter(item("raiseFormat-builtin:ddm4")).y());
    QVERIFY(revealAndTap(window, touch, item("raiseFormat-builtin:dms")));
    QTRY_VERIFY(item("raiseFormat-builtin:dms") && item("raiseFormat-builtin:ddm")
                && sceneCenter(item("raiseFormat-builtin:dms")).y()
                       < sceneCenter(item("raiseFormat-builtin:ddm")).y());
    QVERIFY(revealAndTap(window, touch, item("raiseFormat-builtin:dms")));
    QTRY_VERIFY(item("raiseFormat-builtin:dms") && !item("raiseFormat-builtin:dms")->isEnabled());
    QVERIFY(revealAndTap(window, touch, item("removeFormat-builtin:utm")));
    QTRY_COMPARE(item("availableCoordinateFormats")->property("currentValue").toString(), QStringLiteral("builtin:utm"));
    QVERIFY(revealAndTap(window, touch, item("addCoordinateFormat")));
}

void addWebMercator(QQuickWindow *window, QPointingDevice *touch)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QVERIFY(revealAndTap(window, touch, item("addProjectedFormat")));
    QTRY_VERIFY(item("projectedFormatQuery") && item("projectedFormatQuery")->isVisible());
    QVERIFY(item("projectedFormatQuery")->setProperty("text", QStringLiteral("3857")));
    auto *query = item("projectedFormatQuery");
    QQuickItem *clear = nullptr;
    QTRY_VERIFY((clear = item("clearSearchAction")) && clear->isVisible());
    auto *accessible = QAccessible::queryAccessibleInterface(clear);
    QVERIFY(accessible);
    QCOMPARE(accessible->role(), QAccessible::Button);
    QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("Clear search"));
    QVERIFY(accessible->actionInterface());
    QVERIFY(accessible->actionInterface()->actionNames().contains(QAccessibleActionInterface::pressAction()));
    query->forceActiveFocus();
    QTRY_VERIFY(query->hasActiveFocus());
    accessible->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QTRY_COMPARE(query->property("text").toString(), QString());
    QVERIFY(query->hasActiveFocus());
    QVERIFY(!clear->isVisible());
    QVERIFY(query->isVisible());
    QVERIFY(query->setProperty("text", QStringLiteral("3857")));
    QTRY_VERIFY(clear->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, clear));
    QTRY_COMPARE(query->property("text").toString(), QString());
    QVERIFY(query->hasActiveFocus());
    {
        const auto direction = QGuiApplication::layoutDirection();
        QVERIFY(query->setProperty("text", QStringLiteral("a long coordinate system query that fills the field")));
        qInfo() << "application layout direction" << direction;
        saveScreenshot(window, direction == Qt::RightToLeft ? QStringLiteral("epsg-clear-rtl.png")
                                                           : QStringLiteral("epsg-clear-ltr.png"));
        for (const bool right : {false, true}) {
            QVERIFY(query->setProperty("text", QStringLiteral("a long coordinate system query that fills the field")));
            QTRY_VERIFY(clear->isVisible());
            ClearActionGeometry::tapEdge(window, touch, clear, right);
            QVERIFY(!QTest::currentTestFailed());
            QTRY_COMPARE(query->property("text").toString(), QString());
            QTRY_VERIFY(query->hasActiveFocus());
            ClearActionGeometry::verifyInsetAfterClear(query, clear, direction == Qt::RightToLeft);
            QTest::qWait(300);
            ClearActionGeometry::verifyInsetAfterClear(query, clear, direction == Qt::RightToLeft);
        }
        QVERIFY(query->setProperty("text", QStringLiteral("a long coordinate system query that fills the field")));
        QTRY_VERIFY(clear->isVisible());
        ClearActionGeometry::verify(window, query, clear, true, direction == Qt::RightToLeft);
        QTest::qWait(300);
        ClearActionGeometry::verify(window, query, clear, true, direction == Qt::RightToLeft);
        QVERIFY(!QTest::currentTestFailed());
    }
    QVERIFY(query->setProperty("text", QStringLiteral("3857")));
    QTRY_VERIFY(item("projectedFormat-3857") && item("projectedFormat-3857")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-projected-format-picker.png"));
    QVERIFY(revealAndTap(window, touch, item("projectedFormat-3857")));
    QTRY_VERIFY(item("removeFormat-epsg:3857") && item("removeFormat-epsg:3857")->isVisible());
}

void openFormatMenu(QQuickWindow *window, QPointingDevice *touch)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *formatButton = item("copyOtherCoordinateFormat");
    QVERIFY(formatButton && formatButton->isVisible());
    auto *details = item("placeDetailsScroll");
    QVERIFY(details);
    const auto formatButtonInViewport = [&] {
        if (!formatButton->isVisible())
            return false;
        const auto bounds = formatButton->mapRectToItem(details, QRectF(0, 0, formatButton->width(),
                                                                         formatButton->height()));
        return QRectF(0, 0, details->width(), details->height()).contains(bounds)
            && QRectF(QPointF(), QSizeF(window->size())).contains(formatButton->mapRectToScene(
                QRectF(0, 0, formatButton->width(), formatButton->height())));
    };
    for (int attempt = 0; attempt < 8 && !formatButtonInViewport(); ++attempt) {
        const auto before = details->property("contentY").toReal();
        const auto start = details->mapToScene({details->width() * 0.6, details->height() * 0.8}).toPoint();
        const auto end = details->mapToScene({details->width() * 0.6, details->height() * 0.2}).toPoint();
        QVERIFY(QRect(QPoint(), window->size()).contains(start));
        QVERIFY(QRect(QPoint(), window->size()).contains(end));
        auto swipe = QTest::touchEvent(window, touch);
        swipe.press(0, start, window).commit();
        for (int step = 1; step <= 6; ++step) {
            QTest::qWait(20);
            swipe.move(0, start + (end - start) * step / 6, window).commit();
        }
        swipe.release(0, end, window).commit();
        QVERIFY(layersReady(window));
        QTRY_VERIFY(details->property("contentY").toReal() > before || formatButtonInViewport());
    }
    QVERIFY(formatButtonInViewport());
    saveScreenshot(window, QStringLiteral("desktop-projected-coordinate-copy-visible.png"));
    QVERIFY(CheckedTouch::tapControl(window, touch, formatButton));
}

void checkCopyLabel(QQuickItem *action, const QString &name, const QString &expected)
{
    auto *label = sceneItem(action, name);
    QVERIFY(label && label->isVisible());
    QCOMPARE(label->property("text").toString(), expected);
    QCOMPARE(label->property("truncated"), QVariant(false));
    QVERIFY(label->property("contentWidth").toReal() <= label->width() + 1);
    QVERIFY(label->property("contentHeight").toReal() <= label->height() + 1);
    QVERIFY(action->boundingRect().contains(label->mapRectToItem(action, label->boundingRect())));
}

void copyCoordinate(QQuickWindow *window, QPointingDevice *touch, QQuickItem *action, const QString &expected)
{
    QVERIFY(action);
    checkCopyLabel(action, QStringLiteral("coordinateCopyValue"), expected);
    QVERIFY(revealAndTap(window, touch, action));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), expected);
}
}

void PreferencesTest::changesCoordinateFormatsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QVERIFY(triggerProfilesAction(window));
    QTRY_VERIFY(item("coordinateFormatsAction"));
    QVERIFY(layersReady(window));
    QCOMPARE(item("coordinateFormatsAction")->property("text").toString(),
             profiles.coordinateFormatTitle(profiles.coordinateFormatIds().first()));
    profiles.setAvailable(QStringLiteral("car"), true);
    profiles.setActive(QStringLiteral("car"));
    profiles.setCoordinateFormatIds({QStringLiteral("builtin:dms"), QStringLiteral("builtin:ddd")});
    QTRY_COMPARE(item("coordinateFormatsAction")->property("text").toString(),
                 profiles.coordinateFormatTitle(QStringLiteral("builtin:dms")));
    profiles.setActive(QStringLiteral("default"));
    QTRY_COMPARE(item("coordinateFormatsAction")->property("text").toString(),
                 profiles.coordinateFormatTitle(CoordinateFormats::defaults().first()));
    QVERIFY(revealAndTap(window, touch, item("coordinateFormatsAction")));
    QTRY_VERIFY(item("coordinateFormatsPage") && item("coordinateFormatsPage")->isVisible());
    QVERIFY(layersReady(window));
    reorderDraftFormats(window, touch);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(profiles.coordinateFormatIds(), CoordinateFormats::defaults());
    saveScreenshot(window, QStringLiteral("phone-coordinate-formats.png"));
    QVERIFY(revealAndTap(window, touch, item("applyCoordinateFormats")));
    QTRY_COMPARE(profiles.coordinateFormatIds().last(), QStringLiteral("builtin:utm"));
    QCOMPARE(profiles.coordinateFormatIds().first(), QStringLiteral("builtin:dms"));
    QVERIFY(layersReady(window));
    QTRY_COMPARE(item("coordinateFormatsAction")->property("text").toString(),
                 profiles.coordinateFormatTitle(QStringLiteral("builtin:dms")));
    QVERIFY(revealAndTap(window, touch, item("coordinateFormatsAction")));
    QTRY_VERIFY(item("coordinateFormatsPage") && item("coordinateFormatsPage")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(revealAndTap(window, touch, item("raiseFormat-builtin:ddd")));
    auto *back = window->findChild<QObject *>(QStringLiteral("backFromCoordinateFormats"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("keepEditingCoordinateFormats") && item("keepEditingCoordinateFormats")->isVisible());
    const auto draft = item("coordinateFormatsPage")->property("preferred").value<QJSValue>().toVariant();
    for (const auto size : {QSize(360, 580), QSize(1090, 710)}) {
        window->resize(size);
        QTest::qWait(250);
        auto *discard = item("discardCoordinateFormats");
        QVERIFY(discard && discard->isVisible());
        const auto findLabel = [&](const auto &self, QQuickItem *node) -> QQuickItem * {
            if (node->property("text").toString() == discard->property("text").toString()
                    && node->property("truncated").isValid())
                return node;
            for (auto *child : node->childItems())
                if (auto *found = self(self, child))
                    return found;
            return nullptr;
        };
        auto *label = findLabel(findLabel, discard);
        QVERIFY(label && label->isVisible() && label->property("truncated").isValid());
        QVERIFY(!label->property("truncated").toBool());
        QVERIFY(label->property("contentWidth").toReal() <= label->width() + 1);
    }
    window->resize(390, 720);
    QTest::qWait(250);
    QVERIFY(revealAndTap(window, touch, item("keepEditingCoordinateFormats")));
    QTRY_VERIFY(!item("keepEditingCoordinateFormats") || !item("keepEditingCoordinateFormats")->isVisible());
    QCOMPARE(item("coordinateFormatsPage")->property("preferred").value<QJSValue>().toVariant(), draft);
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(item("discardCoordinateFormats") && item("discardCoordinateFormats")->isVisible());
    QVERIFY(revealAndTap(window, touch, item("discardCoordinateFormats")));
    QTRY_VERIFY(!item("coordinateFormatsPage") || !item("coordinateFormatsPage")->isVisible());
    QCOMPARE(profiles.coordinateFormatIds().first(), QStringLiteral("builtin:dms"));
    QVERIFY(layersReady(window));
    QTRY_COMPARE(item("coordinateFormatsAction")->property("text").toString(),
                 profiles.coordinateFormatTitle(QStringLiteral("builtin:dms")));
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    QVERIFY(layersReady(window));
    const QPointF location(7.43863, 46.95108);
    QVariantMap link{{QStringLiteral("location"), location}, {QStringLiteral("label"), QStringLiteral("Bern")},
                     {QStringLiteral("zoom"), 12}, {QStringLiteral("query"), QString()}};
    QVERIFY(QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(link))));
    QTRY_VERIFY(item("placeCoordinates") && item("placeCoordinates")->isVisible());
    const auto degreesMinutesSeconds = CoordinateFormats::format(QStringLiteral("builtin:dms"), location);
    QCOMPARE(item("placeCoordinates")->property("text").toString(), degreesMinutesSeconds);
    const auto beforePress = QStringLiteral("before coordinate press");
    QGuiApplication::clipboard()->setText(beforePress);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), beforePress);
    auto *coordinateHeader = item("togglePlaceCoordinates");
    QVERIFY(coordinateHeader && coordinateHeader->isVisible());
    revealControl(coordinateHeader);
    const auto headerCenter = sceneCenter(coordinateHeader);
    QTest::touchEvent(window, touch).press(0, headerCenter, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), degreesMinutesSeconds);
    QTest::touchEvent(window, touch).release(0, headerCenter, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), degreesMinutesSeconds);
    QVERIFY(!item("copyShortPlaceCoordinates")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-place-dms.png"));
    const auto *placePanel = item("placePanel");
    QVERIFY(placePanel && placePanel->parentItem());
    const auto availableHeight = placePanel->parentItem()->height();
    QVERIFY(revealAndTap(window, touch, item("togglePlaceDetails")));
    QTRY_COMPARE(placePanel->height(), qRound(availableHeight * 0.75));
    saveScreenshot(window, QStringLiteral("phone-place-partial-details.png"));
    auto *details = item("placeDetailsScroll");
    QVERIFY(details);
    const auto swipeStart = details->mapToScene({details->width() / 2, details->height() * 0.75}).toPoint();
    QTest::touchEvent(window, touch).press(0, swipeStart, window);
    QTest::qWait(30);
    QTest::touchEvent(window, touch).move(0, swipeStart - QPoint(0, 40), window);
    QTest::qWait(30);
    QTest::touchEvent(window, touch).move(0, swipeStart - QPoint(0, 85), window);
    QTest::qWait(30);
    QTest::touchEvent(window, touch).release(0, swipeStart - QPoint(0, 85), window);
    QTRY_COMPARE(placePanel->height(), availableHeight);
    QVERIFY(revealAndTap(window, touch, item("placeSheetHeight")));
    QTRY_COMPARE(placePanel->height(), qRound(availableHeight * 0.75));
    QVERIFY(revealAndTap(window, touch, item("placeSheetHeight")));
    QTRY_COMPARE(placePanel->height(), availableHeight);
    QVERIFY(revealAndTap(window, touch, item("togglePlaceCoordinates")));
    QTRY_VERIFY(item("copyShortPlaceCoordinates")->isVisible());
    window->setMinimumWidth(240);
    window->setWidth(240);
    QTRY_COMPARE(window->width(), 240);
    QVERIFY(layersReady(window));
    saveScreenshot(window, QStringLiteral("phone-place-coordinate-rows.png"));
    copyCoordinate(window, touch, item("copyShortPlaceCoordinates"), QStringLiteral("46.95108 7.43863"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("copyFormat-builtin:ddd") && item("copyFormat-builtin:ddd")->isVisible());
    copyCoordinate(window, touch, item("copyFormat-builtin:ddd"), QStringLiteral("46.95108° N, 7.43863° E"));
    if (QTest::currentTestFailed())
        return;
    auto *minutes = item("copyFormat-builtin:ddm4");
    QVERIFY(minutes && minutes->isVisible());
    checkCopyLabel(minutes, QStringLiteral("coordinateCopyFormat"),
                   QStringLiteral("Degrees and decimal minutes (4 decimals):"));
    copyCoordinate(window, touch, minutes, QStringLiteral("46°57.0648′ N, 07°26.3178′ E"));
    if (QTest::currentTestFailed())
        return;
    const auto mapUrl = QStringLiteral("https://osmand.net/map?pin=46.95108,7.43863#%1/46.95108/7.43863")
                            .arg(placePanel->property("mapZoom").toInt());
    copyCoordinate(window, touch, item("copyPlaceCoordinatesMapLink"), mapUrl);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-place-coordinate-link.png"));
    window->resize(390, 420);
    auto *collapse = item("togglePlaceDetails");
    auto *navigation = item("routeToPlace");
    auto *shortcuts = item("placePrimaryActions");
    QVERIFY(details && collapse && navigation && shortcuts);
    QTRY_VERIFY(details->property("contentHeight").toReal() > details->height() + 120);
    const auto scrollStart = details->mapToScene({details->width() * 0.1, details->height() - 12}).toPoint();
    const auto scrollDistance = qRound(details->height() * 0.75);
    for (int attempt = 0; attempt < 4 && !details->property("atYEnd").toBool(); ++attempt) {
        QTest::touchEvent(window, touch).press(0, scrollStart, window);
        for (int step = 1; step <= 4; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, scrollStart - QPoint(0, step * scrollDistance / 4), window);
        }
        QTest::touchEvent(window, touch).release(0, scrollStart - QPoint(0, scrollDistance), window);
        QVERIFY(layersReady(window));
    }
    QTRY_VERIFY(details->property("atYEnd").toBool());
    QTRY_VERIFY(!details->property("moving").toBool());
    QVERIFY(layersReady(window));
    const auto viewportTop = details->mapToScene({0, 0}).y();
    QTRY_VERIFY(shortcuts->mapToScene({0, shortcuts->height()}).y() <= viewportTop);
    const auto actionIsPinned = [details, viewportTop](const QQuickItem *action) {
        const auto relativeY = sceneCenter(action).y() - viewportTop;
        return relativeY >= 0 && relativeY <= action->height() && relativeY < details->height();
    };
    QVERIFY(actionIsPinned(collapse));
    QVERIFY(actionIsPinned(navigation));
    saveScreenshot(window, QStringLiteral("phone-place-collapse-navigation-pinned.png"));
    QVERIFY(CheckedTouch::tapControl(window, touch, collapse));
    QTRY_VERIFY(!item("copyShortPlaceCoordinates")->isVisible());

    // A 360 x 720 phone at 1.5x scale must show both axes before any scrolling.
    window->setMinimumWidth(240);
    window->resize(240, 480);
    QTRY_COMPARE(window->size(), QSize(240, 480));
    link[QStringLiteral("location")] = QPointF(-123.45678, -45.6789);
    QVERIFY(QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(link))));
    auto *summary = item("placeCoordinates");
    QVERIFY(summary);
    const QList<QPair<QString, QString>> summaries{
        {QStringLiteral("builtin:ddd"), QStringLiteral("45.67890° S, 123.45678° W")},
        {QStringLiteral("builtin:ddm4"), QStringLiteral("45°40.7340′ S, 123°27.4068′ W")},
        {QStringLiteral("builtin:dms"), QStringLiteral("45°40′44.0″ S, 123°27′24.4″ W")},
    };
    for (const auto &[format, expected] : summaries) {
        profiles.setCoordinateFormatIds({format});
        QTRY_COMPARE(summary->property("text").toString(), expected);
        QVERIFY(waitForFramePresentation(window));
        QCOMPARE(placePanel->width(), 240);
        QVERIFY(summary->isVisible());
        QCOMPARE(summary->property("truncated"), QVariant(false));
        QCOMPARE(summary->property("lineCount").toInt(), 2);
        QVERIFY(summary->property("contentWidth").toReal() <= summary->width() + 1);
        QVERIFY(summary->property("contentHeight").toReal() <= summary->height() + 1);
        QVERIFY(details->boundingRect().contains(summary->mapRectToItem(details, summary->boundingRect())));
        QVERIFY(coordinateHeader->boundingRect().contains(
            summary->mapRectToItem(coordinateHeader, summary->boundingRect())));
    }
    saveScreenshot(window, QStringLiteral("phone-place-narrow-dms.png"));
}

void PreferencesTest::searchesProjectedCoordinateSystems()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto id = QStringLiteral("epsg:3857");
    const auto title = QStringLiteral("WGS 84 / Pseudo-Mercator");
    const auto found = profiles.searchProjectedFormats(QStringLiteral("EPSG:3857"), {});
    QVERIFY(!found.isEmpty());
    QCOMPARE(found.first().toMap().value(QStringLiteral("id")).toString(), id);
    QCOMPARE(found.first().toMap().value(QStringLiteral("title")).toString(), title);
    QCOMPARE(profiles.coordinateFormatTitle(id), title);
    QVERIFY(!profiles.searchProjectedFormats(QStringLiteral("pseudo-mercator"), {}).isEmpty());
    QVERIFY(!profiles.searchProjectedFormats(QStringLiteral("France"), {}).isEmpty());
    QVERIFY(profiles.searchProjectedFormats(QStringLiteral("3857"), {id}).isEmpty());
    QVERIFY(profiles.searchProjectedFormats(QStringLiteral("4326"), {}).isEmpty());
    QVERIFY(profiles.searchProjectedFormats(QStringLiteral("not a reference system"), {}).isEmpty());
    profiles.setCoordinateFormatIds({QStringLiteral("  EPSG:03857 "), id, QStringLiteral("builtin:ddd")});
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.coordinateFormatIds(), QStringList({id, QStringLiteral("builtin:ddd")}));
    QCOMPARE(profiles.formatCoordinates(id, {1, 1}), QStringLiteral("111 319.49, 111 325.14"));
    QVERIFY(profiles.formatCoordinates(QStringLiteral("epsg:99999999"), {1, 1}).isEmpty());
    QVERIFY(profiles.formatCoordinates(QStringLiteral("epsg:4326"), {1, 1}).isEmpty());
    QCOMPARE(ProjectedCoordinates::format(3857, {0, 0}), QStringLiteral("0.00, 0.00"));
    QCOMPARE(ProjectedCoordinates::format(3857, {1, 1}), QStringLiteral("111 319.49, 111 325.14"));
    const auto projectedControl = ProjectedCoordinates::parse(QStringLiteral("epsg:3857 111 319.49, 111 325.14"));
    QVERIFY(projectedControl);
    QVERIFY(std::abs(projectedControl->x() - 1) < 1e-6);
    QVERIFY(std::abs(projectedControl->y() - 1) < 1e-6);
    QVERIFY(!ProjectedCoordinates::parse(QStringLiteral("epsg:3857 0, 1000000000")));
    QVERIFY(!ProjectedCoordinates::parse(QStringLiteral("epsg:4326 0, 0")));
    QCOMPARE(ProjectedCoordinates::format(32631, {2.2945, 48.8584}),
             QStringLiteral("448 252.00, 5 411 954.91"));
    const auto utmControl = ProjectedCoordinates::parse(QStringLiteral("epsg:32631 448252.00, 5411954.91"));
    QVERIFY(utmControl);
    QVERIFY(std::abs(utmControl->x() - 2.2945) < 1e-5);
    QVERIFY(std::abs(utmControl->y() - 48.8584) < 1e-5);
    QVERIFY(ProjectedCoordinates::format(32631, {181, 0}).isEmpty());

    MapSearch search;
    search.setQuery(QStringLiteral("EPSG:3857 111 319,49; 111 325,14"));
    QCOMPARE(search.rowCount(), 1);
    const auto location = search.data(search.index(0), search.roleNames().key("placeLocation")).toPointF();
    QVERIFY(std::abs(location.x() - 1) < 1e-6);
    QVERIFY(std::abs(location.y() - 1) < 1e-6);
    QVERIFY(!search.coordinateLocation(QStringLiteral("EPSG:99999999 0, 0")).isValid());
    QVERIFY(!search.coordinateLocation(QStringLiteral("EPSG:3857 text; 0")).isValid());
}

void PreferencesTest::opensProjectedCoordinatesWithTouch()
{
    QVERIFY(QFile::exists(QStringLiteral(":/qt/qml/Osmlin/place-coordinates.svg")));
    QVERIFY(QFile::exists(QStringLiteral(":/qt/qml/Osmlin/drawer-chevron.svg")));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("coordinates.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QVERIFY(triggerProfilesAction(window));
    QTRY_VERIFY(item("coordinateFormatsAction"));
    QVERIFY(layersReady(window));
    QVERIFY(revealAndTap(window, touch, item("coordinateFormatsAction")));
    QTRY_VERIFY(item("addProjectedFormat") && item("addProjectedFormat")->isVisible());
    QVERIFY(layersReady(window));
    addWebMercator(window, touch);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(revealAndTap(window, touch, item("applyCoordinateFormats")));
    QTRY_COMPARE(profiles.coordinateFormatIds().last(), QStringLiteral("epsg:3857"));
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    QVERIFY(layersReady(window));

    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.16, 56.93}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    window->resize(1200, 720);
    QTRY_VERIFY(window->width() >= 1200 && window->height() >= 720);
    QTRY_VERIFY(drawer->property("isMenu").toBool());
    QTRY_VERIFY(item("compactMapActions") && !item("compactMapActions")->isVisible());
    const auto *page = item("mainMapPage");
    QVERIFY(page);
    QCOMPARE(page->property("title").toString(), QString());
    saveScreenshot(window, QStringLiteral("desktop-loaded-map-chrome.png"));
    window->resize(390, 720);
    QTRY_VERIFY(!drawer->property("isMenu").toBool());
    QTRY_VERIFY(item("compactMapActions") && item("compactMapActions")->isVisible());
    auto *searchAction = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(searchAction && QMetaObject::invokeMethod(searchAction, "trigger"));
    QTRY_VERIFY(item("advancedCoordinateSearch") && item("advancedCoordinateSearch")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(revealAndTap(window, touch, item("advancedCoordinateSearch")));
    QTRY_VERIFY(item("chooseProjectedSearchFormat") && item("chooseProjectedSearchFormat")->isVisible());
    auto *accessibleFirst = QAccessible::queryAccessibleInterface(item("coordinateSearchFirst"));
    QVERIFY(accessibleFirst);
    QCOMPARE(accessibleFirst->text(QAccessible::Name), QStringLiteral("Coordinates"));
    QVERIFY(item("coordinateSearchFirst")->setProperty("text", QStringLiteral("-12.5")));
    QVERIFY(revealAndTap(window, touch, item("showCoordinateSearch")));
    QTRY_VERIFY(item("coordinateSearchError") && item("coordinateSearchError")->isVisible());
    QCOMPARE(item("coordinateSearchFirst")->property("text").toString(), QStringLiteral("-12.5"));
    QVERIFY(item("coordinateSearchFirst")->setProperty("text", QStringLiteral("-12.5, 23.5")));
    QTRY_VERIFY(!item("coordinateSearchError")->isVisible());
    QVERIFY(revealAndTap(window, touch, item("chooseProjectedSearchFormat")));
    auto *coordinateDialog = window->findChild<QObject *>(QStringLiteral("coordinateSearchDialog"));
    QVERIFY(coordinateDialog);
    auto *picker = coordinateDialog->findChild<QObject *>(QStringLiteral("projectedFormatsDialog"));
    QVERIFY(picker);
    QTRY_VERIFY(picker->property("opened").toBool());
    auto *pickerContent = picker->property("contentItem").value<QQuickItem *>();
    QVERIFY(pickerContent);
    const auto pickerItem = [pickerContent](const char *name) {
        return sceneItem(pickerContent, QString::fromLatin1(name));
    };
    QTRY_VERIFY(pickerItem("projectedFormatQuery") && pickerItem("projectedFormatQuery")->isVisible());
    QVERIFY(pickerItem("projectedFormatQuery")->setProperty("text", QStringLiteral("3857")));
    QTRY_VERIFY(pickerItem("projectedFormat-3857") && pickerItem("projectedFormat-3857")->isVisible());
    revealControl(pickerItem("projectedFormat-3857"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(CheckedTouch::tapControl(window, touch, pickerItem("projectedFormat-3857")));
    QTRY_VERIFY(!picker->property("opened").toBool());
    QTRY_COMPARE(coordinateDialog->property("formatId").toString(), QStringLiteral("epsg:3857"));
    QTRY_VERIFY(item("coordinateSearchNorthing") && item("coordinateSearchNorthing")->isVisible());
    QTRY_COMPARE(accessibleFirst->text(QAccessible::Name), QStringLiteral("Easting"));
    auto *accessibleNorthing = QAccessible::queryAccessibleInterface(item("coordinateSearchNorthing"));
    QVERIFY(accessibleNorthing);
    QCOMPARE(accessibleNorthing->text(QAccessible::Name), QStringLiteral("Northing"));
    QVERIFY(item("coordinateSearchFirst")->setProperty("text", QStringLiteral("bad")));
    QVERIFY(item("coordinateSearchNorthing")->setProperty("text", QStringLiteral("111 325,14")));
    QVERIFY(revealAndTap(window, touch, item("showCoordinateSearch")));
    QTRY_VERIFY(item("coordinateSearchError")->isVisible());
    QVERIFY(item("coordinateSearchFirst")->setProperty("text", QStringLiteral("111 319,49")));
    saveScreenshot(window, QStringLiteral("phone-search-projected-coordinates.png"));
    QVERIFY(revealAndTap(window, touch, item("showCoordinateSearch")));
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    const auto location = item("placePanel")->property("location").toPointF();
    QVERIFY(std::abs(location.x() - 1) < 1e-6);
    QVERIFY(std::abs(location.y() - 1) < 1e-6);
    auto *mobileFormatButton = item("copyOtherCoordinateFormat");
    QVERIFY(!mobileFormatButton || !mobileFormatButton->isVisible());

    struct ClipboardRestore {
        QString text = QGuiApplication::clipboard()->text();
        ~ClipboardRestore() { QGuiApplication::clipboard()->setText(text); }
    } restoreClipboard;
    window->resize(1200, 720);
    QTRY_VERIFY(window->width() >= 1200 && window->height() >= 720);
    openFormatMenu(window, touch);
    if (QTest::currentTestFailed())
        return;
    auto *formatMenu = window->findChild<QObject *>(QStringLiteral("formatsMenu"));
    QVERIFY(formatMenu);
    QTRY_VERIFY(formatMenu->property("opened").toBool());
    auto *projectedFormat = item("copyFormat-epsg:3857");
    QVERIFY(projectedFormat && projectedFormat->isVisible());
    QVERIFY(projectedFormat->property("enabled").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, projectedFormat));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("111 319.49, 111 325.14"));
}
