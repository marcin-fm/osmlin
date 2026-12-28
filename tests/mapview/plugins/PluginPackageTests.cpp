#include <OsmAndCore/QtExtensions.h>

#include "mapview/plugins/PluginTest.h"
#include "mapview/plugins/PluginPackageTestSupport.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapView.h"
#include "map/MapStyles.h"
#include "plugins/PluginPackages.h"

#include <QDir>
#include <QFile>
#include <QLocale>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace PluginPackageTestSupport;

namespace {
const auto packageManifest = QByteArrayLiteral(
    R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.poi","version":2,)"
    R"("name":{"":"Offline points","de":"Offline-Punkte"},)"
    R"("description":{"":"A <b>sample</b> package."},"regionsJson":[]},)"
    R"({"type":"FILE","pluginId":"example.poi","subtype":"other","file":"/styles/source.txt"}]})");
}

static QByteArray androidPackageArchive()
{
    return MapDownloadFixtures::archiveBytes({{"bundle.osf/items.json", packageManifest},
                                                           {"bundle.osf/styles/source.txt", "Android resource"}});
}

static void checkExportedPackage(PluginPackages &restored, const QString &key,
                                 const QString &source, const QByteArray &archive)
{
    QFile input(source);
    QVERIFY(restored.exportPackage(key, QUrl::fromLocalFile(source)));
    QVERIFY(input.open(QIODevice::ReadOnly));
    QCOMPARE(input.readAll(), archive);
    input.close();
}

