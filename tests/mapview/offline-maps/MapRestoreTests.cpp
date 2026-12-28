#include "OfflineMapsTest.h"
#include "mapview/TestSupport.h"
#include "map/MapSession.h"
#include "map/MapView.h"

#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void OfflineMapsTest::preservesUnavailableMapsOnRestore()
{
    const auto reopenRoot = qEnvironmentVariable("OSMLIN_MAP_REOPEN_FIXTURE");
    if (!reopenRoot.isEmpty()) {
        QSettings reopened(reopenRoot + "/settings.ini", QSettings::IniFormat);
        QQmlApplicationEngine engine(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *map = engine.rootObjects().constFirst()->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, reopened);
        session.restore({QUrl::fromLocalFile(reopenRoot + "/Managed.obf")});
        const auto missing = reopenRoot + "/External.obf";
        const auto restored = QUrl::fromLocalFile(missing);
        QTRY_VERIFY(map->openedMaps().contains(restored));
        map->deactivateInstalledMap(restored);
        QTRY_VERIFY(!map->openedMaps().contains(restored));
        const auto relative = QDir::current().relativeFilePath(missing);
        const auto dotted = reopenRoot + "/./External.obf";
        QTRY_VERIFY(!reopened.value(QStringLiteral("map/files")).toStringList().contains(relative));
        QVERIFY(!reopened.value(QStringLiteral("map/files")).toStringList().contains(dotted));
        QFile completion(reopenRoot + "/map-reopen-complete");
        QVERIFY2(completion.open(QIODevice::WriteOnly), qPrintable(completion.errorString()));
        QCOMPARE(completion.write("complete"), qint64(8));
        return;
    }
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto missing = directory.filePath(QStringLiteral("External.obf"));
    const auto relative = QDir::current().relativeFilePath(missing);
    const auto dotted = directory.path() + "/./External.obf";
    const QStringList restartFiles{testMap().toLocalFile(), relative, dotted};
    settings.setValue(QStringLiteral("map/files"), restartFiles);
    settings.setValue(QStringLiteral("map/center"), QPointF(24.1, 56.95));
    settings.setValue(QStringLiteral("map/zoom"), 12);
    const auto managed = QUrl::fromLocalFile(directory.filePath(QStringLiteral("Managed.obf")));
    QVERIFY(QFile::copy(testMap().toLocalFile(), managed.toLocalFile()));

    {
        QQmlApplicationEngine engine(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *map = engine.rootObjects().constFirst()->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings);
        session.restore({managed});
        const QList<QUrl> expected{testMap(), managed};
        QTRY_COMPARE(map->openedMaps(), expected);
        QTest::qWait(700);
        QVERIFY(settings.value(QStringLiteral("map/files")).toStringList().contains(relative));
        QVERIFY(settings.value(QStringLiteral("map/files")).toStringList().contains(dotted));
        QVERIFY(QFile::copy(testMap().toLocalFile(), missing));
        const auto restored = QUrl::fromLocalFile(missing);
        map->openMaps({testMap(), managed, restored});
        QTRY_VERIFY(map->openedMaps().contains(restored));
        map->deactivateInstalledMap(restored);
        QTRY_VERIFY(!map->openedMaps().contains(restored));
        QTRY_VERIFY(!settings.value(QStringLiteral("map/files")).toStringList().contains(relative));
        QVERIFY(!settings.value(QStringLiteral("map/files")).toStringList().contains(dotted));
    }
    // Seed the restart only after the session has completed its final save.
    settings.setValue(QStringLiteral("map/files"), restartFiles);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    QVERIFY(QFile::copy(settings.fileName(), directory.filePath(QStringLiteral("persisted.ini"))));
    QCOMPARE(QSettings(directory.filePath(QStringLiteral("persisted.ini")), QSettings::IniFormat)
                 .value(QStringLiteral("map/files")).toStringList(), restartFiles);
    QProcess child;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("OSMLIN_MAP_REOPEN_FIXTURE"), directory.path());
    child.setProcessEnvironment(environment);
    QVERIFY(restartCurrentCase(child, directory.filePath(QStringLiteral("map-reopen-complete"))));
}

void OfflineMapsTest::includesManagedMapsOnRestore()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto managed = QUrl::fromLocalFile(directory.filePath(QStringLiteral("Managed.obf")));
    QVERIFY(QFile::copy(testMap().toLocalFile(), managed.toLocalFile()));
    settings.setValue(QStringLiteral("map/files"), QStringList{testMap().toLocalFile()});
    const QPointF center(24.1, 56.95);
    settings.setValue(QStringLiteral("map/center"), center);
    settings.setValue(QStringLiteral("map/zoom"), 12);

    QQmlApplicationEngine engine(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *map = engine.rootObjects().constFirst()->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings);
    session.restore({managed});
    const QList<QUrl> expected{testMap(), managed};
    QTRY_COMPARE(map->openedMaps(), expected);
    QTRY_COMPARE(map->zoom(), 12.0f);
    QVERIFY(QLineF(map->center(), center).length() < 0.00001);
}
