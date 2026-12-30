#include "mapview/astronomy/AstronomyTest.h"

#include "astronomy/Astronomy.h"
#include "plugins/BundledPlugins.h"
#include "mapview/DrawerSwipe.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"

#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

using namespace MapViewTestSupport;

void AstronomyTest::calculatesSkyAndEclipses()
{
    const Astronomy astronomy;
    const QPointF soria(-2.47, 41.76);
    const QDateTime august(QDate(2026, 8, 1), QTime(0, 0), QTimeZone::UTC);
    const auto sky = astronomy.sky(soria, august);
    QCOMPARE(sky.size(), 9);
    const auto sun = sky.first().toMap();
    QCOMPARE(sun.value(QStringLiteral("name")).toString(), QStringLiteral("Sun"));
    QVERIFY(sun.value(QStringLiteral("altitude")).toDouble() < -20);
    QVERIFY(astronomy.sky(soria, august.addSecs(12 * 3600)).first().toMap()
                .value(QStringLiteral("altitude")).toDouble() > 50);
    QVERIFY(astronomy.sky({-2.47, 91}, august).isEmpty());
    QVERIFY(astronomy.eclipses(soria, {}).isEmpty());
    const QDateTime leap(QDate(2024, 1, 31), QTime(23, 58), QTimeZone::UTC);
    QCOMPARE(astronomy.adjustObservationTime(leap, QStringLiteral("month"), 1).date(), QDate(2024, 2, 29));
    QCOMPARE(astronomy.adjustObservationTime(leap, QStringLiteral("minute"), 1), leap.addSecs(300));
    const QDateTime limit(QDate(2100, 12, 31), QTime(23, 59), QTimeZone::UTC);
    QCOMPARE(astronomy.adjustObservationTime(limit, QStringLiteral("minute"), 1), limit);
    QCOMPARE(astronomy.adjustObservationTime(leap, QStringLiteral("invalid"), 1), leap);

    const auto eclipses = astronomy.eclipses(soria, august);
    QCOMPARE(eclipses.size(), 2);
    const auto solar = eclipses.first().toMap();
    QCOMPARE(solar.value(QStringLiteral("kind")).toString(), QStringLiteral("Total"));
    const QDate eclipseDate(2026, 8, 12);
    for (const auto &contact : {qMakePair("start", QTime(17, 34)),
                                qMakePair("peak", QTime(18, 29)),
                                qMakePair("end", QTime(19, 22))}) {
        const auto actual = solar.value(QString::fromLatin1(contact.first)).toDateTime();
        QVERIFY(qAbs(actual.secsTo(QDateTime(eclipseDate, contact.second, QTimeZone::UTC))) < 360);
    }
    const auto sydney = astronomy.eclipses({151.21, -33.86}, august).first().toMap();
    QVERIFY(sydney.value(QStringLiteral("peak")).toDateTime().date() > eclipseDate);
}