void PluginTest::storesAndroidPluginPackages()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.osf"));
    const auto storage = directory.filePath(QStringLiteral("packages"));
    const auto archive = androidPackageArchive();
    QVERIFY(!archive.isEmpty());
    QVERIFY(writeBytes(source, archive));
    const auto originalLocale = QLocale();
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(originalLocale); });
    QLocale::setDefault(QLocale(QStringLiteral("de_DE")));
    QString key;
    {
        PluginPackages plugins(storage);
        QSignalSpy changes(&plugins, &PluginPackages::packagesChanged);
        QVERIFY2(plugins.importPackage(QUrl::fromLocalFile(source)), qPrintable(plugins.error()));
        QCOMPARE(changes.size(), 1);
        QCOMPARE(plugins.packages().size(), 1);
        const auto package = plugins.packages().first().toMap();
        QCOMPARE(package.value(QStringLiteral("name")).toString(), QStringLiteral("Offline-Punkte"));
        QCOMPARE(package.value(QStringLiteral("description")).toString(), QStringLiteral("A <b>sample</b> package."));
        key = package.value(QStringLiteral("key")).toString();
        QVERIFY(!key.isEmpty());
        QVERIFY(!plugins.importPackage(QUrl::fromLocalFile(source)));
        QVERIFY(!plugins.error().isEmpty());
        QVERIFY(!plugins.exportPackage(key, QUrl::fromLocalFile(QDir(storage).filePath(key))));
        QCOMPARE(changes.size(), 1);
        QVERIFY(QFile::remove(source));
        QVERIFY(!QFile::exists(QDir(storage).filePath(QStringLiteral("styles/source.txt"))));
    }

    QLocale::setDefault(QLocale::c());
    PluginPackages restored(storage);
    QCOMPARE(restored.packages().size(), 1);
    QCOMPARE(restored.packages().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Offline points"));
    checkExportedPackage(restored, key, source, archive);
    if (QTest::currentTestFailed())
        return;
    const auto invalid = directory.filePath(QStringLiteral("invalid.osf"));
    QVERIFY(writeBytes(invalid, QByteArrayLiteral("not a package")));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(invalid)));
    checkExportedPackage(restored, key, source, archive);
    if (QTest::currentTestFailed())
        return;
    auto updatedManifest = packageManifest;
    updatedManifest.replace("Offline points", "Updated points");
    const auto updated = MapDownloadFixtures::archiveBytes({{"items.json", updatedManifest}});
    QVERIFY(writeBytes(invalid, updated));
    QVERIFY(restored.updatePackage(key, QUrl::fromLocalFile(invalid)));
    QCOMPARE(restored.packages().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Updated points"));
    QCOMPARE(PluginPackages(storage).packages().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Updated points"));
    QVERIFY(!restored.removePackage(QStringLiteral("../source.osf")));
    QVERIFY(restored.removePackage(key));
    QVERIFY(restored.error().isEmpty());
    QVERIFY(PluginPackages(storage).packages().isEmpty());
}

void PluginTest::preservesForwardPluginResourceOwners()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto manifest = QByteArrayLiteral(
        R"({"version":3,"items":[)"
        R"({"type":"PROFILE","pluginId":"unknown.owner"},)"
        R"({"type":"PROFILE","pluginId":"example.beta","appMode":{"stringKey":"winter_bike"}},)"
        R"({"type":"DOWNLOADS","pluginId":"example.alpha","items":[{"path":"maps"}]},)"
        R"({"type":"QUICK_ACTIONS","pluginId":"example.zeta","items":[]},)"
        R"({"type":"PLUGIN","pluginId":"example.zeta"},)"
        R"({"type":"PLUGIN","pluginId":"example.alpha"},)"
        R"({"type":"PLUGIN","pluginId":"example.beta"}]})");
    const auto archive = MapDownloadFixtures::archiveBytes({{"items.json", manifest}});
    QVERIFY(!archive.isEmpty());
    const auto file = directory.filePath(QStringLiteral("owners.osf"));
    QVERIFY(writeBytes(file, archive));

    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    QVERIFY2(packages.importPackage(QUrl::fromLocalFile(file)), qPrintable(packages.error()));
    const auto imported = packages.packages();
    QCOMPARE(imported.size(), 1);
    const auto package = imported.first().toMap();
    const auto styles = package.value(QStringLiteral("stylePlugins")).toList();
    QCOMPARE(styles.size(), 3);

    const auto zeta = styles.at(0).toMap();
    QCOMPARE(zeta.value(QStringLiteral("id")).toString(), QStringLiteral("example.zeta"));
    QVERIFY(zeta.value(QStringLiteral("hasQuickActions")).toBool());
    QVERIFY(!zeta.value(QStringLiteral("hasDownloads")).toBool());
    QVERIFY(!zeta.value(QStringLiteral("hasProfiles")).toBool());

    const auto alpha = styles.at(1).toMap();
    QCOMPARE(alpha.value(QStringLiteral("id")).toString(), QStringLiteral("example.alpha"));
    QVERIFY(!alpha.value(QStringLiteral("hasQuickActions")).toBool());
    QVERIFY(alpha.value(QStringLiteral("hasDownloads")).toBool());
    QVERIFY(!alpha.value(QStringLiteral("hasProfiles")).toBool());

    const auto beta = styles.at(2).toMap();
    QCOMPARE(beta.value(QStringLiteral("id")).toString(), QStringLiteral("example.beta"));
    QVERIFY(beta.value(QStringLiteral("hasProfiles")).toBool());
    QVERIFY(!beta.value(QStringLiteral("hasQuickActions")).toBool());
    QVERIFY(!beta.value(QStringLiteral("hasDownloads")).toBool());
}

static void writeStylePackage(const QString &file)
{
    const auto archive = MapDownloadFixtures::archiveBytes({
        {"bundle.osf/items.json", renderManifest},
        {"bundle.osf/rendering/valley.render.xml", valleyStyle},
        {"bundle.osf/resources/ridge.render.xml", ridgeStyle},
        {"bundle.osf/rendering/unowned.render.xml", valleyStyle}
    });
    QVERIFY(writeBytes(file, archive));
}

static void writePersonalStyles(const QUrl &duplicate, const QUrl &dependent, const QUrl &independent)
{
    QVERIFY(writeBytes(duplicate.toLocalFile(), valleyStyle));
    QVERIFY(writeBytes(dependent.toLocalFile(), ridgeStyle));
    QVERIFY(writeBytes(independent.toLocalFile(), valleyStyle));
}

