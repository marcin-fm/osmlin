#include <OsmAndCore/QtExtensions.h>

#include "../SmartTrackFolderTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "fixtures/MapDownloadFixtures.h"
#include "tracks/Tracks.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

using namespace MapViewTestSupport;

void SmartTrackFolderTest::localizedTrackResultCounts_data()
{
    QTest::addColumn<QString>("localeName");
    QTest::addColumn<QStringList>("expected");
    QTest::newRow("no-catalog") << QStringLiteral("C")
        << QStringList{QStringLiteral("0 results"), QStringLiteral("1 result"), QStringLiteral("2 results")};
    QTest::newRow("english") << QStringLiteral("en_US")
        << QStringList{QStringLiteral("0 results"), QStringLiteral("1 result"), QStringLiteral("2 results")};
    QTest::newRow("french") << QStringLiteral("fr_FR")
        << QStringList{QStringLiteral("0 résultat"), QStringLiteral("1 résultat"), QStringLiteral("2 résultats")};
    QTest::newRow("german") << QStringLiteral("de_DE")
        << QStringList{QStringLiteral("0 Ergebnisse"), QStringLiteral("1 Ergebnis"), QStringLiteral("2 Ergebnisse")};
    QTest::newRow("arabic") << QStringLiteral("ar_EG")
        << QStringList{QStringLiteral("لا توجد نتائج"), QStringLiteral("نتيجة واحدة"), QStringLiteral("نتيجتان")};
}

void SmartTrackFolderTest::localizedTrackResultCounts()
{
    QFETCH(QString, localeName);
    QFETCH(QStringList, expected);
    const QLocale previousLocale;
    const auto previousDirection = QGuiApplication::layoutDirection();
    const QLocale locale(localeName);
    QLocale::setDefault(locale);
    QGuiApplication::setLayoutDirection(locale.textDirection());
    QTranslator translator;
    struct RestoreLocale {
        QLocale locale;
        Qt::LayoutDirection direction;
        QTranslator *translator;
        ~RestoreLocale() {
            QCoreApplication::removeTranslator(translator);
            QLocale::setDefault(locale);
            QGuiApplication::setLayoutDirection(direction);
        }
    } restore{previousLocale, previousDirection, &translator};
    if (localeName != QStringLiteral("C")) {
        QVERIFY(translator.load(locale, QStringLiteral("osmlin"), QStringLiteral("_"),
                                QStringLiteral(OSMLIN_TEST_TRANSLATIONS)));
        QCoreApplication::installTranslator(&translator);
    }
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.smartFolders()->save({}, "Outdoors", {}));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    QVERIFY(layersReady(window));
    auto *folder = sceneItem(window->contentItem(), QStringLiteral("smartTrackFolder-Outdoors"));
    QTRY_VERIFY(folder && folder->isVisible());
    auto *touch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, touch, folder));
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("trackResultsHeading"));
    QVERIFY(heading);
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    for (int count = 0; count <= 2; ++count) {
        if (count > 0) {
            const auto path = directory.filePath(QStringLiteral("%1.gpx").arg(count));
            QVERIFY(MapDownloadFixtures::writeFile(path, gpx));
            QVERIFY(tracks.importGpx(QUrl::fromLocalFile(path)));
        }
        QTRY_COMPARE(heading->property("text").toString(), expected.at(count));
        for (const int width : {320, 360}) {
            window->resize(width, 720);
            QTRY_COMPARE(window->width(), width);
            QTRY_VERIFY(heading->width() >= heading->implicitWidth());
            QTRY_VERIFY(heading->mapToScene(QPointF(0, 0)).x() >= 0);
            QTRY_VERIFY(heading->mapToScene(QPointF(heading->width(), heading->height())).x()
                        <= window->width());
            auto *filter = sceneItem(window->contentItem(), QStringLiteral("filterTracks"));
            QVERIFY(filter && filter->isVisible());
            QTRY_VERIFY(filter->mapToScene(QPointF(0, 0)).y()
                        >= heading->mapToScene(QPointF(0, heading->height())).y());
        }
    }
}

void SmartTrackFolderTest::boundsLongTrackFolderHeading()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    const QString folder = QStringLiteral("An exceptionally long ordinary track folder name that must remain inside the phone screen and also remain elided at wider landscape sizes instead of overflowing the available content");
    QVERIFY(tracks.createFolder({}, folder));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(
        engine, {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 720},
                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
        MainWindowReady::Exposed);
    QVERIFY(window);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    QVERIFY(layersReady(window));
    auto *page = sceneItem(window->contentItem(), QStringLiteral("tracksPage"));
    QVERIFY(page);
    QVERIFY(page->setProperty("folder", folder));
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("trackResultsHeading"));
    QVERIFY(heading);
    QTRY_VERIFY(heading->isVisible());
    QTRY_VERIFY(heading->property("text").toString().contains(folder));
    const auto originalDirection = QGuiApplication::layoutDirection();
    struct RestoreDirection {
        Qt::LayoutDirection direction;
        ~RestoreDirection() { QGuiApplication::setLayoutDirection(direction); }
    } restoreDirection{originalDirection};
    for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
        QGuiApplication::setLayoutDirection(direction);
        QTRY_COMPARE(QGuiApplication::layoutDirection(), direction);
        for (const int width : {320, 360, 640, 320}) {
            window->resize(width, 720);
            QTRY_COMPARE(window->width(), width);
            auto *flow = heading->parentItem();
            QVERIFY(flow);
            QTRY_VERIFY(qAbs(flow->width() - width) < 1);
            QTRY_VERIFY(qAbs(heading->width() - flow->width()) < 1);
            // Wait for a rendered frame and a second layout turn after the resize.
            QVERIFY(!window->grabWindow().isNull());
            QTest::qWait(100);
            QVERIFY(!window->grabWindow().isNull());
            QCOMPARE(QGuiApplication::layoutDirection(), direction);
            QCOMPARE(window->width(), width);
            QVERIFY(qAbs(flow->width() - width) < 1);
            QVERIFY(qAbs(heading->width() - flow->width()) < 1);
            QTRY_VERIFY(heading->implicitWidth() > heading->width());
            QTRY_VERIFY(heading->mapToScene(QPointF(0, 0)).x() >= 0);
            QTRY_VERIFY(heading->mapToScene(QPointF(heading->width(), heading->height())).x()
                        <= window->width());
            QCOMPARE(heading->property("elide").toInt(), int(Qt::ElideLeft));
            auto *filter = sceneItem(window->contentItem(), QStringLiteral("filterTracks"));
            QVERIFY(filter && filter->isVisible());
            QVERIFY(!heading->mapRectToScene(heading->boundingRect())
                        .intersects(filter->mapRectToScene(filter->boundingRect())));
        }
    }
}
