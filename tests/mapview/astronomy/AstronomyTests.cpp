#include "MapViewTest.h"

#include "astronomy/Astronomy.h"
#include "plugins/BundledPlugins.h"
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

void MapViewTest::calculatesSkyAndEclipses()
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

void MapViewTest::opensAstronomyWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    Astronomy astronomy(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("astronomy"), QVariant::fromValue(&astronomy)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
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
    auto *touch = QTest::createTouchDevice();
    const auto rowInView = [&] {
        return scroll->contains(skyMap->mapToItem(scroll, skyMap->boundingRect().center()));
    };
    const auto swipeStart = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.8}).toPoint();
    const auto swipeEnd = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.2}).toPoint();
    for (int attempt = 0; attempt < 8 && !rowInView(); ++attempt) {
        QTest::touchEvent(window, touch).press(0, swipeStart, window);
        for (int step = 1; step <= 6; ++step) {
            QTest::qWait(16);
            QTest::touchEvent(window, touch).move(0, swipeStart + (swipeEnd - swipeStart) * step / 6, window);
        }
        QTest::touchEvent(window, touch).release(0, swipeEnd, window);
        QTRY_VERIFY(!scroll->property("moving").toBool());
    }
    QVERIFY(rowInView());
    QVERIFY(skyMap->isVisible() && skyMap->isEnabled());
    const auto skyPoint = sceneCenter(skyMap);
    QVERIFY(QRect(QPoint(), window->size()).contains(skyPoint));
    QTest::touchEvent(window, touch).press(0, skyPoint, window);
    QTest::touchEvent(window, touch).release(0, skyPoint, window);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    waitForLayers(window);

    QQuickItem *page = nullptr;
    QTRY_VERIFY((page = sceneItem(window->contentItem(), QStringLiteral("astronomyPage")))
                && page->isVisible());
    const auto originalTime = page->property("observationTime").toDateTime();
    QVERIFY(originalTime.isValid());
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

    tap(QStringLiteral("astronomyEclipses"));
    auto *dialog = page->findChild<QObject *>(QStringLiteral("astronomyEclipseDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(page->property("visibleEclipses").toList().size(), 2);
    saveScreenshot(window, QStringLiteral("phone-astronomy-eclipses.png"));
}