void PluginTest::activatesAndroidPluginStyles()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto storage = directory.filePath(QStringLiteral("packages"));
    const auto styles = directory.filePath(QStringLiteral("styles"));
    const auto file = directory.filePath(QStringLiteral("valley.osf"));
    const auto duplicate = QUrl::fromLocalFile(directory.filePath(QStringLiteral("valley.render.xml")));
    const auto dependent = QUrl::fromLocalFile(directory.filePath(QStringLiteral("manual.render.xml")));
    const auto independent = QUrl::fromLocalFile(directory.filePath(QStringLiteral("local.render.xml")));
    writeStylePackage(file);
    if (QTest::currentTestFailed())
        return;
    writePersonalStyles(duplicate, dependent, independent);
    if (QTest::currentTestFailed())
        return;
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("example.styles");
    const auto valley = QStringLiteral("valley");
    const auto ridge = QStringLiteral("ridge");
    QString key;
    {
        MapView map;
        map.setMapStyleDirectory(styles);
        PluginPackages packages(storage);
        packages.restoreEnabledStyles(map, settings);
        QVERIFY(packages.importPackage(QUrl::fromLocalFile(file)));
        key = packages.packages().first().toMap().value(QStringLiteral("key")).toString();
        QVERIFY(!map.setMapAppearance(valley, 140, 115));
        QCOMPARE(map.importMapStyle(independent), QStringLiteral("local"));
        QVERIFY2(packages.setStylePluginEnabled(id, true), qPrintable(packages.error()));
        QVERIFY(map.setMapAppearance(ridge, 140, 115));
        const auto installed = styles + QStringLiteral("/local.render.xml");
        QFile installedBeforeFailure(installed);
        QVERIFY(installedBeforeFailure.open(QIODevice::ReadOnly));
        const auto installedBytesBeforeFailure = installedBeforeFailure.readAll();
        installedBeforeFailure.close();
        // Failed operations that collide with installed plugin styles must not
        // overwrite the independently imported user style on disk.
        QVERIFY(map.importMapStyle(duplicate).isEmpty());
        QFile installedAfterFailure(installed);
        QVERIFY(installedAfterFailure.open(QIODevice::ReadOnly));
        QCOMPARE(installedAfterFailure.readAll(), installedBytesBeforeFailure);
        QVERIFY(!map.setMapAppearance(QStringLiteral("unowned"), 140, 115));
        QVERIFY(!map.isExternalMapStyle(valley));
        QVERIFY(!map.removeMapStyle(valley));
        QVERIFY(map.importMapStyle(duplicate).isEmpty());
        QVERIFY(map.importMapStyle(dependent).isEmpty());
        QVERIFY(!packages.removePackage(key));
        QVERIFY(!packages.updatePackage(key, QUrl::fromLocalFile(file)));
        QVERIFY(map.setMapAppearance(ridge, 140, 115));
        QVERIFY(settings.value(QStringLiteral("plugins/customRendering")).toStringList().contains(id));
        QCOMPARE(QDir(styles).entryList(QDir::Files), QStringList{QStringLiteral("local.render.xml")});
    }

    MapView map;
    map.setMapStyleDirectory(styles);
    PluginPackages restored(storage);
    restored.restoreEnabledStyles(map, settings);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QVERIFY(map.setMapAppearance(ridge, 140, 115));
    QVERIFY(restored.setStylePluginEnabled(id, false));
    QCOMPARE(map.mapStyle(), QStringLiteral("default"));
    QCOMPARE(map.mapMagnifier(), 140);
    QCOMPARE(map.mapTextScale(), 115);
    QVERIFY(!map.setMapAppearance(ridge, 140, 115));
    const auto brokenUpdate = directory.filePath(QStringLiteral("broken-update.osf"));
    QVERIFY(writeBytes(brokenUpdate, MapDownloadFixtures::archiveBytes({{"items.json", renderManifest},
        {"rendering/valley.render.xml", valleyStyle}})));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(brokenUpdate)));
    QVERIFY(writeBytes(brokenUpdate, MapDownloadFixtures::archiveBytes({{"items.json",
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.styles"}]})"}})));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(brokenUpdate)));
    QVERIFY(restored.setStylePluginEnabled(id, true));
    QVERIFY(map.setMapAppearance(ridge, 140, 115));
    QVERIFY(restored.setStylePluginEnabled(id, false));
    QVERIFY(restored.updatePackage(key, QUrl::fromLocalFile(file)));
    QVERIFY(restored.setStylePluginEnabled(id, true));
    QVERIFY(map.setMapAppearance(ridge, 140, 115));
    QVERIFY(restored.setStylePluginEnabled(id, false));
    QCOMPARE(map.importMapStyle(duplicate), valley);
    // A replacement may not take over a personal style with the same ID.
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(file)));
    QVERIFY(!restored.setStylePluginEnabled(id, true));
    QVERIFY(!map.setMapAppearance(ridge, 140, 115));
    QVERIFY(map.isExternalMapStyle(valley));
    QVERIFY(restored.removePackage(key));
    QVERIFY(restored.packages().isEmpty());
}