void AstronomyTest::restoresAndRemovesStarCatalog()
{
    const Astronomy astronomy;
    const QPointF soria(-2.47, 41.76);
    const QDateTime august(QDate(2026, 8, 1), QTime(0, 0), QTimeZone::UTC);
    const auto sky = astronomy.sky(soria, august);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("stars.stardb"));
    const auto connection = QStringLiteral("astronomy-fixture");
    {
        auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        database.setDatabaseName(path);
        QVERIFY(database.open());
        QSqlQuery query(database);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE Objects (name, type, ra, dec, mag, hip, lines)")));
        QVERIFY(query.exec(QStringLiteral(
            "INSERT INTO Objects VALUES ('Vega', 'star', 18.6156, 38.7837, 0.03, 91262, NULL),"
            " ('Lyra', 'constellations', 18.8, 36, 1, NULL, '[[91262, 92405], [91262, 99999], [1]]'),"
            " ('Invalid', 'star', 25, 0, 0, NULL, NULL),"
            " ('Dim', 'star', 18, 30, 8, 92405, NULL), ('Sun', 'solar_system', 0, 0, -26, NULL, NULL)")));
    }
    QSqlDatabase::removeDatabase(connection);

    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Astronomy catalog(settings);
    QVERIFY(catalog.loadCatalog(QUrl::fromLocalFile(path)));
    QCOMPARE(catalog.catalogName(), QStringLiteral("stars.stardb"));
    auto objects = catalog.sky(soria, august);
    QCOMPARE(objects.size(), 10);
    const auto vega = objects.constLast().toMap();
    QCOMPARE(vega.value(QStringLiteral("name")).toString(), QStringLiteral("Vega"));
    QVERIFY(vega.value(QStringLiteral("altitude")).toDouble() > 25);
    QVERIFY(catalog.hasConstellations());
    const auto lines = catalog.constellationLines(soria, august);
    QCOMPARE(lines.size(), 1);
    const auto start = lines.first().toMap().value(QStringLiteral("start")).toPointF();
    QCOMPARE(start.x(), vega.value(QStringLiteral("azimuth")).toDouble());
    QCOMPARE(start.y(), vega.value(QStringLiteral("altitude")).toDouble());
    QVERIFY(catalog.constellationLines({0, -90}, august).isEmpty());
    QVERIFY(!catalog.loadCatalog(QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.db")))));
    QCOMPARE(catalog.sky(soria, august), objects);
    settings.sync();
    QSettings reopenedSettings(settings.fileName(), QSettings::IniFormat);
    const Astronomy reopened(reopenedSettings);
    QCOMPARE(reopened.catalogName(), catalog.catalogName());
    QCOMPARE(reopened.sky(soria, august), objects);
    QCOMPARE(reopened.constellationLines(soria, august), lines);

    catalog.removeCatalog(QUrl::fromLocalFile(directory.filePath(QStringLiteral("other.stardb"))));
    QCOMPARE(catalog.catalogName(), QStringLiteral("stars.stardb"));
    catalog.removeCatalog(QUrl::fromLocalFile(path));
    QVERIFY(catalog.catalogName().isEmpty());
    QCOMPARE(catalog.sky(soria, august), sky);
    QVERIFY(!settings.contains(QStringLiteral("astronomy/catalogPath")));
    QVERIFY(QFile::remove(path));
    const Astronomy missing(reopenedSettings);
    QVERIFY(missing.catalogName().isEmpty());
    QCOMPARE(missing.sky(soria, august), sky);
}

static void openSkyFromDrawer(QQuickWindow *window, BundledPlugins &plugins,
                              QPointingDevice *&touch, QQuickItem *&page)
{
    auto *action = window->findChild<QObject *>(QStringLiteral("astronomyAction"));
    QVERIFY(action);
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.astronomy"), true));
    QTRY_VERIFY(action->property("visible").toBool());
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    auto *skyMap = sceneItem(drawerContent, QStringLiteral("compactDrawerAction-astronomyAction"));
    QVERIFY(skyMap);
    auto *scroll = skyMap->parentItem();
    while (scroll && !scroll->property("contentY").isValid())
        scroll = scroll->parentItem();
    QVERIFY(scroll);
    touch = QTest::createTouchDevice();
    QString swipeFailure;
    QVERIFY2(swipeDrawerRowIntoView(window, touch, scroll, skyMap, &swipeFailure),
             qPrintable(swipeFailure));
    QVERIFY(skyMap->isVisible() && skyMap->isEnabled());
    const auto skyPoint = sceneCenter(skyMap);
    QVERIFY(QRect(QPoint(), window->size()).contains(skyPoint));
    QTest::touchEvent(window, touch).press(0, skyPoint, window);
    QTest::touchEvent(window, touch).release(0, skyPoint, window);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    waitForLayers(window);

    QTRY_VERIFY((page = sceneItem(window->contentItem(), QStringLiteral("astronomyPage")))
                && page->isVisible());
}

static void checkSkyLabels(QQuickItem *page)
{
    auto *chart = sceneItem(page, QStringLiteral("astronomyChart"));
    QVERIFY(chart);
    QTRY_VERIFY(chart->width() > 0);
    const auto body = [](const QString &name, double azimuth, double altitude) {
        return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("azimuth"), azimuth},
                           {QStringLiteral("altitude"), altitude}};
    };
    // The tight Moon, Mars and Jupiter group over Monaco on 29 December 2026.
    QVERIFY(page->setProperty("sky", QVariantList{
        body(QStringLiteral("Moon"), 114.2, 27.4), body(QStringLiteral("Mars"), 111.5, 35.8),
        body(QStringLiteral("Jupiter"), 122.1, 46.2), body(QStringLiteral("Venus"), 0, 90),
        body(QStringLiteral("Sun"), 0, -1)}));
    QList<QRectF> names;
    QList<QRectF> markers;
    for (const auto &name : {QStringLiteral("Moon"), QStringLiteral("Mars"),
                             QStringLiteral("Jupiter"), QStringLiteral("Venus")}) {
        auto *label = sceneItem(chart, QStringLiteral("astronomyLabel-") + name);
        auto *marker = sceneItem(chart, QStringLiteral("astronomyMarker-") + name);
        QVERIFY(label && marker && marker->isVisible());
        QTRY_VERIFY(label->isVisible() && label->width() > 0 && label->height() > 0);
        QCOMPARE(label->property("text").toString(), name);
        const auto bounds = label->mapRectToItem(chart, label->boundingRect());
        QVERIFY(chart->boundingRect().contains(bounds));
        for (const auto &other : names)
            QVERIFY(!bounds.intersects(other));
        names.append(bounds);
        markers.append(marker->mapRectToItem(chart, marker->boundingRect()));
    }
    for (const auto &bounds : names)
        for (const auto &marker : markers)
            QVERIFY(!bounds.intersects(marker));
    QCOMPARE(markers.last().center(), chart->boundingRect().center());
    QVERIFY(!sceneItem(chart, QStringLiteral("astronomyLabel-Sun")));
    auto *sun = sceneItem(chart, QStringLiteral("astronomyMarker-Sun"));
    QVERIFY(sun && !sun->isVisible());
}

template<typename Tap>
static void followMars(QQuickWindow *window, QQuickItem *page, QPointingDevice *touch,
                       const QDateTime &originalTime, const Tap &tap)
{
    tap(QStringLiteral("astronomyFindObject"));
    auto *search = page->findChild<QObject *>(QStringLiteral("astronomyObjectSearch"));
    QVERIFY(search);
    QTRY_VERIFY(search->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_M, Qt::ShiftModifier);
    QTest::keyClick(window, Qt::Key_A);
    QTest::keyClick(window, Qt::Key_R);
    QTest::keyClick(window, Qt::Key_S);
    auto *searchContent = qobject_cast<QQuickItem *>(search->property("contentItem").value<QObject *>());
    QVERIFY(searchContent);
    QQuickItem *result = nullptr;
    QTRY_VERIFY((result = sceneItem(searchContent, QStringLiteral("astronomyObject-Mars")))
                && result->isVisible());
    const auto point = sceneCenter(result);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(!search->property("visible").toBool());
    QCOMPARE(page->property("selectedName").toString(), QStringLiteral("Mars"));
    auto *selected = sceneItem(page, QStringLiteral("astronomySelectedObject"));
    QVERIFY(selected && selected->isVisible());
    const auto before = selected->property("text").toString();
    QVERIFY(before.startsWith(QStringLiteral("Mars")));
    tap(QStringLiteral("astronomyNextHour"));
    QTRY_COMPARE(page->property("observationTime").toDateTime(), originalTime.addSecs(7200));
    QVERIFY(selected->property("text").toString().startsWith(QStringLiteral("Mars")));
    QVERIFY(selected->property("text").toString() != before);
    saveScreenshot(window, QStringLiteral("phone-astronomy-selection.png"));
}