void PluginTest::rejectsUnusablePluginStyles_data()
{
    QTest::addColumn<QByteArray>("archive");
    using MapDownloadFixtures::archiveBytes;
    QTest::newRow("missing") << archiveBytes({{"items.json", renderManifest},
                                               {"rendering/valley.render.xml", valleyStyle}});
    QTest::newRow("invalid") << archiveBytes({{"items.json", renderManifest},
                                               {"rendering/valley.render.xml", valleyStyle},
                                               {"resources/ridge.render.xml", "<broken/>"}});
    QTest::newRow("oversized") << archiveBytes({{"items.json", renderManifest},
                                                 {"rendering/valley.render.xml", valleyStyle},
                                                 {"resources/ridge.render.xml", QByteArray(MapStyles::maxStyleBytes + 1, ' ')}});
    auto collision = renderManifest;
    collision.replace("resources/ridge.render.xml", "resources/VALLEY.render.xml");
    QTest::newRow("duplicate-name") << archiveBytes({{"items.json", collision},
                                                     {"rendering/valley.render.xml", valleyStyle},
                                                     {"resources/VALLEY.render.xml", valleyStyle}});
}

void PluginTest::rejectsUnusablePluginStyles()
{
    QFETCH(QByteArray, archive);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = directory.filePath(QStringLiteral("invalid.osf"));
    QVERIFY(!archive.isEmpty());
    QVERIFY(writeBytes(file, archive));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapView map;
    map.setMapStyleDirectory(directory.filePath(QStringLiteral("styles")));
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    packages.restoreEnabledStyles(map, settings);
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(file)));
    QVERIFY(!packages.setStylePluginEnabled(QStringLiteral("example.styles"), true));
    QVERIFY(!packages.error().isEmpty());
    QVERIFY(!map.setMapAppearance(QStringLiteral("valley"), 100, 100));
    QVERIFY(settings.allKeys().isEmpty());
}

void PluginTest::rejectsMalformedPluginPackages_data()
{
    QTest::addColumn<QByteArray>("archive");
    using MapDownloadFixtures::archiveBytes;
    QTest::newRow("non-zip") << QByteArray("not a ZIP");
    QTest::newRow("no-plugin") << archiveBytes({{"items.json", R"({"version":3,"items":[{"type":"GPX"}]})"}});
    QTest::newRow("duplicate-plugin") << archiveBytes({{"items.json",
        R"({"items":[{"type":"PLUGIN","pluginId":"duplicate"},{"type":"PLUGIN","pluginId":"duplicate"}]})"}});
    QTest::newRow("future-version") << archiveBytes({{"items.json",
        R"({"version":4,"items":[{"type":"PLUGIN","pluginId":"example"}]})"}});
    QTest::newRow("invalid-id") << archiveBytes({{"items.json",
        R"({"items":[{"type":"PLUGIN","pluginId":"../example"}]})"}});
    QTest::newRow("bad-entry-path") << archiveBytes({{"items.json", packageManifest}, {"../outside.txt", "outside"}});
    QTest::newRow("aliased-manifest") << archiveBytes({{"items.json", packageManifest}, {"/items.json", packageManifest}});
}

void PluginTest::rejectsMalformedPluginPackages()
{
    QFETCH(QByteArray, archive);
    QVERIFY(!archive.isEmpty());
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("invalid.osf")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(archive), archive.size());
    file.close();
    const auto storage = directory.filePath(QStringLiteral("packages"));
    PluginPackages plugins(storage);
    QVERIFY(!plugins.importPackage(QUrl::fromLocalFile(file.fileName())));
    QVERIFY(!plugins.error().isEmpty());
    QVERIFY(plugins.packages().isEmpty());
    QVERIFY(QDir(storage).entryList(QDir::Files | QDir::Hidden).isEmpty());
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("outside.txt"))));
}