void AstronomyTest::opensAstronomyWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    Astronomy astronomy(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(
        engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                 {QStringLiteral("astronomy"), QVariant::fromValue(&astronomy)}});
    QVERIFY(window);
    QPointingDevice *touch = nullptr;
    QQuickItem *page = nullptr;
    openSkyFromDrawer(window, plugins, touch, page);
    if (QTest::currentTestFailed())
        return;
    const auto originalTime = page->property("observationTime").toDateTime();
    QVERIFY(originalTime.isValid());
    checkSkyLabels(page);
    if (QTest::currentTestFailed())
        return;
    const auto tap = [&](const QString &name) {
        // Showing and updating the editor can relayout the controls before the next frame.
        window->grabWindow();
        auto *item = sceneItem(page, name);
        QVERIFY2(item && item->isVisible() && item->isEnabled(), qPrintable(name));
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(QStringLiteral("astronomyNextHour"));
    QTRY_COMPARE(page->property("observationTime").toDateTime(), originalTime.addSecs(3600));
    saveScreenshot(window, QStringLiteral("phone-astronomy-sky.png"));

    tap(QStringLiteral("astronomyEditTime"));
    tap(QStringLiteral("astronomyTimeUp-minute"));
    QTRY_COMPARE(page->property("observationTime").toDateTime(), originalTime.addSecs(3900));
    tap(QStringLiteral("astronomyTimeDown-minute"));
    QTRY_COMPARE(page->property("observationTime").toDateTime(), originalTime.addSecs(3600));
    tap(QStringLiteral("astronomyEditTime"));

    followMars(window, page, touch, originalTime, tap);
    if (QTest::currentTestFailed())
        return;
    tap(QStringLiteral("astronomyEclipses"));
    auto *dialog = page->findChild<QObject *>(QStringLiteral("astronomyEclipseDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(page->property("visibleEclipses").toList().size(), 2);
    saveScreenshot(window, QStringLiteral("phone-astronomy-eclipses.png"));
}

void AstronomyTest::selectsSkyObjectsWithKeyboard()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    Astronomy astronomy(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
        {QStringLiteral("astronomy"), QVariant::fromValue(&astronomy)}});
    QVERIFY(window);
    QPointingDevice *touch = nullptr;
    QQuickItem *page = nullptr;
    openSkyFromDrawer(window, plugins, touch, page);
    if (QTest::currentTestFailed())
        return;
    auto *find = sceneItem(page, QStringLiteral("astronomyFindObject"));
    auto *dialog = page->findChild<QObject *>(QStringLiteral("astronomyObjectSearch"));
    QVERIFY(find && dialog);
    const auto point = sceneCenter(find);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *content = dialog->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *query = sceneItem(content, QStringLiteral("astronomyObjectQuery"));
    auto *list = sceneItem(content, QStringLiteral("astronomyObjectResults"));
    QVERIFY(query && list);
    QTRY_VERIFY(query->hasActiveFocus());
    for (auto key : {Qt::Key_M, Qt::Key_A, Qt::Key_R, Qt::Key_Z})
        QTest::keyClick(window, key);
    QTest::keyClick(window, Qt::Key_Backspace);
    QTest::keyClick(window, Qt::Key_S);
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(list->hasActiveFocus());
    QCOMPARE(list->property("currentIndex").toInt(), 0);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(page->property("selectedName").toString(), QStringLiteral("Mars"));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(query->hasActiveFocus());
    QTRY_VERIFY(list->property("count").toInt() > 2);
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(list->hasActiveFocus());
    QCOMPARE(list->property("currentIndex").toInt(), 0);
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(list->property("currentIndex").toInt(), 1);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_COMPARE(list->property("currentIndex").toInt(), 0);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Tab);
    QTRY_VERIFY(list->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
    QTRY_VERIFY(query->hasActiveFocus());
    for (auto key : {Qt::Key_Z, Qt::Key_Z, Qt::Key_Z})
        QTest::keyClick(window, key);
    QTRY_COMPARE(list->property("count").toInt(), 0);
    QTest::keyClick(window, Qt::Key_Down);
    QVERIFY(query->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Return);
    QVERIFY(dialog->property("visible").toBool());
    for (int i = 0; i < 3; ++i)
        QTest::keyClick(window, Qt::Key_Backspace);
    for (auto key : {Qt::Key_M, Qt::Key_A, Qt::Key_R, Qt::Key_S})
        QTest::keyClick(window, key);
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(list->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Enter, Qt::KeypadModifier);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(page->property("selectedName").toString(), QStringLiteral("Mars"));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QQuickItem *mars = nullptr;
    QTRY_VERIFY((mars = sceneItem(content, QStringLiteral("astronomyObject-Mars"))) && mars->isVisible());
    const auto marsPoint = sceneCenter(mars);
    QTest::touchEvent(window, touch).press(0, marsPoint, window);
    QTest::touchEvent(window, touch).release(0, marsPoint, window);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(page->property("selectedName").toString(), QStringLiteral("Mars"));
}

void AstronomyTest::explainsSelectedObjectBelowHorizon()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    Astronomy astronomy(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
        {QStringLiteral("astronomy"), QVariant::fromValue(&astronomy)}});
    QVERIFY(window);
    QPointingDevice *touch = nullptr;
    QQuickItem *page = nullptr;
    openSkyFromDrawer(window, plugins, touch, page);
    if (QTest::currentTestFailed())
        return;
    auto *label = sceneItem(page, QStringLiteral("astronomySelectedObject"));
    QVERIFY(label);
    QVERIFY(page->setProperty("selectedName", QStringLiteral("Mars")));
    const auto setAltitude = [&](double altitude) {
        return page->setProperty("sky", QVariantList{QVariantMap{
            {QStringLiteral("name"), QStringLiteral("Mars")},
            {QStringLiteral("azimuth"), 111.5}, {QStringLiteral("altitude"), altitude}}});
    };
    QVERIFY(setAltitude(-2.5));
    QTRY_VERIFY(label->isVisible());
    QVERIFY(label->property("text").toString().contains(QStringLiteral("Below horizon")));
    auto *marker = sceneItem(page, QStringLiteral("astronomyMarker-Mars"));
    QTRY_VERIFY(marker && !marker->isVisible());
    QVERIFY(setAltitude(0));
    QTRY_VERIFY(!label->property("text").toString().contains(QStringLiteral("Below horizon")));
    QTRY_VERIFY((marker = sceneItem(page, QStringLiteral("astronomyMarker-Mars"))) && marker->isVisible());
    QVERIFY(setAltitude(11.7));
    QTRY_VERIFY(!label->property("text").toString().contains(QStringLiteral("Below horizon")));
    QCOMPARE(page->property("selectedName").toString(), QStringLiteral("Mars"));
    QVERIFY(setAltitude(-0.1));
    QTRY_VERIFY(label->property("text").toString().contains(QStringLiteral("Below horizon")));
    QTRY_VERIFY((marker = sceneItem(page, QStringLiteral("astronomyMarker-Mars"))) && !marker->isVisible());
}

void AstronomyTest::scrollsSkyObjectsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    Astronomy astronomy(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(
        engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                 {QStringLiteral("astronomy"), QVariant::fromValue(&astronomy)}});
    QVERIFY(window);
    QPointingDevice *touch = nullptr;
    QQuickItem *page = nullptr;
    openSkyFromDrawer(window, plugins, touch, page);
    if (QTest::currentTestFailed())
        return;
    auto *find = sceneItem(page, QStringLiteral("astronomyFindObject"));
    QVERIFY(find);
    auto *search = page->findChild<QObject *>(QStringLiteral("astronomyObjectSearch"));
    QVERIFY(search);
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(find);
    QTRY_VERIFY(search->property("opened").toBool());
    window->resize(640, 280);
    auto *content = search->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *list = sceneItem(content, QStringLiteral("astronomyObjectResults"));
    QVERIFY(list);
    QTRY_VERIFY(list->height() > 30 && list->property("contentHeight").toReal() > list->height());
    const auto initialY = list->property("contentY").toReal();
    for (int swipe = 0; swipe < 4; ++swipe) {
        const auto start = list->mapToScene({list->width() * 0.5, list->height() - 10}).toPoint();
        const auto end = list->mapToScene({list->width() * 0.5, 10}).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 10; ++step) {
            QTest::qWait(20);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 10, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTRY_VERIFY(!list->property("moving").toBool());
    }
    QVERIFY(list->property("contentY").toReal() > initialY);
    QQuickItem *neptune = nullptr;
    QTRY_VERIFY((neptune = sceneItem(content, QStringLiteral("astronomyObject-Neptune"))));
    const auto top = neptune->mapToItem(list, {0, 0}).y();
    const auto bottom = neptune->mapToItem(list, {0, neptune->height()}).y();
    QVERIFY(top >= 0 && bottom <= list->height());
    saveScreenshot(window, QStringLiteral("landscape-astronomy-objects.png"));
    tap(neptune);
    QTRY_VERIFY(!search->property("visible").toBool());
    QCOMPARE(page->property("selectedName").toString(), QStringLiteral("Neptune"));
    window->resize(390, 720);
    QTRY_VERIFY(find->isVisible());
    tap(find);
    QTRY_VERIFY(search->property("opened").toBool());
    QTRY_VERIFY((neptune = sceneItem(content, QStringLiteral("astronomyObject-Neptune"))));
    QVERIFY(neptune->mapToItem(list, {0, neptune->height()}).y() <= list->height());
    tap(neptune);
    QTRY_VERIFY(!search->property("visible").toBool());
    QCOMPARE(page->property("selectedName").toString(), QStringLiteral("Neptune"));
}

void AstronomyTest::scrollsEclipsesInLandscape_data()
{
    QTest::addColumn<int>("height");
    QTest::newRow("short") << 220;
    QTest::newRow("regular") << 258;
}

void AstronomyTest::scrollsEclipsesInLandscape()
{
    QFETCH(int, height);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    Astronomy astronomy(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                  {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                  {QStringLiteral("astronomy"), QVariant::fromValue(&astronomy)}});
    QVERIFY(window);
    QPointingDevice *touch = nullptr;
    QQuickItem *page = nullptr;
    openSkyFromDrawer(window, plugins, touch, page);
    if (QTest::currentTestFailed()) return;
    auto *button = sceneItem(page, QStringLiteral("astronomyEclipses"));
    auto *dialog = page->findChild<QObject *>(QStringLiteral("astronomyEclipseDialog"));
    QVERIFY(button && dialog);
    auto tap = [&](QPoint p) {
        QTest::touchEvent(window, touch).press(0, p, window);
        QTest::touchEvent(window, touch).release(0, p, window);
    };
    tap(sceneCenter(button));
    QTRY_VERIFY(dialog->property("opened").toBool());
    const QDateTime stamp(QDate(2026, 8, 12), QTime(18, 30), QTimeZone::UTC);
    const auto event = [&](QString name, double altitude) {
        return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("kind"), QStringLiteral("Partial")},
                           {QStringLiteral("start"), stamp}, {QStringLiteral("peak"), stamp.addSecs(3600)},
                           {QStringLiteral("end"), stamp.addSecs(7200)}, {QStringLiteral("altitude"), altitude}};
    };
    QVERIFY(page->setProperty("visibleEclipses", QVariantList{event(QStringLiteral("First fixture"), 12.3),
                                                              event(QStringLiteral("Second fixture"), 45.6)}));
    window->resize(580, height);
    QTRY_COMPARE(window->height(), height);
    auto *viewport = sceneItem(window->contentItem(), QStringLiteral("astronomyEclipseScroll"));
    QTRY_VERIFY(viewport && viewport->isVisible() && viewport->height() > 25);
    QQuickItem *last = nullptr;
    QTRY_VERIFY((last = sceneItem(window->contentItem(), QStringLiteral("astronomyEclipse-1"))));
    const auto text = last->property("text").toString();
    QVERIFY(text.contains(QStringLiteral("Second fixture")) && text.contains(QStringLiteral("45.6")));
    auto *box = qobject_cast<QQuickItem *>(dialog->property("footer").value<QObject *>());
    QVERIFY(box);
    auto *close = qobject_cast<QQuickItem *>(box->property("standardButton").value<QObject *>());
    Q_UNUSED(close);
    auto *closeItem = box->findChild<QQuickItem *>();
    for (auto *item : box->findChildren<QQuickItem *>())
        if (item->property("text").toString() == QStringLiteral("Close")) closeItem = item;
    QVERIFY(closeItem && closeItem->isVisible());
    const QRectF view = viewport->mapRectToScene(viewport->boundingRect());
    const QPoint start(view.center().x(), view.bottom() - 5), end(view.center().x(), view.top() + 5);
    QVERIFY(view.contains(start) && view.contains(end));
    for (int attempt = 0; attempt < 3; ++attempt) {
        auto gesture = QTest::touchEvent(window, touch, false);
        gesture.press(0, start, window).commit();
        for (int i = 1; i <= 12; ++i) {
            gesture.move(0, start + (end - start) * i / 12, window).commit();
            QTest::qWait(22);
        }
        gesture.release(0, end, window).commit();
        QTest::qWait(500);
    }
    const QRectF lastRect = last->mapRectToScene(last->boundingRect());
    const QRectF closeRect = closeItem->mapRectToScene(closeItem->boundingRect());
    QVERIFY(lastRect.bottom() <= view.bottom() + 1);
    QVERIFY(lastRect.top() >= view.top() - 1);
    QVERIFY(lastRect.bottom() <= closeRect.top());
    QVERIFY(QRectF(QPointF(), QSizeF(window->size())).contains(closeRect));
    tap(sceneCenter(closeItem));
    QTRY_VERIFY(!dialog->property("opened").toBool());
}
