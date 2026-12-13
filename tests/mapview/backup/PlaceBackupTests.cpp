#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/PlaceBackup.h"
#include "search/SearchHistory.h"
#include "search/NavigationHistoryRecorder.h"
#include "fixtures/MapDownloadFixtures.h"
#include "backup/OsfArchive.h"
#include "routing/RoutePlanner.h"

#include <QAccessible>
#include <QByteArray>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPromise>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSaveFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <QThread>

#include <algorithm>
#include <memory>
#include <thread>

using namespace MapViewTestSupport;

void MapViewTest::preservesNamedTargetAfterEmptyLookup()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    const auto path = directory.filePath("navigation.json");
    SearchHistory history(path, &settings, nullptr, SearchHistory::Source::Navigation);
    RoutePlanner planner;
    QList<NavigationHistoryRecorder::Completion> callbacks;
    NavigationHistoryRecorder recorder(&planner, &history,
        [&callbacks](const QPointF &, NavigationHistoryRecorder::Completion complete) {
            callbacks.append(std::move(complete));
        });
    const QPointF point(24.1, 56.9);
    planner.beginTo(point, {});
    QCOMPARE(callbacks.size(), 1);
    QCOMPARE(history.count(), 0);
    planner.beginTo(point, {}, QStringLiteral("Selected favorite"));
    QCOMPARE(callbacks.size(), 1);
    QCOMPARE(history.count(), 1);
    callbacks.first()(QStringLiteral(""));
    SearchHistory reopened(path, &settings, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(reopened.count(), 1);
    const auto named = reopened.matching(QStringLiteral("Selected favorite"));
    QCOMPARE(named.size(), 1);
    QCOMPARE(named.first().toMap().value(QStringLiteral("location")).toPointF(), point);
    QCOMPARE(reopened.backupEntries().at(0).toObject().value("pointDescription").toString(),
             QStringLiteral("location#Selected favorite"));
}

void MapViewTest::defersNavigationHistoryAddress()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    SearchHistory history(directory.filePath("navigation.json"), &settings, nullptr,
                          SearchHistory::Source::Navigation);
    RoutePlanner planner;
    QList<NavigationHistoryRecorder::Completion> callbacks;
    NavigationHistoryRecorder recorder(&planner, &history,
        [&callbacks](const QPointF &, NavigationHistoryRecorder::Completion callback) {
            callbacks.append(std::move(callback));
        });
    const QPointF first(24.1, 56.9), second(24.2, 57.0);
    planner.beginTo(first, {});
    QCOMPARE(callbacks.size(), 1);
    QCOMPARE(history.count(), 0);
    planner.beginTo(second, {});
    QCOMPARE(callbacks.size(), 2);
    callbacks[0](QStringLiteral("Obsolete"));
    QCOMPARE(history.count(), 0);
    callbacks[1](QStringLiteral("Second"));
    QCOMPARE(history.count(), 1);
    callbacks[1](QStringLiteral("Repeated completion"));
    QCOMPARE(history.count(), 1);
    QCOMPARE(history.data(history.index(0), Qt::UserRole + 1).toString(), QStringLiteral("Second"));

    planner.beginTo(first, {});
    planner.clear();
    planner.beginTo(first, {});
    QCOMPARE(callbacks.size(), 4);
    callbacks[2](QStringLiteral("Removed"));
    QCOMPARE(history.count(), 1);
    callbacks[3](QStringLiteral("First"));
    QCOMPARE(history.count(), 2);

    planner.beginTo(second, {});
    history.setEnabled(false);
    history.setEnabled(true);
    callbacks[4](QStringLiteral("Disabled"));
    QCOMPARE(history.count(), 2);
    planner.beginTo(second, {}, QStringLiteral("  Selected name  "));
    QCOMPARE(callbacks.size(), 5);
    QCOMPARE(history.matching(QStringLiteral("Selected name")).size(), 1);
    planner.beginTo(second, {});
    callbacks[5](QString());
    QCOMPARE(history.matching(QStringLiteral("57.00000, 24.20000")).size(), 1);
    planner.beginTo(first, {});
    QVERIFY(planner.quickActionPoint(second, 3));
    QCOMPARE(callbacks.size(), 8);
    planner.removeStop(0);
    callbacks[7](QStringLiteral("Removed stop"));
    QCOMPARE(history.count(), 4);
    callbacks[6](QStringLiteral("Retained destination"));
    QCOMPARE(history.count(), 5);
    SearchHistory reopened(directory.filePath("navigation.json"), &settings, nullptr,
                           SearchHistory::Source::Navigation);
    QCOMPARE(reopened.count(), 5);

    planner.beginTo(first, {});
    planner.beginTo(first, {}, QStringLiteral("Replacement name"));
    QCOMPARE(callbacks.size(), 9);
    callbacks[8](QStringLiteral("Superseded lookup"));
    QCOMPARE(history.matching(QStringLiteral("Replacement name")).size(), 1);
    QVERIFY(history.matching(QStringLiteral("Superseded lookup")).isEmpty());
    SearchHistory reopenedReplacement(directory.filePath("navigation.json"), &settings, nullptr,
                                      SearchHistory::Source::Navigation);
    const auto replacementMatches = reopenedReplacement.matching(QStringLiteral("Replacement name"));
    QCOMPARE(replacementMatches.size(), 1);
    QCOMPARE(replacementMatches.first().toMap().value(QStringLiteral("location")).toPointF(), first);
    QVERIFY(reopenedReplacement.matching(QStringLiteral("Superseded lookup")).isEmpty());

    // Complete the replacement first, then deliver the old target's late lookup.
    SearchHistory changedHistory(directory.filePath("changed-target.json"), &settings, nullptr,
                                 SearchHistory::Source::Navigation);
    RoutePlanner changedPlanner;
    QList<NavigationHistoryRecorder::Completion> changedCallbacks;
    NavigationHistoryRecorder changedRecorder(&changedPlanner, &changedHistory,
        [&changedCallbacks](const QPointF &, NavigationHistoryRecorder::Completion complete) {
            changedCallbacks.append(std::move(complete));
        });
    changedPlanner.beginTo(first, {});
    changedPlanner.beginTo(second, {});
    QCOMPARE(changedCallbacks.size(), 2);
    changedCallbacks[1](QStringLiteral("Current target address"));
    changedCallbacks[0](QStringLiteral("Stale target address"));
    const auto current = changedHistory.matching(QStringLiteral("Current target address"));
    QCOMPARE(current.size(), 1);
    QCOMPARE(current.first().toMap().value(QStringLiteral("location")).toPointF(), second);
    QVERIFY(changedHistory.matching(QStringLiteral("Stale target address")).isEmpty());
    SearchHistory reopenedChanged(directory.filePath("changed-target.json"), &settings, nullptr,
                                  SearchHistory::Source::Navigation);
    const auto reopenedCurrent = reopenedChanged.matching(QStringLiteral("Current target address"));
    QCOMPARE(reopenedCurrent.size(), 1);
    QCOMPARE(reopenedCurrent.first().toMap().value(QStringLiteral("location")).toPointF(), second);
    QVERIFY(reopenedChanged.matching(QStringLiteral("Stale target address")).isEmpty());

    RoutePlanner draftPlanner;
    NavigationHistoryRecorder draftRecorder(&draftPlanner, &history,
        [](const QPointF &, NavigationHistoryRecorder::Completion complete) {
            complete(QStringLiteral("Resolved immediately"));
        });
    draftPlanner.beginTo(first, {}, QStringLiteral("Original destination"));
    draftPlanner.beginStopEdit();
    QVERIFY(draftPlanner.replaceDraftEndpoint(second, false));
    QVERIFY(draftPlanner.applyStopEdit());
    QCOMPARE(history.matching(QStringLiteral("Resolved immediately")).size(), 1);

    SearchHistory blocked(directory.filePath("blocked.json"), &settings, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(QDir().mkdir(directory.filePath("blocked.json")));
    RoutePlanner otherPlanner;
    NavigationHistoryRecorder::Completion failedSave;
    NavigationHistoryRecorder otherRecorder(&otherPlanner, &blocked,
        [&failedSave](const QPointF &, NavigationHistoryRecorder::Completion callback) {
            failedSave = std::move(callback);
        });
    otherPlanner.beginTo(first, {});
    QVERIFY(bool(failedSave));
    failedSave(QStringLiteral("Cannot save"));
    QCOMPARE(blocked.count(), 0);
    QVERIFY(!blocked.error().isEmpty());
    otherPlanner.beginTo(second, {});
    failedSave(QString());
    QCOMPARE(blocked.count(), 0);
    QVERIFY(!blocked.error().isEmpty());

    NavigationHistoryRecorder::Completion afterDestruction;
    {
        RoutePlanner temporaryPlanner;
        NavigationHistoryRecorder temporaryRecorder(&temporaryPlanner, &history,
            [&afterDestruction](const QPointF &, NavigationHistoryRecorder::Completion callback) {
                afterDestruction = std::move(callback);
            });
        temporaryPlanner.beginTo(first, {});
    }
    QVERIFY(bool(afterDestruction));
    afterDestruction(QStringLiteral("Destroyed"));
    QVERIFY(history.matching(QStringLiteral("Destroyed")).isEmpty());

    NavigationHistoryRecorder::Completion afterPlannerDestruction;
    {
        auto temporaryPlanner = std::make_unique<RoutePlanner>();
        NavigationHistoryRecorder recorderOutlivingPlanner(temporaryPlanner.get(), &history,
            [&afterPlannerDestruction](const QPointF &, NavigationHistoryRecorder::Completion callback) {
                afterPlannerDestruction = std::move(callback);
            });
        temporaryPlanner->beginTo(first, {});
        temporaryPlanner.reset();
        QVERIFY(bool(afterPlannerDestruction));
        afterPlannerDestruction(QStringLiteral("Destroyed planner"));
        QVERIFY(history.matching(QStringLiteral("Destroyed planner")).isEmpty());
    }

    SearchHistory unnamed(directory.filePath("unnamed.json"), &settings, nullptr,
                          SearchHistory::Source::Navigation);
    RoutePlanner unnamedPlanner;
    NavigationHistoryRecorder::Completion completeUnnamed;
    NavigationHistoryRecorder unnamedRecorder(&unnamedPlanner, &unnamed,
        [&completeUnnamed](const QPointF &, NavigationHistoryRecorder::Completion callback) {
            completeUnnamed = std::move(callback);
        });
    unnamedPlanner.beginTo(first, {});
    QVERIFY(bool(completeUnnamed));
    completeUnnamed(QString());
    QCOMPARE(unnamed.count(), 1);
    QCOMPARE(unnamed.data(unnamed.index(0), Qt::UserRole + 1).toString(),
             QStringLiteral("56.90000, 24.10000"));
    QCOMPARE(unnamed.backupEntries().at(0).toObject().value("pointDescription").toString(),
             QStringLiteral("location#"));
    unnamedPlanner.beginTo(first, {});
    completeUnnamed(QString());
    QCOMPARE(unnamed.count(), 1);
    SearchHistory reopenedUnnamed(directory.filePath("unnamed.json"), &settings, nullptr,
                                  SearchHistory::Source::Navigation);
    QCOMPARE(reopenedUnnamed.count(), 1);
    QCOMPARE(reopenedUnnamed.backupEntries().at(0).toObject().value("pointDescription").toString(),
             QStringLiteral("location#"));

    SearchHistory importedUnnamed(directory.filePath("imported-unnamed.json"), &settings, nullptr,
                                  SearchHistory::Source::Navigation);
    auto importedEntry = reopenedUnnamed.backupEntries().at(0).toObject();
    importedEntry.remove("displayName");
    QVERIFY(importedUnnamed.importBackup(QJsonArray{importedEntry}));
    RoutePlanner importedPlanner;
    NavigationHistoryRecorder importedRecorder(&importedPlanner, &importedUnnamed,
        [](const QPointF &, NavigationHistoryRecorder::Completion callback) { callback(QString()); });
    importedPlanner.beginTo(first, {});
    QCOMPARE(importedUnnamed.count(), 1);
    QCOMPARE(importedUnnamed.data(importedUnnamed.index(0), Qt::UserRole + 1).toString(),
             QStringLiteral("56.90000, 24.10000"));
    QCOMPARE(importedUnnamed.backupEntries().at(0).toObject().value("pointDescription").toString(),
             QStringLiteral("location#"));
    const auto importedBeforeInvalid = importedUnnamed.backupEntries();
    auto invalidUnnamed = importedEntry;
    invalidUnnamed.insert("latitude", 1000);
    QVERIFY(!importedUnnamed.importBackup(QJsonArray{invalidUnnamed}));
    QCOMPARE(importedUnnamed.backupEntries(), importedBeforeInvalid);
    SearchHistory afterInvalid(directory.filePath("imported-unnamed.json"), &settings, nullptr,
                               SearchHistory::Source::Navigation);
    QCOMPARE(afterInvalid.backupEntries(), importedBeforeInvalid);
    QVERIFY(!blocked.importBackup(QJsonArray{importedEntry}));
    QCOMPARE(blocked.count(), 0);
}

namespace {
class ArchiveInput : public QIODevice
{
public:
    ArchiveInput(QByteArray bytes, qint64 advertised, bool sequential = false)
        : m_bytes(std::move(bytes)), m_advertised(advertised), m_sequential(sequential)
    {
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    qint64 size() const override { return m_advertised; }
    bool isSequential() const override { return m_sequential; }
protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const auto count = std::min({maxSize, qint64(3), qint64(m_bytes.size()) - m_offset});
        if (count > 0) {
            std::copy_n(m_bytes.constData() + m_offset, count, data);
            m_offset += count;
        }
        return count;
    }
    qint64 writeData(const char *, qint64) override { return -1; }
private:
    QByteArray m_bytes;
    qint64 m_advertised;
    qint64 m_offset = 0;
    bool m_sequential;
};

class ChangingArchiveFile : public QFile
{
public:
    ChangingArchiveFile(const QString &path, bool grow) : QFile(path), m_grow(grow) {}
    bool changed() const { return m_changed; }
protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        const auto count = QFile::readData(data, std::min(maxSize, qint64(3)));
        if (count > 0 && !m_attempted) {
            m_attempted = true;
            QFile other(fileName());
            if (other.open(QIODevice::ReadWrite)) {
                if (m_grow)
                    m_changed = other.seek(other.size()) && other.write("ghi", 3) == 3 && other.flush();
                else
                    m_changed = other.resize(3);
            }
        }
        return count;
    }
private:
    bool m_grow;
    bool m_attempted = false;
    bool m_changed = false;
};

const auto androidBackupManifest = QByteArrayLiteral(R"({"version":3,"items":[
    {"type":"FAVOURITES","file":"favorites-Walks.gpx"},
    {"type":"GPX","file":"/tracks/Trips.osf/River.gpx","subtype":"gpx","color":"#80665544","width":"12"},
    {"type":"GLOBAL","file":"general_settings.json"}
]})");

const auto androidFavoriteGpx = QByteArrayLiteral(
    "<gpx version=\"1.1\"><wpt lat=\"56.93\" lon=\"24.15\">"
    "<name>Bridge</name><type>Walks</type></wpt></gpx>");
}

void MapViewTest::rejectsShortArchiveEntries()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("backup.osf"));
    const auto original = QByteArrayLiteral("old backup");
    const auto attempt = [&](QIODevice &input) {
        QSaveFile output(path);
        if (!output.open(QIODevice::WriteOnly))
            return false;
        auto writer = OsfArchive::openZipWriter(output);
        return writer && OsfArchive::writeEntry(writer.get(), QStringLiteral("entry"), input)
            && archive_write_close(writer.get()) == ARCHIVE_OK && output.commit();
    };
    const auto verifyPreserved = [&] {
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), original);
    };
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(original), qint64(original.size()));
    }
    ArchiveInput shortInput("abc", 6);
    QVERIFY(!attempt(shortInput));
    verifyPreserved();
    // A read error after the advertised bytes is not a clean EOF.
    class FailedEofInput final : public ArchiveInput
    {
    public:
        using ArchiveInput::ArchiveInput;
        bool failed = false;
    protected:
        qint64 readData(char *data, qint64 maxSize) override
        {
            const auto count = ArchiveInput::readData(data, maxSize);
            if (count != 0 || maxSize == 0)
                return count;
            failed = true;
            return -1;
        }
    };
    FailedEofInput failedEof("abcdef", 6);
    QVERIFY(!attempt(failedEof));
    QVERIFY(failedEof.failed);
    QCOMPARE(failedEof.pos(), qint64(6));
    verifyPreserved();
    ArchiveInput excessInput("abcdef", 3);
    QVERIFY(!attempt(excessInput));
    verifyPreserved();
    ArchiveInput sequentialInput("abc", 3, true);
    QVERIFY(!attempt(sequentialInput));
    verifyPreserved();
    ArchiveInput unknownInput("abc", -1);
    QVERIFY(!attempt(unknownInput));
    verifyPreserved();
    QBuffer positioned;
    positioned.setData(QByteArrayLiteral("abcdef"));
    QVERIFY(positioned.open(QIODevice::ReadOnly));
    QVERIFY(positioned.seek(2));
    QVERIFY(!attempt(positioned));
    QCOMPARE(positioned.pos(), 2);
    verifyPreserved();
    ArchiveInput normalInput("abcdef", 6);
    QVERIFY(attempt(normalInput));
    auto reader = OsfArchive::openZip(path);
    QVERIFY(reader);
    archive_entry *header = nullptr;
    QCOMPARE(archive_read_next_header(reader.get(), &header), ARCHIVE_OK);
    QByteArray actual;
    QBuffer extracted(&actual);
    QVERIFY(extracted.open(QIODevice::WriteOnly));
    QVERIFY(OsfArchive::extract(reader.get(), extracted, 1024));
    QCOMPARE(actual, QByteArrayLiteral("abcdef"));
    QCOMPARE(archive_read_next_header(reader.get(), &header), ARCHIVE_EOF);
    ArchiveInput emptyInput({}, 0);
    QVERIFY(attempt(emptyInput));
    reader = OsfArchive::openZip(path);
    QVERIFY(reader);
    QCOMPARE(archive_read_next_header(reader.get(), &header), ARCHIVE_OK);
    QCOMPARE(archive_entry_size(header), qint64(0));
    actual.clear();
    QVERIFY(OsfArchive::extract(reader.get(), extracted, 1024));
    QVERIFY(actual.isEmpty());
    QCOMPARE(archive_read_next_header(reader.get(), &header), ARCHIVE_EOF);
}

void MapViewTest::rejectsArchiveFileSizeChanges()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source"));
    const auto destination = directory.filePath(QStringLiteral("backup.osf"));
    const QByteArray original("old backup");
    for (const bool grow : {false, true}) {
        QVERIFY(MapDownloadFixtures::writeFile(source, QByteArrayLiteral("abcdef")));
        QVERIFY(MapDownloadFixtures::writeFile(destination, original));
        ChangingArchiveFile input(source, grow);
        QVERIFY(input.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
        {
            QSaveFile output(destination);
            QVERIFY(output.open(QIODevice::WriteOnly));
            auto writer = OsfArchive::openZipWriter(output);
            QVERIFY(writer);
            QVERIFY(!OsfArchive::writeEntry(writer.get(), QStringLiteral("entry"), input));
            QVERIFY(input.changed());
            QCOMPARE(input.size(), qint64(grow ? 9 : 3));
        }
        QFile saved(destination);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), original);
    }
}

void MapViewTest::avoidsRestoreDuringRoadLookupCompletion()
{
    const QTemporaryDir directory;
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setMaps({QUrl::fromLocalFile(directory.filePath("fixture.obf"))});
    const auto input = QJsonDocument::fromJson(R"({"items":[{"latitude":1,"longitude":2,"roadId":999,"name":"imported","appModeKey":"car"}]})").object().value("items").toArray();
    QPromise<std::optional<RouteProvider::Road>> promise;
    promise.start();
    planner.m_roadLookupPending = true;
    planner.m_discardRoadLookup = false;
    planner.m_roadLookup.setFuture(promise.future());
    int calls = 0;
    bool restored = true;
    const auto connection = QObject::connect(&planner, &RoutePlanner::canAvoidRoadChanged, &planner, [&] {
        ++calls;
        QStringList skipped;
        QString error;
        restored = planner.restoreAvoidedRoads(input, skipped, error);
    });
    promise.addResult(RouteProvider::Road{123, QPointF(24.1, 56.9), QStringLiteral("found")});
    promise.finish();
    QTRY_COMPARE(calls, 1);
    QObject::disconnect(connection);
    QVERIFY(!restored);
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 1);
    QStringList skipped;
    QString error;
    QVERIFY2(planner.restoreAvoidedRoads(input, skipped, error), qPrintable(error));
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    settings.sync();
    RoutePlanner reopened;
    reopened.setSettings(settings);
    QCOMPARE(reopened.avoidedRoadsForBackup().size(), 2);

    QSettings secondSettings(directory.filePath("second.ini"), QSettings::IniFormat);
    secondSettings.setValue("unrelated", "sentinel");
    RoutePlanner changingProfile;
    changingProfile.setSettings(secondSettings);
    changingProfile.setMaps({QUrl::fromLocalFile(directory.filePath("fixture.obf"))});
    QPromise<std::optional<RouteProvider::Road>> secondPromise;
    secondPromise.start();
    changingProfile.m_roadLookupPending = true;
    changingProfile.m_discardRoadLookup = false;
    changingProfile.m_roadLookup.setFuture(secondPromise.future());
    int profileCallbacks = 0;
    const auto profileConnection = QObject::connect(&changingProfile, &RoutePlanner::canAvoidRoadChanged,
        &changingProfile, [&] {
            if (profileCallbacks++ == 0)
                changingProfile.setProfile(QStringLiteral("bicycle"));
        });
    secondPromise.addResult(RouteProvider::Road{456, QPointF(24.2, 56.8), QStringLiteral("stale")});
    secondPromise.finish();
    QTRY_VERIFY(profileCallbacks > 0);
    QObject::disconnect(profileConnection);
    QCOMPARE(changingProfile.profile(), QStringLiteral("bicycle"));
    QVERIFY(changingProfile.avoidedRoadsForBackup().isEmpty());
    QVERIFY(!secondSettings.contains("routing/avoidedRoads/car"));
    QVERIFY(!secondSettings.contains("routing/avoidedRoads/bicycle"));
    QCOMPARE(secondSettings.value("unrelated").toString(), QStringLiteral("sentinel"));
    QVERIFY2(changingProfile.restoreAvoidedRoads(input, skipped, error), qPrintable(error));
    QCOMPARE(changingProfile.avoidedRoadsForBackup().size(), 1);
}

void MapViewTest::roundTripsAvoidedRoadsBackup()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    const auto source = directory.filePath("android.osf");
    const auto manifest = R"({"version":3,"items":[{"type":"AVOID_ROADS","file":"avoid_roads.json"},{"type":"FAVOURITES","file":"favorites.gpx"}]})";
    const auto roads = R"({"items":[{"latitude":56.9,"longitude":24.1,"roadId":123,"name":"A","appModeKey":"car"},{"latitude":57.1,"longitude":24.3,"roadId":456,"name":"B","appModeKey":"bicycle"},{"latitude":1,"longitude":2,"roadId":789,"name":"C","appModeKey":"custom"},{"latitude":1,"longitude":2,"roadId":790,"name":"D","appModeKey":"car","direction":1.5}]})";
    QVERIFY(writeFile(source, archiveBytes({{"items.json", manifest}, {"avoid_roads.json", roads}, {"favorites.gpx", androidFavoriteGpx}})));
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    const auto input = QJsonDocument::fromJson(roads).object().value("items").toArray();
    bool foreignThread = false;
    bool rejectedRestore = false;
    bool reportedError = false;
    std::thread otherThread([&] {
        foreignThread = QThread::currentThread() != planner.thread();
        QStringList skipped;
        QString error;
        rejectedRestore = !planner.restoreAvoidedRoads(input, skipped, error);
        reportedError = !error.isEmpty();
    });
    otherThread.join();
    QVERIFY(foreignThread);
    QVERIFY(rejectedRestore);
    QVERIFY(reportedError);
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("routing/avoidedRoads/car")));
    planner.m_roadLookupPending = true;
    QStringList pendingSkipped;
    QString pendingError;
    RoutePlanner::AvoidedRoadsPlan pendingPlan;
    QVERIFY(!planner.planAvoidedRoads(input, pendingSkipped, pendingError, pendingPlan));
    QVERIFY(!pendingError.isEmpty());
    QVERIFY(!planner.restoreAvoidedRoads(input, pendingSkipped, pendingError));
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("routing/avoidedRoads/car")));
    planner.m_roadLookupPending = false;
    RoutePlanner::AvoidedRoadsPlan plan;
    QStringList skipped;
    QString planError;
    QVERIFY(planner.planAvoidedRoads(input, skipped, planError, plan));
    QCOMPARE(plan.updates.size(), 2);
    QVERIFY(plan.absent.contains(QStringLiteral("routing/avoidedRoads/car")));
    QVERIFY(!settings.contains(QStringLiteral("routing/avoidedRoads/car")));
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QCOMPARE(plan.updates.value(QStringLiteral("routing/avoidedRoads/car")).first().toMap().value("location").toPointF(), QPointF(24.1, 56.9));
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    backup.setRoutePlanner(&planner);
    {
        QSettings namedSettings(directory.filePath("named.ini"), QSettings::IniFormat);
        RoutePlanner namedPlanner;
        namedPlanner.setSettings(namedSettings);
        PlaceBackup namedBackup(favorites, tracks);
        namedBackup.setRoutePlanner(&namedPlanner);
        const auto named = directory.filePath("named-roads.osf");
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"AVOID_ROADS","name":"legacy"}]})"},
            {"legacy.json", roads}
        })));
        QVERIFY2(namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, true), qPrintable(namedBackup.error()));
        QCOMPARE(namedPlanner.avoidedRoadsForBackup().size(), 2);
        const auto namedState = namedPlanner.avoidedRoadsForBackup();
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"AVOID_ROADS","name":"missing"}]})"}
        })));
        QVERIFY(!namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, true));
        QCOMPARE(namedPlanner.avoidedRoadsForBackup(), namedState);
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"AVOID_ROADS","name":"../escape"}]})"},
            {"../escape.json", roads}
        })));
        QVERIFY(!namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, true));
        QCOMPARE(namedPlanner.avoidedRoadsForBackup(), namedState);
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"AVOID_ROADS","name":"missing","file":"actual.json"}]})"},
            {"actual.json", R"({"items":[{"latitude":48,"longitude":16,"roadId":987,"name":"Distinct","appModeKey":"car"}]})"}
        })));
        QVERIFY2(namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, true), qPrintable(namedBackup.error()));
        QCOMPARE(namedPlanner.avoidedRoadsForBackup().size(), 3);
    }
    planner.m_guidancePaused = true;
    const auto sessionKey = QStringLiteral("navigation/activeRoute");
    const QVariantMap savedSession{{QStringLiteral("paused"), true}, {QStringLiteral("destination"), QStringLiteral("sentinel")}};
    settings.setValue(sessionKey, savedSession);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(source), false, false, false, false, false, false, false, true));
    QVERIFY(!backup.error().isEmpty());
    QCOMPARE(settings.value(sessionKey).toMap(), savedSession);
    QVERIFY(!settings.contains(QStringLiteral("routing/avoidedRoads/car")));
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QVERIFY(planner.guidancePaused());
    planner.m_guidancePaused = false;
    int reentrantCalls = 0;
    bool reentrantRestoreSucceeded = false;
    const auto nestedRoad = QJsonDocument::fromJson(R"({"items":[{"latitude":1,"longitude":2,"roadId":999,"name":"new","appModeKey":"car"}]})").object().value("items").toArray();
    const auto connection = QObject::connect(&planner, &RoutePlanner::avoidedRoadsChanged, &planner, [&] {
        ++reentrantCalls;
        planner.removeAvoidedRoad(0);
        QStringList nestedSkipped;
        QString nestedError;
        reentrantRestoreSucceeded = planner.restoreAvoidedRoads(nestedRoad, nestedSkipped, nestedError);
    });
    QVERIFY2(backup.importSelected(QUrl::fromLocalFile(source), false, false, false, false, false, false, false, true), qPrintable(backup.error()));
    QObject::disconnect(connection);
    QCOMPARE(reentrantCalls, 1);
    QVERIFY(!reentrantRestoreSucceeded);
    QVERIFY(backup.result().contains("custom"));
    QVERIFY(backup.result().contains("directional"));
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    RoutePlanner::AvoidedRoadsPlan secondPlan;
    QStringList secondSkipped;
    QString secondError;
    QVERIFY(planner.planAvoidedRoads(nestedRoad, secondSkipped, secondError, secondPlan));
    const auto carKey = QStringLiteral("routing/avoidedRoads/car");
    QCOMPARE(secondPlan.originals.value(carKey), settings.value(carKey));
    QCOMPARE(secondPlan.updates.value(carKey).size(), 2);
    QCOMPARE(settings.value(carKey).toList().size(), 1);
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    QCOMPARE(favorites.rowCount(), 0);
    QSettings reopenedSettings(directory.filePath("settings.ini"), QSettings::IniFormat);
    RoutePlanner reopened;
    reopened.setSettings(reopenedSettings);
    QCOMPARE(reopened.avoidedRoadsForBackup().size(), 2);
    const auto output = directory.filePath("export.osf");
    QVERIFY2(backup.exportSelected(QUrl::fromLocalFile(output), false, false, false, false, false, false, false, true), qPrintable(backup.error()));
    const auto exported = OsfArchive::readManifest(output).value("items").toArray();
    QCOMPARE(exported.size(), 1);
    QCOMPARE(exported.at(0).toObject().value("type").toString(), QStringLiteral("AVOID_ROADS"));
    auto zip = OsfArchive::openZip(output);
    QVERIFY(zip);
    archive_entry *header = nullptr;
    QByteArray payload;
    while (archive_read_next_header(zip.get(), &header) == ARCHIVE_OK) {
        if (OsfArchive::zipEntryPath(header) != QStringLiteral("avoid_roads.json"))
            continue;
        QBuffer buffer(&payload);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(OsfArchive::extract(zip.get(), buffer, 1024 * 1024));
    }
    const auto exportedRoads = QJsonDocument::fromJson(payload).object().value("items").toArray();
    QCOMPARE(exportedRoads.size(), 2);
    QSet<QString> modes;
    for (const auto &road : exportedRoads)
        modes.insert(road.toObject().value("appModeKey").toString());
    QCOMPARE(modes, (QSet<QString>{QStringLiteral("car"), QStringLiteral("bicycle")}));
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(output), false, false, false, false, false, false, false, true));
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    const auto malformed = directory.filePath("bad.osf");
    QVERIFY(writeFile(malformed, archiveBytes({{"items.json", manifest}, {"avoid_roads.json", R"({"items":[{"latitude":1,"longitude":2,"roadId":1000,"name":"valid","appModeKey":"car"},{"latitude":999,"longitude":2,"roadId":1,"name":"bad","appModeKey":"car"}]})"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(malformed), false, false, false, false, false, false, false, true));
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(source), true, false, false, false, false, false, false, true));
    QCOMPARE(favorites.rowCount(), 0);
    QVERIFY2(backup.importSelected(QUrl::fromLocalFile(source), true, false, false), qPrintable(backup.error()));
    QCOMPARE(favorites.rowCount(), 1);
    Favorites emptyFavorites(directory.filePath("empty-favorites.gpx"));
    PlaceBackup emptyBackup(emptyFavorites, tracks);
    emptyBackup.setRoutePlanner(&planner);
    const auto emptyRoads = directory.filePath("empty-roads.osf");
    QVERIFY(writeFile(emptyRoads, archiveBytes({{"items.json", manifest}, {"avoid_roads.json", "{}"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY2(emptyBackup.importSelected(QUrl::fromLocalFile(emptyRoads), true, false, false, false, false, false, false, true), qPrintable(emptyBackup.error()));
    QCOMPARE(emptyFavorites.rowCount(), 1);
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    settings.sync();
    const auto roadKeys = settings.allKeys();
    QVariantMap roadSettings;
    for (const auto &key : roadKeys)
        roadSettings.insert(key, settings.value(key));
    const auto roadSnapshot = planner.avoidedRoadsForBackup();
    const auto emptyRoadOnly = directory.filePath("empty-road-only.osf");
    const QByteArray roadManifest = R"({"version":3,"items":[{"type":"AVOID_ROADS","file":"avoid_roads.json"}]})";
    for (const QByteArray &payload : {QByteArray("{}"), QByteArray(R"({"items":[]})")}) {
        QVERIFY(writeFile(emptyRoadOnly, archiveBytes({{"items.json", roadManifest}, {"avoid_roads.json", payload}})));
        QVERIFY2(emptyBackup.importSelected(QUrl::fromLocalFile(emptyRoadOnly), false, false, false, false, false, false, false, true), qPrintable(emptyBackup.error()));
        QCOMPARE(planner.avoidedRoadsForBackup(), roadSnapshot);
        settings.sync();
        QCOMPARE(settings.allKeys(), roadKeys);
        for (const auto &key : roadKeys)
            QCOMPARE(settings.value(key), roadSettings.value(key));
    }
    QVERIFY(writeFile(emptyRoadOnly, archiveBytes({{"items.json", roadManifest}, {"avoid_roads.json", R"({"items":null})"}})));
    QVERIFY(!emptyBackup.importSelected(QUrl::fromLocalFile(emptyRoadOnly), false, false, false, false, false, false, false, true));
    QCOMPARE(planner.avoidedRoadsForBackup(), roadSnapshot);
    settings.sync();
    QCOMPARE(settings.allKeys(), roadKeys);
    for (const auto &key : roadKeys)
        QCOMPARE(settings.value(key), roadSettings.value(key));
    const auto invalidRoads = directory.filePath("invalid-roads.osf");
    QVERIFY(writeFile(invalidRoads, archiveBytes({{"items.json", manifest}, {"avoid_roads.json", R"({"items":null})"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY(!emptyBackup.importSelected(QUrl::fromLocalFile(invalidRoads), true, false, false, false, false, false, false, true));
    QCOMPARE(emptyFavorites.rowCount(), 1);
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    QVERIFY(planner.restoreAvoidedRoads(nestedRoad, secondSkipped, secondError));
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 3);
    RoutePlanner finalReopened;
    finalReopened.setSettings(settings);
    QCOMPARE(finalReopened.avoidedRoadsForBackup().size(), 3);
}

void MapViewTest::preservesBackupMetadata()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    const auto source = directory.filePath("source.osf");
    const QByteArray gpx = "<gpx version=\"1.1\"><wpt lat=\"1\" lon=\"2\"><name>x</name><extensions><custom>opaque</custom></extensions></wpt></gpx>";
    QVERIFY(writeFile(source, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"GLOBAL","file":"general_settings.json"},{"type":"GPX","file":"/tracks/test.gpx","subtype":"gpx","future":{"flag":7}}]})"},
        {"general_settings.json", R"({"future_global":{"nested":true}})"},
        {"tracks/test.gpx", gpx}
    })));
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    backup.setMetadataFile(directory.filePath("metadata.json"));
    QVERIFY2(backup.importSelected(QUrl::fromLocalFile(source), false, true, true), qPrintable(backup.error()));
    QCOMPARE(tracks.rowCount(), 1);
    const auto exported = directory.filePath("export.osf");
    QVERIFY2(backup.exportSelected(QUrl::fromLocalFile(exported), false, true, true), qPrintable(backup.error()));
    const auto items = OsfArchive::readManifest(exported).value("items").toArray();
    bool foundTrack = false;
    for (const auto &value : items) {
        const auto item = value.toObject();
        if (item.value("type") == "GPX") {
            foundTrack = true;
            QCOMPARE(item.value("future").toObject().value("flag").toInt(), 7);
        }
    }
    QVERIFY(foundTrack);
    auto zip = OsfArchive::openZip(exported);
    QVERIFY(zip);
    archive_entry *header = nullptr;
    bool foundGlobal = false;
    bool foundGpx = false;
    while (archive_read_next_header(zip.get(), &header) == ARCHIVE_OK) {
        const auto name = OsfArchive::zipEntryPath(header);
        if (name != "general_settings.json" && name != "tracks/test.gpx")
            continue;
        QByteArray bytes;
        QBuffer output(&bytes);
        QVERIFY(output.open(QIODevice::WriteOnly));
        QVERIFY(OsfArchive::extract(zip.get(), output, 1024 * 1024));
        if (name == "general_settings.json") {
            foundGlobal = true;
            QVERIFY(QJsonDocument::fromJson(bytes).object().value("future_global").toObject().value("nested").toBool());
        } else {
            foundGpx = true;
            QCOMPARE(bytes, gpx);
        }
    }
    QVERIFY(foundGlobal && foundGpx);
    QVERIFY(backup.importSelected(QUrl::fromLocalFile(source), false, true, false));
    QCOMPARE(tracks.rowCount(), 2);
    const auto conflict = directory.filePath("conflict.osf");
    QVERIFY(backup.exportSelected(QUrl::fromLocalFile(conflict), false, true, false));
    const auto conflictItems = OsfArchive::readManifest(conflict).value("items").toArray();
    QCOMPARE(conflictItems.size(), 2);
    for (const auto &item : conflictItems)
        QCOMPARE(item.toObject().value("future").toObject().value("flag").toInt(), 7);
    QVERIFY(writeFile(directory.filePath("tracks/test.gpx"), gpx + "\n"));
    const auto changed = directory.filePath("changed.osf");
    QVERIFY(backup.exportSelected(QUrl::fromLocalFile(changed), false, true, false));
    for (const auto &item : OsfArchive::readManifest(changed).value("items").toArray()) {
        const auto object = item.toObject();
        if (object.value("file").toString() == "/tracks/test.gpx")
            QVERIFY(!object.contains("future"));
    }
}

void MapViewTest::recoversInterruptedBackupResources()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    const auto maps = directory.filePath("maps");
    const auto styles = directory.filePath("styles");
    QVERIFY(QDir().mkpath(maps));
    QVERIFY(QDir().mkpath(styles));
    const QByteArray content("installed map");
    const auto digest = QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());
    const auto journal = directory.filePath("restore.json");
    const auto record = QJsonDocument(QJsonObject{{"version", 1}, {"resources", QJsonArray{
        QJsonObject{{"kind", "map"}, {"name", "test.obf"}, {"sha256", digest}},
        QJsonObject{{"kind", "style"}, {"name", "absent.render.xml"}, {"sha256", digest}}}}}).toJson();
    QVERIFY(writeFile(journal, record));
    QVERIFY(writeFile(maps + "/test.obf", content));
    QVERIFY(PlaceBackup::recoverResources(journal, maps, styles));
    QVERIFY(!QFileInfo::exists(maps + "/test.obf"));
    QVERIFY(!QFileInfo::exists(journal));
    QVERIFY(writeFile(journal, record));
    QVERIFY(writeFile(maps + "/test.obf", "changed externally"));
    QVERIFY(!PlaceBackup::recoverResources(journal, maps, styles));
    QVERIFY(QFileInfo::exists(maps + "/test.obf"));
    QVERIFY(QFileInfo::exists(journal));
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    backup.setMetadataFile(directory.filePath("metadata.json"));
    QVERIFY(writeFile(directory.filePath("metadata.json.restore"), record));
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(directory.filePath("anything.osf")), false, true, false));
    QVERIFY(backup.error().contains("recovery"));
}

void MapViewTest::rejectsCollidingCloudFavoriteNames()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    QVERIFY(favorites.add("A", "Trips/North", {24.11, 56.94}));
    QVERIFY(favorites.add("B", "Trips_%_North", {24.12, 56.95}));
    QVERIFY(favorites.add("C", "Unrelated", {24.13, 56.96}));
    QVERIFY(backup.prepareCloudItem("FAVOURITES", "Trips/North").data.isEmpty());
    QVERIFY(backup.error().contains("same cloud filename"));
    QVERIFY(backup.prepareCloudItem("FAVOURITES", "Trips_%_North").data.isEmpty());
    QVERIFY(backup.error().contains("same cloud filename"));
    QVERIFY(!backup.prepareCloudItem("FAVOURITES", "Unrelated").data.isEmpty());
    QVERIFY(favorites.removeGroup("Trips_%_North"));
    const auto recovered = backup.prepareCloudItem("FAVOURITES", "Trips/North");
    QCOMPARE(recovered.name, QStringLiteral("favorites-Trips_%_North.gpx"));
    QVERIFY(!recovered.data.isEmpty());
}

void MapViewTest::rejectsMixedRoadsAndHistoryRestore()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("mixed.osf");
    QVERIFY(writeFile(source, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"AVOID_ROADS","file":"avoid_roads.json"},{"type":"SEARCH_HISTORY","file":"search_history.json"}]})"},
        {"avoid_roads.json", R"({"items":[{"latitude":1,"longitude":2,"roadId":999,"name":"imported road","appModeKey":"car"}]})"},
        {"search_history.json", R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#imported place","lastAccessedTime":1}]})"}
    })));
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    settings.setValue("unrelated", "sentinel");
    RoutePlanner planner;
    planner.setSettings(settings);
    SearchHistory history(directory.filePath("history.json"));
    QVERIFY(history.record("existing", "address", {24.1, 56.9}));
    const auto oldHistory = history.backupEntries();
    QFile file(directory.filePath("history.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto oldBytes = file.readAll();
    file.close();
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    backup.setRoutePlanner(&planner);
    backup.setSearchHistory(&history);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(source), false, false, false, false, true, false, false, true));
    QVERIFY(!backup.error().isEmpty());
    QCOMPARE(history.backupEntries(), oldHistory);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), oldBytes);
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QVERIFY(!settings.contains("routing/avoidedRoads/car"));
    QCOMPARE(settings.value("unrelated").toString(), QStringLiteral("sentinel"));
    SearchHistory reopenedHistory(directory.filePath("history.json"));
    QCOMPARE(reopenedHistory.backupEntries(), oldHistory);
    RoutePlanner reopenedPlanner;
    reopenedPlanner.setSettings(settings);
    QVERIFY(reopenedPlanner.avoidedRoadsForBackup().isEmpty());
}

void MapViewTest::roundTripsBackupSearchHistory()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory history(directory.filePath("history.json"));
    PlaceBackup backup(favorites, tracks);
    backup.setSearchHistory(&history);
    QVERIFY(history.record("Bridge", "Riga", {24.15, 56.93}));
    const auto crossThreadItems = history.backupEntries();
    bool foreignThread = false;
    bool rejectedRecord = false;
    bool rejectedRemove = false;
    bool rejectedRemoveSelected = false;
    bool rejectedClear = false;
    bool rejectedImport = false;
    std::thread otherThread([&] {
        foreignThread = QThread::currentThread() != history.thread();
        history.setEnabled(false);
        rejectedRecord = !history.record("foreign", {}, {1, 2});
        rejectedRemove = !history.remove(0);
        rejectedRemoveSelected = !history.removeSelected({0});
        rejectedClear = !history.clear();
        rejectedImport = !history.importBackup(crossThreadItems);
    });
    otherThread.join();
    QVERIFY(foreignThread);
    QVERIFY(rejectedRecord);
    QVERIFY(rejectedRemove);
    QVERIFY(rejectedRemoveSelected);
    QVERIFY(rejectedClear);
    QVERIFY(rejectedImport);
    QVERIFY(history.enabled());
    QCOMPARE(history.backupEntries(), crossThreadItems);
    const auto archive = QUrl::fromLocalFile(directory.filePath("history.osf"));
    QVERIFY2(backup.exportSelected(archive, false, false, false, false, true), qPrintable(backup.error()));
    const auto items = OsfArchive::readManifest(archive.toLocalFile()).value("items").toArray();
    QCOMPARE(items.size(), 1);
    QCOMPARE(items.first().toObject().value("type").toString(), QStringLiteral("SEARCH_HISTORY"));
    SearchHistory restoredHistory(directory.filePath("restored/history.json"));
    Favorites restoredFavorites(directory.filePath("restored/favorites.gpx"));
    Tracks restoredTracks(directory.filePath("restored/tracks"));
    PlaceBackup restored(restoredFavorites, restoredTracks);
    restored.setSearchHistory(&restoredHistory);
    QFile originalHistory(directory.filePath("history.json"));
    QVERIFY(originalHistory.open(QIODevice::ReadOnly));
    const auto originalBytes = originalHistory.readAll();
    const auto beforePlan = history.backupEntries();
    QVERIFY(history.importBackup(beforePlan, true));
    QCOMPARE(history.backupEntries(), beforePlan);
    QVERIFY(originalHistory.seek(0));
    QCOMPARE(originalHistory.readAll(), originalBytes);
    QVERIFY(!history.importBackup(QJsonArray{QJsonObject{{"latitude", 999}}}, true));
    QCOMPARE(history.backupEntries(), beforePlan);
    QVERIFY(originalHistory.seek(0));
    QCOMPARE(originalHistory.readAll(), originalBytes);
    QVERIFY2(restored.importSelected(archive, false, false, false, false, true), qPrintable(restored.error()));
    QCOMPARE(restoredHistory.count(), 1);
    QCOMPARE(restoredHistory.matching("bridge").first().toMap().value("detail").toString(), QStringLiteral("Riga"));
    QVERIFY(restored.importSelected(archive, false, false, false, false, true));
    QCOMPARE(restoredHistory.count(), 1);
    QFile restoredFile(directory.filePath("restored/history.json"));
    QVERIFY(restoredFile.open(QIODevice::ReadOnly));
    const auto once = restoredFile.readAll();
    restoredFile.close();
    QVERIFY(restored.importSelected(archive, false, false, false, false, true));
    QVERIFY(restoredFile.open(QIODevice::ReadOnly));
    QCOMPARE(restoredFile.readAll(), once);
    const auto emptyOnly = directory.filePath("empty-history-only.osf");
    QVERIFY(writeFile(emptyOnly, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","file":"search_history.json"}]})"},
        {"search_history.json", R"({"items":[]})"}
    })));
    QVERIFY2(restored.importSelected(QUrl::fromLocalFile(emptyOnly), false, false, false, false, true), qPrintable(restored.error()));
    QCOMPARE(restoredHistory.count(), 1);
    QVERIFY(restoredFile.seek(0));
    QCOMPARE(restoredFile.readAll(), once);
    QVERIFY(writeFile(emptyOnly, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","file":"search_history.json"},{"type":"UNSUPPORTED","file":"missing"}]})"},
        {"search_history.json", "{}"}
    })));
    QVERIFY2(restored.importSelected(QUrl::fromLocalFile(emptyOnly), false, false, false, false, true), qPrintable(restored.error()));
    QVERIFY(restored.result().contains(QStringLiteral("UNSUPPORTED")));
    QCOMPARE(restoredHistory.count(), 1);
    QVERIFY(restoredFile.seek(0));
    QCOMPARE(restoredFile.readAll(), once);
    QVERIFY(writeFile(emptyOnly, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","file":"search_history.json"}]})"},
        {"search_history.json", R"({"items":null})"}
    })));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(emptyOnly), false, false, false, false, true));
    QCOMPARE(restoredHistory.count(), 1);
    const auto bad = directory.filePath("bad.osf");
    QVERIFY(writeFile(bad, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","file":"search_history.json"},{"type":"UNSUPPORTED","file":"missing"}]})"},
        {"search_history.json", R"({"items":[{"latitude":999,"longitude":24,"pointDescription":"location#Bad","lastAccessedTime":1}]})"}
    })));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(bad), false, false, false, false, true));
    QCOMPARE(restoredHistory.count(), 1);
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(bad), false, true, false, false, false));
    QCOMPARE(restoredHistory.count(), 1);
    const auto emptyMixed = directory.filePath("empty-mixed.osf");
    const QByteArray mixedManifest = R"({"version":3,"items":[{"type":"SEARCH_HISTORY","file":"search_history.json"},{"type":"FAVOURITES","file":"favorites.gpx"}]})";
    QVERIFY(writeFile(emptyMixed, archiveBytes({{"items.json", mixedManifest}, {"search_history.json", "{}"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY2(restored.importSelected(QUrl::fromLocalFile(emptyMixed), true, false, false, false, true), qPrintable(restored.error()));
    QCOMPARE(restoredFavorites.rowCount(), 1);
    QCOMPARE(restoredHistory.count(), 1);
    const auto invalidMixed = directory.filePath("invalid-mixed.osf");
    QVERIFY(writeFile(invalidMixed, archiveBytes({{"items.json", mixedManifest}, {"search_history.json", R"({"items":null})"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(invalidMixed), true, false, false, false, true));
    QCOMPARE(restoredFavorites.rowCount(), 1);
    QCOMPARE(restoredHistory.count(), 1);
    const auto duplicate = directory.filePath("duplicate.osf");
    QVERIFY(writeFile(duplicate, archiveBytes({{"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","file":"one.json"},{"type":"SEARCH_HISTORY","file":"two.json"},{"type":"FAVOURITES","file":"favorites.gpx"}]})"}, {"one.json", "{}"}, {"two.json", "{}"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(duplicate), true, false, false, false, true));
    QCOMPARE(restoredHistory.count(), 1);
    const auto historyBeforeDuplicate = restoredHistory.backupEntries();
    const auto favoritesBeforeDuplicate = restoredFavorites.rowCount();
    const auto persistedBeforeDuplicate = [&] {
        QFile file(directory.filePath("restored/history.json"));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }();
    QVERIFY(!persistedBeforeDuplicate.isEmpty());
    const QByteArray nonempty = R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#New","lastAccessedTime":1}]})";
    for (const bool emptyFirst : {true, false}) {
        QVERIFY(writeFile(duplicate, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"SEARCH_HISTORY","file":"one.json"},{"type":"SEARCH_HISTORY","file":"two.json"}]})"},
            {"one.json", emptyFirst ? QByteArray("{}") : nonempty},
            {"two.json", emptyFirst ? nonempty : QByteArray("{}")},
            {"favorites.gpx", androidFavoriteGpx}
        })));
        QVERIFY(!restored.importSelected(QUrl::fromLocalFile(duplicate), true, false, false, false, true));
        QCOMPARE(restored.error(), QStringLiteral("The backup contains repeated search history."));
        QCOMPARE(restoredHistory.backupEntries(), historyBeforeDuplicate);
        QCOMPARE(restoredFavorites.rowCount(), favoritesBeforeDuplicate);
        QFile persisted(directory.filePath("restored/history.json"));
        QVERIFY(persisted.open(QIODevice::ReadOnly));
        QCOMPARE(persisted.readAll(), persistedBeforeDuplicate);
    }
    const auto named = directory.filePath("named-history.osf");
    const QByteArray namedItems = R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#Named Place","lastAccessedTime":1}]})";
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","name":"legacy"}]})"},
        {"legacy.json", namedItems}
    })));
    QVERIFY2(restored.importSelected(QUrl::fromLocalFile(named), false, false, false, false, true), qPrintable(restored.error()));
    QCOMPARE(restoredHistory.matching("Named Place").size(), 1);
    const auto afterNamed = restoredHistory.backupEntries();
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","name":"missing"}]})"}
    })));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(named), false, false, false, false, true));
    QCOMPARE(restoredHistory.backupEntries(), afterNamed);
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","name":"../escape"}]})"},
        {"../escape.json", namedItems}
    })));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(named), false, false, false, false, true));
    QCOMPARE(restoredHistory.backupEntries(), afterNamed);
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","name":"missing","file":"actual.json"}]})"},
        {"actual.json", namedItems}
    })));
    QVERIFY2(restored.importSelected(QUrl::fromLocalFile(named), false, false, false, false, true), qPrintable(restored.error()));
    QCOMPARE(restoredHistory.backupEntries(), afterNamed);

    // These distinct integers become equal if routed through a double.
    constexpr qint64 firstId = 9007199254740992LL;
    constexpr qint64 secondId = 9007199254740993LL;
    QVERIFY(history.recordPoi(QStringLiteral("First cafe"), {}, {24.15, 56.93},
                              {{QStringLiteral("osmId"), QString::number(firstId)}}));
    QVERIFY(history.recordPoi(QStringLiteral("Second cafe"), {}, {24.16, 56.93},
                              {{QStringLiteral("osmId"), QString::number(secondId)}}));
    QVERIFY2(backup.exportSelected(archive, false, false, false, false, true), qPrintable(backup.error()));
    restoredFile.close();
    QVERIFY2(restored.importSelected(archive, false, false, false, false, true), qPrintable(restored.error()));
    SearchHistory reopened(directory.filePath("restored/history.json"));
    QMap<QString, qint64> ids;
    for (const auto &item : reopened.backupEntries()) {
        const auto entry = item.toObject();
        if (entry.contains("osmId"))
            ids.insert(entry.value("pointDescription").toString(), entry.value("osmId").toInteger());
    }
    QCOMPARE(ids, (QMap<QString, qint64>{{QStringLiteral("poi#First cafe"), firstId},
                                        {QStringLiteral("poi#Second cafe"), secondId}}));
}

void MapViewTest::roundTripsUnnamedNavigationHistoryLocally()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr,
                             SearchHistory::Source::Navigation);
    const QJsonObject entry{{"latitude", 56.9}, {"longitude", 24.1},
                            {"pointDescription", "location#"},
                            {"lastAccessedTime", 1234567890}, {"source", "NAVIGATION"}};
    QVERIFY(navigation.importBackup(QJsonArray{entry}));
    PlaceBackup backup(favorites, tracks);
    backup.setNavigationHistory(&navigation);
    const auto archive = QUrl::fromLocalFile(directory.filePath("navigation.osf"));
    QVERIFY2(backup.exportSelected(archive, false, false, false, false, false, false, false, false, true),
             qPrintable(backup.error()));

    SearchHistory restored(directory.filePath("restored/navigation.json"), nullptr, nullptr,
                           SearchHistory::Source::Navigation);
    PlaceBackup restore(favorites, tracks);
    restore.setNavigationHistory(&restored);
    QVERIFY2(restore.importSelected(archive, false, false, false, false, false, false, false, false, true),
             qPrintable(restore.error()));
    SearchHistory reopened(directory.filePath("restored/navigation.json"), nullptr, nullptr,
                           SearchHistory::Source::Navigation);
    QCOMPARE(reopened.count(), 1);
    const auto matches = reopened.matching(QStringLiteral("56.90000, 24.10000"));
    QCOMPARE(matches.size(), 1);
    QCOMPARE(matches.first().toMap().value(QStringLiteral("location")).toPointF(), QPointF(24.1, 56.9));
    const auto saved = reopened.backupEntries().first().toObject();
    QCOMPARE(saved.value("pointDescription").toString(), QStringLiteral("location#"));
    QCOMPARE(saved.value("source").toString(), QStringLiteral("NAVIGATION"));
    QCOMPARE(saved.value("lastAccessedTime").toInteger(), qint64(1234567890));
    QCOMPARE(saved.value("latitude").toDouble(), 56.9);
    QCOMPARE(saved.value("longitude").toDouble(), 24.1);
}

void MapViewTest::roundTripsBackupNavigationHistory()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory search(directory.filePath("search.json"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    PlaceBackup backup(favorites, tracks);
    backup.setSearchHistory(&search);
    backup.setNavigationHistory(&navigation);
    RoutePlanner planner;
    QSignalSpy targets(&planner, &RoutePlanner::navigationTargetSelected);
    planner.beginFrom({23.0, 55.0});
    QCOMPARE(targets.size(), 0);
    planner.choosePoint({25.0, 57.0});
    QCOMPARE(targets.size(), 1);
    QCOMPARE(targets.first().first().toPointF(), QPointF(25.0, 57.0));
    QCOMPARE(targets.first().at(1).toString(), QString());
    planner.beginTo({25.0, 57.0}, QGeoPositionInfo(), QStringLiteral("Station"));
    QCOMPARE(targets.size(), 2);
    QCOMPARE(targets.last().at(1).toString(), QStringLiteral("Station"));
    QVERIFY(search.record("Search", {}, {24.15, 56.93}));
    QVERIFY(navigation.record(targets.last().at(1).toString(), {}, targets.last().first().toPointF()));
    SearchHistory namedReloaded(directory.filePath("navigation.json"), nullptr, nullptr,
                                SearchHistory::Source::Navigation);
    QCOMPARE(namedReloaded.matching("station").size(), 1);
    const auto blockedPath = directory.filePath("blocked");
    QVERIFY(writeFile(blockedPath, "not a directory"));
    SearchHistory unwritable(blockedPath + "/navigation.json", nullptr, nullptr,
                             SearchHistory::Source::Navigation);
    QVERIFY(!unwritable.record("Station", {}, {25.0, 57.0}));
    QCOMPARE(unwritable.count(), 0);
    const auto archive = QUrl::fromLocalFile(directory.filePath("both.osf"));
    QVERIFY2(backup.exportSelected(archive, false, false, false, false, true, false, false, false, true),
             qPrintable(backup.error()));
    const auto navigationOnly = QUrl::fromLocalFile(directory.filePath("navigation-only.osf"));
    QVERIFY2(backup.exportSelected(navigationOnly, false, false, false, false, false, false, false, false, true),
             qPrintable(backup.error()));

    Favorites restoredFavorites(directory.filePath("restored/favorites.gpx"));
    Tracks restoredTracks(directory.filePath("restored/tracks"));
    SearchHistory restoredSearch(directory.filePath("restored/search.json"));
    SearchHistory restoredNavigation(directory.filePath("restored/navigation.json"), nullptr, nullptr,
                                     SearchHistory::Source::Navigation);
    PlaceBackup restored(restoredFavorites, restoredTracks);
    restored.setSearchHistory(&restoredSearch);
    restored.setNavigationHistory(&restoredNavigation);
    QVERIFY2(restored.importSelected(archive, false, false, false, false, true, false, false, false, true),
             qPrintable(restored.error()));
    QCOMPARE(restoredSearch.count(), 1);
    QCOMPARE(restoredNavigation.count(), 1);
    QCOMPARE(restoredSearch.matching("search").size(), 1);
    QCOMPARE(restoredNavigation.matching("station").size(), 1);
    QCOMPARE(restoredSearch.matching("station").size(), 0);
    QCOMPARE(restoredNavigation.matching("search").size(), 0);
    QVERIFY2(restored.importSelected(navigationOnly, false, false, false, false, false, false, false, false, true),
             qPrintable(restored.error()));
    QVERIFY(restored.importSelected(archive, false, false, false, false, true, false, false, false, true));
    QCOMPARE(restoredNavigation.count(), 1);
    SearchHistory reloaded(directory.filePath("restored/navigation.json"), nullptr, nullptr,
                           SearchHistory::Source::Navigation);
    QCOMPARE(reloaded.count(), 1);
    const auto navigationSnapshot = restoredNavigation.backupEntries();
    QFile navigationFile(directory.filePath("restored/navigation.json"));
    QVERIFY(navigationFile.open(QIODevice::ReadOnly));
    const auto navigationBytes = navigationFile.readAll();
    navigationFile.close();
    const auto emptyNavOnly = directory.filePath("empty-navigation-only.osf");
    const QByteArray navManifest = R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","file":"navigation_history.json"}]})";
    for (const QByteArray &payload : {QByteArray("{}"), QByteArray(R"({"items":[]})")}) {
        QVERIFY(writeFile(emptyNavOnly, archiveBytes({{"items.json", navManifest}, {"navigation_history.json", payload}})));
        QVERIFY2(restored.importSelected(QUrl::fromLocalFile(emptyNavOnly), false, false, false, false, false, false, false, false, true), qPrintable(restored.error()));
        QCOMPARE(restoredNavigation.backupEntries(), navigationSnapshot);
        QVERIFY(navigationFile.open(QIODevice::ReadOnly));
        QCOMPARE(navigationFile.readAll(), navigationBytes);
        navigationFile.close();
    }
    QVERIFY(writeFile(emptyNavOnly, archiveBytes({{"items.json", navManifest}, {"navigation_history.json", R"({"items":null})"}})));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(emptyNavOnly), false, false, false, false, false, false, false, false, true));
    QCOMPARE(restoredNavigation.backupEntries(), navigationSnapshot);
    QVERIFY(navigationFile.open(QIODevice::ReadOnly));
    QCOMPARE(navigationFile.readAll(), navigationBytes);
    navigationFile.close();
    const auto emptyMixed = directory.filePath("empty-navigation-mixed.osf");
    const QByteArray mixedManifest = R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","file":"navigation_history.json"},{"type":"FAVOURITES","file":"favorites.gpx"}]})";
    QVERIFY(writeFile(emptyMixed, archiveBytes({{"items.json", mixedManifest}, {"navigation_history.json", "{}"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY2(restored.importSelected(QUrl::fromLocalFile(emptyMixed), true, false, false, false, false, false, false, false, true), qPrintable(restored.error()));
    QCOMPARE(restoredFavorites.rowCount(), 1);
    QCOMPARE(restoredNavigation.count(), 1);
    const auto invalidMixed = directory.filePath("invalid-navigation-mixed.osf");
    QVERIFY(writeFile(invalidMixed, archiveBytes({{"items.json", mixedManifest}, {"navigation_history.json", R"({"items":null})"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(invalidMixed), true, false, false, false, false, false, false, false, true));
    QCOMPARE(restoredFavorites.rowCount(), 1);
    QCOMPARE(restoredNavigation.count(), 1);

    const auto named = directory.filePath("named-navigation.osf");
    SearchHistory namedHistory(directory.filePath("named/navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    PlaceBackup namedBackup(restoredFavorites, restoredTracks);
    namedBackup.setNavigationHistory(&namedHistory);
    const QByteArray namedItems = R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#Named Station","lastAccessedTime":1,"source":"NAVIGATION"}]})";
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","name":"legacy"}]})"},
        {"legacy.json", namedItems}
    })));
    QVERIFY2(namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, false, true), qPrintable(namedBackup.error()));
    QCOMPARE(namedHistory.matching("Named Station").size(), 1);
    const auto namedState = namedHistory.backupEntries();
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","name":"missing"}]})"}
    })));
    QVERIFY(!namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, false, true));
    QCOMPARE(namedHistory.backupEntries(), namedState);
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","name":"../escape"}]})"},
        {"../escape.json", namedItems}
    })));
    QVERIFY(!namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, false, true));
    QCOMPARE(namedHistory.backupEntries(), namedState);
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","name":"missing","file":"actual.json"}]})"},
        {"actual.json", namedItems}
    })));
    QVERIFY2(namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, false, true), qPrintable(namedBackup.error()));
    QCOMPARE(namedHistory.backupEntries(), namedState);

    SearchHistory metadataHistory(directory.filePath("metadata/navigation.json"), nullptr, nullptr,
                                  SearchHistory::Source::Navigation);
    const QJsonObject androidEntry{{"latitude", 5.0}, {"longitude", 6.0},
        {"pointDescription", "location#Station"}, {"displayName", "Station"},
        {"lastAccessedTime", 1000}, {"source", "NAVIGATION"},
        {"intervals", "5,60,1440,7200,14400,43200"}, {"intervalValues", "1,2,3,4,5,6"},
        {"objectType", "POI"}, {"poiCategoryKey", "transport"}, {"address", "Example street"}};
    QVERIFY(metadataHistory.importBackup(QJsonArray{androidEntry}));
    auto older = androidEntry;
    {
        SearchHistory sparseSearch(directory.filePath("sparse/search.json"));
        SearchHistory sparseNavigation(directory.filePath("sparse/navigation.json"), nullptr, nullptr,
                                       SearchHistory::Source::Navigation);
        auto missingValues = androidEntry;
        missingValues.remove("intervalValues");
        QVERIFY(sparseNavigation.importBackup(QJsonArray{missingValues}));
        auto missingIntervals = androidEntry;
        missingIntervals.remove("intervals");
        missingIntervals.insert("source", "SEARCH");
        QVERIFY(sparseSearch.importBackup(QJsonArray{missingIntervals}));
        const auto expected = QStringLiteral("1,1,1,1,1,1");
        QCOMPARE(sparseNavigation.backupEntries().first().toObject().value("intervalValues").toString(), expected);
        QCOMPARE(sparseSearch.backupEntries().first().toObject().value("intervalValues").toString(), expected);
        SearchHistory reopenedSparse(directory.filePath("sparse/navigation.json"), nullptr, nullptr,
                                     SearchHistory::Source::Navigation);
        QCOMPARE(reopenedSparse.backupEntries(), sparseNavigation.backupEntries());
        auto malformed = androidEntry;
        malformed.insert("intervalValues", "not-a-number");
        QVERIFY(!sparseNavigation.importBackup(QJsonArray{malformed}));
        QCOMPARE(reopenedSparse.backupEntries(), sparseNavigation.backupEntries());
    }
    older.insert("lastAccessedTime", 999);
    older.insert("address", "Older");
    QVERIFY(metadataHistory.importBackup(QJsonArray{older}));
    QCOMPARE(metadataHistory.backupEntries().first().toObject(), androidEntry);
    auto newer = androidEntry;
    newer.insert("lastAccessedTime", 1001);
    newer.insert("address", "Newer");
    QVERIFY(metadataHistory.importBackup(QJsonArray{newer}));
    SearchHistory metadataReloaded(directory.filePath("metadata/navigation.json"), nullptr, nullptr,
                                   SearchHistory::Source::Navigation);
    QCOMPARE(metadataReloaded.backupEntries().first().toObject(), newer);

    // A bad item must not leave the preceding valid item partially imported.
    const auto beforeBatch = metadataHistory.backupEntries();
    auto validBatchEntry = androidEntry;
    validBatchEntry.insert("pointDescription", "location#Harbour");
    validBatchEntry.insert("displayName", "Harbour");
    validBatchEntry.insert("latitude", 7.0);
    auto invalidBatchEntry = androidEntry;
    invalidBatchEntry.insert("latitude", 999);
    QVERIFY(!metadataHistory.importBackup(QJsonArray{validBatchEntry, invalidBatchEntry}));
    QCOMPARE(metadataHistory.backupEntries(), beforeBatch);
    SearchHistory afterRejectedBatch(directory.filePath("metadata/navigation.json"), nullptr, nullptr,
                                     SearchHistory::Source::Navigation);
    QCOMPARE(afterRejectedBatch.backupEntries(), beforeBatch);
    QVERIFY(metadataHistory.importBackup(QJsonArray{validBatchEntry}));
    SearchHistory afterValidBatch(directory.filePath("metadata/navigation.json"), nullptr, nullptr,
                                  SearchHistory::Source::Navigation);
    QCOMPARE(afterValidBatch.backupEntries(), metadataHistory.backupEntries());
    QCOMPARE(afterValidBatch.count(), 2);

    SearchHistory fallbackSource(directory.filePath("metadata/search-fallback.json"));
    auto unknownSource = androidEntry;
    unknownSource.insert("source", "future-source");
    QVERIFY(fallbackSource.importBackup(QJsonArray{unknownSource}));
    QCOMPARE(fallbackSource.backupEntries().first().toObject().value("source").toString(), QStringLiteral("SEARCH"));
    SearchHistory fallbackReloaded(directory.filePath("metadata/search-fallback.json"));
    QCOMPARE(fallbackReloaded.count(), 1);
    QVERIFY(!metadataHistory.importBackup(QJsonArray{unknownSource}));
    auto navigationSource = androidEntry;
    navigationSource.insert("source", "navigation");
    QVERIFY(!fallbackSource.importBackup(QJsonArray{navigationSource}));
    QCOMPARE(fallbackSource.count(), 1);
    SearchHistory unnamed(directory.filePath("unnamed/navigation.json"), nullptr, nullptr,
                          SearchHistory::Source::Navigation);
    auto first = androidEntry;
    first.insert("pointDescription", "location#");
    first.remove("displayName");
    auto second = first;
    second.insert("latitude", 7.0);
    auto typed = first;
    typed.insert("pointDescription", "poi.Historic landmark##icon");
    QVERIFY(unnamed.importBackup(QJsonArray{first, second, typed}));
    QCOMPARE(unnamed.count(), 3);
    QCOMPARE(unnamed.matching("5.00000, 6.00000").size(), 1);
    QCOMPARE(unnamed.matching("Historic landmark").size(), 1);
    QVERIFY(unnamed.importBackup(QJsonArray{first, typed}));
    QCOMPARE(unnamed.count(), 3);
    SearchHistory reloadedUnnamed(directory.filePath("unnamed/navigation.json"), nullptr, nullptr,
                                  SearchHistory::Source::Navigation);
    QCOMPARE(reloadedUnnamed.backupEntries(), unnamed.backupEntries());
    const auto exported = reloadedUnnamed.backupEntries();
    QCOMPARE(std::count(exported.cbegin(), exported.cend(), QJsonValue(typed)), 1);
    auto invalid = first;
    invalid.insert("latitude", 999);
    QVERIFY(!unnamed.importBackup(QJsonArray{invalid}));
    invalid = first;
    invalid.remove("pointDescription");
    QVERIFY(!unnamed.importBackup(QJsonArray{invalid}));
    QCOMPARE(unnamed.count(), 3);

    const auto malformed = directory.filePath("malformed.osf");
    QVERIFY(writeFile(malformed, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","file":"search_history.json"},{"type":"NAVIGATION_HISTORY","file":"navigation_history.json"}]})"},
        {"search_history.json", R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#New","lastAccessedTime":1}]})"},
        {"navigation_history.json", R"({"items":[{"latitude":999,"longitude":2,"pointDescription":"location#Bad","lastAccessedTime":1}]})"}
    })));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(malformed), false, false, false, false, true, false, false, false, true));
    QCOMPARE(restoredSearch.count(), 1);
    QCOMPARE(restoredNavigation.count(), 1);

    const auto wrongSource = directory.filePath("wrong-source.osf");
    QVERIFY(writeFile(wrongSource, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","file":"navigation_history.json"}]})"},
        {"navigation_history.json", R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#Wrong","lastAccessedTime":1,"source":"SEARCH"}]})"}
    })));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(wrongSource), false, false, false, false, false, false, false, false, true));
    QCOMPARE(restoredNavigation.count(), 1);
    const auto invalidSource = directory.filePath("invalid-source.osf");
    QVERIFY(writeFile(invalidSource, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","file":"navigation_history.json"}]})"},
        {"navigation_history.json", R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#Wrong","lastAccessedTime":1,"source":42}]})"}
    })));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(invalidSource), false, false, false, false, false, false, false, false, true));
    QCOMPARE(restoredNavigation.count(), 1);

    const auto mixedRoads = directory.filePath("roads-and-navigation.osf");
    QVERIFY(writeFile(mixedRoads, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","file":"navigation_history.json"},{"type":"AVOID_ROADS","file":"avoid_roads.json"}]})"},
        {"navigation_history.json", R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#New","lastAccessedTime":1,"source":"NAVIGATION"}]})"},
        {"avoid_roads.json", R"({"items":[{"latitude":1,"longitude":2,"roadId":999,"name":"Road","appModeKey":"car"}]})"}
    })));
    restored.setRoutePlanner(&planner);
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(mixedRoads), false, false, false, false, false, false, false, true, true));
    QVERIFY(restored.error().contains(QStringLiteral("Restore avoided roads separately")));
    QCOMPARE(restoredNavigation.count(), 1);
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());

    const auto mixedStyle = directory.filePath("style-and-navigation.osf");
    QVERIFY(writeFile(mixedStyle, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","file":"navigation_history.json"},{"type":"FILE","subtype":"rendering_style","file":"rendering/custom.render.xml"}]})"},
        {"navigation_history.json", R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#New","lastAccessedTime":1,"source":"NAVIGATION"}]})"},
        {"rendering/custom.render.xml", R"(<renderingStyle name="custom" depends="default"/>)"}
    })));
    const auto styleDir = directory.filePath("restored/rendering");
    restored.setStyleDirectory(styleDir);
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(mixedStyle), false, false, false, false, false, true, false, false, true));
    QVERIFY(restored.error().contains(QStringLiteral("Restore map resources separately")));
    QCOMPARE(restoredNavigation.count(), 1);
    QVERIFY(!QFileInfo::exists(styleDir + "/custom.render.xml"));

    QSettings settings(directory.filePath("history-settings.ini"), QSettings::IniFormat);
    SearchHistory disabledSearch(directory.filePath("disabled-search.json"), &settings);
    SearchHistory independentNavigation(directory.filePath("independent-navigation.json"), &settings, nullptr,
                                        SearchHistory::Source::Navigation);
    disabledSearch.setEnabled(false);
    QVERIFY(independentNavigation.enabled());
    QVERIFY(independentNavigation.record("Independent", {}, {3.0, 4.0}));
    QCOMPARE(independentNavigation.count(), 1);

    const auto blockedParent = directory.filePath("blocked");
    QVERIFY(writeFile(blockedParent, QByteArrayLiteral("not a directory")));
    SearchHistory blockedNavigation(blockedParent + "/navigation.json", nullptr, nullptr,
                                    SearchHistory::Source::Navigation);
    Favorites rollbackFavorites(directory.filePath("rollback/favorites.gpx"));
    Tracks rollbackTracks(directory.filePath("rollback/tracks"));
    SearchHistory rollbackSearch(directory.filePath("rollback/search.json"));
    QVERIFY(rollbackSearch.record("Existing", {}, {4.0, 5.0}));
    const auto before = rollbackSearch.backupEntries();
    PlaceBackup rollbackBackup(rollbackFavorites, rollbackTracks);
    rollbackBackup.setSearchHistory(&rollbackSearch);
    rollbackBackup.setNavigationHistory(&blockedNavigation);
    QVERIFY(!rollbackBackup.importSelected(archive, false, false, false, false, true, false, false, false, true));
    QCOMPARE(rollbackSearch.backupEntries(), before);
    SearchHistory rollbackReloaded(directory.filePath("rollback/search.json"));
    QCOMPARE(rollbackReloaded.backupEntries(), before);
}

void MapViewTest::roundTripsBackupStyles()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto sourceDir = directory.filePath("source/rendering");
    QVERIFY(QDir().mkpath(sourceDir));
    const auto style = QByteArrayLiteral("<renderingStyle name=\"custom\" depends=\"default\"/>");
    QVERIFY(writeFile(sourceDir + "/custom.render.xml", style));
    Favorites favorites(directory.filePath("source/favorites.gpx"));
    Tracks tracks(directory.filePath("source/tracks"));
    PlaceBackup backup(favorites, tracks);
    backup.setStyleDirectory(sourceDir);
    const auto archive = QUrl::fromLocalFile(directory.filePath("styles.osf"));
    QVERIFY2(backup.exportSelected(archive, false, false, false, false, false, true), qPrintable(backup.error()));
    const auto item = OsfArchive::readManifest(archive.toLocalFile()).value("items").toArray().first().toObject();
    QCOMPARE(item.value("subtype").toString(), QStringLiteral("rendering_style"));
    Favorites targetFavorites(directory.filePath("target/favorites.gpx"));
    Tracks targetTracks(directory.filePath("target/tracks"));
    PlaceBackup target(targetFavorites, targetTracks);
    const auto targetDir = directory.filePath("target/rendering");
    target.setStyleDirectory(targetDir);
    QVERIFY(!target.importSelected(archive, false, true, false));
    QVERIFY(!QFileInfo::exists(targetDir + "/custom.render.xml"));
    QVERIFY2(target.importSelected(archive, false, false, false, false, false, true), qPrintable(target.error()));
    QFile imported(targetDir + "/custom.render.xml");
    QVERIFY(imported.open(QIODevice::ReadOnly));
    QCOMPARE(imported.readAll(), style);
    QVERIFY(!target.importSelected(archive, false, false, false, false, false, true));
    QCOMPARE(imported.size(), style.size());
    const auto dependencies = directory.filePath("dependencies.osf");
    QVERIFY(writeFile(dependencies, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FILE","subtype":"rendering_style","file":"rendering/child.render.xml"},{"type":"FILE","subtype":"rendering_style","file":"rendering/parent.render.xml"}]})"},
        {"rendering/child.render.xml", "<renderingStyle name=\"child\" depends=\"parent\"/>"},
        {"rendering/parent.render.xml", "<renderingStyle name=\"parent\" depends=\"default\"/>"}
    })));
    QVERIFY2(target.importSelected(QUrl::fromLocalFile(dependencies), false, false, false, false, false, true), qPrintable(target.error()));
    QVERIFY(QFileInfo::exists(targetDir + "/parent.render.xml"));
    QVERIFY(QFileInfo::exists(targetDir + "/child.render.xml"));
}

void MapViewTest::roundTripsBackupMaps()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto sourceDir = directory.filePath("source/maps");
    QVERIFY(QDir().mkpath(sourceDir));
    QVERIFY(QFile::copy(QStringLiteral(OSMLIN_TEST_MAP), sourceDir + "/Region.obf"));
    Favorites favorites(directory.filePath("source/favorites.gpx"));
    Tracks tracks(directory.filePath("source/tracks"));
    PlaceBackup source(favorites, tracks);
    source.setMapDirectory(sourceDir);
    const auto archive = QUrl::fromLocalFile(directory.filePath("maps.osf"));
    QVERIFY2(source.exportSelected(archive, false, false, false, false, false, false, true), qPrintable(source.error()));
    Favorites targetFavorites(directory.filePath("target/favorites.gpx"));
    Tracks targetTracks(directory.filePath("target/tracks"));
    PlaceBackup target(targetFavorites, targetTracks);
    const auto targetDir = directory.filePath("target/maps");
    target.setMapDirectory(targetDir);
    QVERIFY(!target.importSelected(archive, false, true, false));
    QVERIFY(!QFileInfo::exists(targetDir + "/Region.obf"));
    QVERIFY2(target.importSelected(archive, false, false, false, false, false, false, true), qPrintable(target.error()));
    QVERIFY(QFileInfo::exists(targetDir + "/Region.obf"));
    QVERIFY(!target.importSelected(archive, false, false, false, false, false, false, true));
    const auto mixed = directory.filePath("mixed.osf");
    QFile mapFile(sourceDir + "/Region.obf");
    QVERIFY(mapFile.open(QIODevice::ReadOnly));
    QVERIFY(writeFile(mixed, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"FILE","subtype":"obf_map","file":"/New.obf"}]})"},
        {"New.obf", mapFile.readAll()},
        {"favorites.gpx", androidFavoriteGpx}
    })));
    QVERIFY(targetFavorites.add("Existing", "Kept", {24.15, 56.93}));
    const auto existingMap = targetDir + "/Region.obf";
    QFile beforeMap(existingMap);
    QVERIFY(beforeMap.open(QIODevice::ReadOnly));
    const auto existingBytes = beforeMap.readAll();
    beforeMap.close();
    QVERIFY(!target.importSelected(QUrl::fromLocalFile(mixed), true, false, false, false, false, false, true));
    QVERIFY(target.error().contains("separately"));
    QVERIFY(!QFileInfo::exists(targetDir + "/New.obf"));
    QCOMPARE(targetFavorites.rowCount(), 1);
    QFile afterMap(existingMap);
    QVERIFY(afterMap.open(QIODevice::ReadOnly));
    QCOMPARE(afterMap.readAll(), existingBytes);
    const auto bad = directory.filePath("bad.osf");
    QVERIFY(writeFile(bad, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"FILE","subtype":"obf_map","file":"/Bad.obf"}]})"},
        {"Bad.obf", "not a map"},
        {"favorites.gpx", androidFavoriteGpx}
    })));
    QVERIFY(!target.importSelected(QUrl::fromLocalFile(bad), true, false, false, false, false, false, true));
    QVERIFY(!QFileInfo::exists(targetDir + "/Bad.obf"));
    QCOMPARE(targetFavorites.rowCount(), 1);
}

void MapViewTest::roundTripsAndroidPlaceBackup()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    {
        Tracks namedTracks(directory.filePath(QStringLiteral("named/tracks")));
        Favorites namedFavorites(directory.filePath(QStringLiteral("named/favorites.gpx")));
        PlaceBackup namedBackup(namedFavorites, namedTracks);
        const auto named = directory.filePath(QStringLiteral("named.osf"));
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"FILE","subtype":"gpx","name":"tracks/Legacy.gpx"}]})"},
            {"tracks/Legacy.gpx", waypointGroupGpx}
        })));
        QVERIFY2(namedBackup.importSelected(QUrl::fromLocalFile(named), false, true, false), qPrintable(namedBackup.error()));
        QCOMPARE(namedTracks.rowCount(), 1);
        QCOMPARE(namedTracks.fileName(0), QStringLiteral("Legacy.gpx"));
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"GPX","name":"../escape.gpx"}]})"},
            {"../escape.gpx", waypointGroupGpx}
        })));
        QVERIFY(!namedBackup.importSelected(QUrl::fromLocalFile(named), false, true, false));
        QCOMPARE(namedTracks.rowCount(), 1);
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"GPX","name":"missing.gpx","file":"tracks/Actual.gpx"}]})"},
            {"tracks/Actual.gpx", waypointGroupGpx}
        })));
        QVERIFY2(namedBackup.importSelected(QUrl::fromLocalFile(named), false, true, false), qPrintable(namedBackup.error()));
        QCOMPARE(namedTracks.rowCount(), 2);
        QVERIFY(namedTracks.rowForFile(QStringLiteral("Actual.gpx")) >= 0);
    }
    {
        const auto legacyArchive = directory.filePath(QStringLiteral("legacy.osf"));
        Favorites legacyFavorites(directory.filePath(QStringLiteral("legacy/favorites.gpx")));
        Tracks legacyTracks(directory.filePath(QStringLiteral("legacy/tracks")));
        PlaceBackup legacy(legacyFavorites, legacyTracks);
        QVERIFY(writeFile(legacyArchive, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","name":"favorites-Legacy"}]})"},
            {"favorites-Legacy.gpx", androidFavoriteGpx}
        })));
        QVERIFY2(legacy.importArchive(QUrl::fromLocalFile(legacyArchive)), qPrintable(legacy.error()));
        QCOMPARE(legacyFavorites.rowCount(), 1);
        QVERIFY(writeFile(legacyArchive, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","name":"../escape"}]})"},
            {"../escape.gpx", androidFavoriteGpx}
        })));
        QVERIFY(!legacy.importArchive(QUrl::fromLocalFile(legacyArchive)));
        QCOMPARE(legacyFavorites.rowCount(), 1);
        QVERIFY(writeFile(legacyArchive, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","name":"favorites-Legacy","file":""}]})"},
            {"favorites-Legacy.gpx", androidFavoriteGpx}
        })));
        QVERIFY(!legacy.importArchive(QUrl::fromLocalFile(legacyArchive)));
        QCOMPARE(legacyFavorites.rowCount(), 1);
    }
    const auto archive = directory.filePath(QStringLiteral("android.osf"));
    QVERIFY(writeFile(archive, archiveBytes({
        {"android.osf/items.json", androidBackupManifest},
        {"android.osf/tracks/Trips.osf/River.gpx", waypointGroupGpx},
        {"android.osf/favorites-Walks.gpx", androidFavoriteGpx},
        {"android.osf/general_settings.json", "{}"}
    })));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const auto trackDirectory = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(trackDirectory);
    PlaceBackup backup(favorites, tracks);
    QVERIFY(favorites.add(QStringLiteral("Old bridge"), QStringLiteral("Walks"), {24.15, 56.93}));
    const auto trackPath = directory.filePath(QStringLiteral("River.gpx"));
    QVERIFY(writeFile(trackPath, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(trackPath)));
    QVERIFY(tracks.createFolder({}, QStringLiteral("Trips.osf")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(trackPath), QStringLiteral("Trips.osf")));
    QVERIFY2(backup.importArchive(QUrl::fromLocalFile(archive)), qPrintable(backup.error()));
    QCOMPARE(favorites.rowCount(), 2);
    QVERIFY(favorites.groups().contains(QStringLiteral("Walks (1)")));
    QCOMPARE(tracks.rowCount(), 3);
    QCOMPARE(tracks.fileName(2), QStringLiteral("Trips.osf/River (2).gpx"));
    QCOMPARE(tracks.appearance(2).value(QStringLiteral("color")).toString(), QStringLiteral("#80665544"));
    QCOMPARE(tracks.appearance(2).value(QStringLiteral("width")).toString(), QStringLiteral("12"));
    QFile imported(QDir(trackDirectory).filePath(tracks.fileName(2)));
    QVERIFY(imported.open(QIODevice::ReadOnly));
    QCOMPARE(imported.readAll(), waypointGroupGpx);

    const auto target = QUrl::fromLocalFile(directory.filePath(QStringLiteral("roundtrip.osf")));
    QVERIFY2(backup.exportArchive(target), qPrintable(backup.error()));
    Favorites restoredFavorites(directory.filePath(QStringLiteral("restored/favorites.gpx")));
    Tracks restoredTracks(directory.filePath(QStringLiteral("restored/tracks")));
    PlaceBackup restored(restoredFavorites, restoredTracks);
    QVERIFY2(restored.importArchive(target), qPrintable(restored.error()));
    QCOMPARE(restoredFavorites.rowCount(), 2);
    QCOMPARE(restoredFavorites.groups(), favorites.groups());
    QCOMPARE(restoredTracks.rowCount(), 3);
    QCOMPARE(restoredTracks.folders(), QStringList{QStringLiteral("Trips.osf")});
    QCOMPARE(restoredTracks.appearance(restoredTracks.rowForFile(tracks.fileName(2))), tracks.appearance(2));
    const auto selected = QUrl::fromLocalFile(directory.filePath(QStringLiteral("favorites-only.osf")));
    QVERIFY(favorites.add("Nested", "Trips/River", {24.15, 56.93}));
    QVERIFY(favorites.add("Literal", "Trips_%_River", {24.15, 56.93}));
    QVERIFY2(backup.exportSelected(selected, true, false, false), qPrintable(backup.error()));
    const auto items = OsfArchive::readManifest(selected.toLocalFile()).value("items").toArray();
    QCOMPARE(items.size(), 4);
    QSet<QString> paths;
    for (const auto &item : items) {
        QCOMPARE(item.toObject().value("type").toString(), QStringLiteral("FAVOURITES"));
        paths.insert(item.toObject().value("file").toString());
    }
    QCOMPARE(paths.size(), items.size());
    QVERIFY(paths.contains("favorites-Trips_%_River.gpx"));
    QVERIFY(paths.contains("favorites-Walks.gpx"));
    QVERIFY(paths.contains("favorites-Walks (1).gpx"));
    Favorites selectedFavorites(directory.filePath(QStringLiteral("selected/favorites.gpx")));
    Tracks selectedTracks(directory.filePath(QStringLiteral("selected/tracks")));
    PlaceBackup selection(selectedFavorites, selectedTracks);
    QVERIFY(selectedFavorites.add("Local", "Walks", {24.15, 56.93}));
    QVERIFY2(selection.importArchive(selected), qPrintable(selection.error()));
    QCOMPARE(selectedFavorites.rowCount(), 5);
    QCOMPARE(selectedFavorites.groups(), (QStringList{"Trips/River", "Trips_%_River", "Walks", "Walks (1)", "Walks (2)"}));
    const auto findName = [&selectedFavorites](const QString &group) {
        for (int row = 0; row < selectedFavorites.rowCount(); ++row) {
            const auto details = selectedFavorites.favoriteDetails(row);
            if (details.value("group").toString() == group)
                return details.value("name").toString();
        }
        return QString{};
    };
    QCOMPARE(findName("Walks (1)"), QStringLiteral("Bridge"));
    QCOMPARE(findName("Walks (2)"), QStringLiteral("Old bridge"));
    QCOMPARE(findName("Trips/River"), QStringLiteral("Nested"));
    QCOMPARE(findName("Trips_%_River"), QStringLiteral("Literal"));
    QCOMPARE(selectedTracks.rowCount(), 0);
    QVERIFY2(selection.importSelected(QUrl::fromLocalFile(archive), false, true, false), qPrintable(selection.error()));
    QCOMPARE(selectedFavorites.rowCount(), 5);
    QCOMPARE(selectedTracks.rowCount(), 1);
    QVERIFY(!selection.importSelected(selected, false, false, false));
    QVERIFY(!selection.exportSelected(selected, false, false, false));
    const auto blockedPath = directory.filePath(QStringLiteral("existing.osf"));
    QVERIFY(writeFile(blockedPath, "keep"));
    QVERIFY(QFile::remove(imported.fileName()));
    QVERIFY(!backup.exportArchive(QUrl::fromLocalFile(blockedPath)));
    QFile blocked(blockedPath);
    QVERIFY(blocked.open(QIODevice::ReadOnly));
    QCOMPARE(blocked.readAll(), QByteArray("keep"));

    // Android detects groups from waypoint types even without points_groups.
    // Identity is name + category, not coordinates; duplicate names within an
    // incoming group are ignored, while a conflicting group gets a fresh name.
    const auto conflicts = directory.filePath(QStringLiteral("conflicts.osf"));
    const auto conflictGpx = QByteArrayLiteral(R"(<gpx version="1.1" xmlns:osmand="https://osmand.net">
        <wpt lat="1" lon="2"><name>Same</name><type>Walks</type></wpt>
        <wpt lat="3" lon="4"><name>Same</name><type>Walks</type></wpt>
        <wpt lat="5" lon="6"><name>Other</name><type>Walks (1)</type></wpt>
        <wpt lat="7" lon="8"><name>Default</name></wpt>
        <wpt lat="9" lon="10"><name>home</name><type>personal</type><extensions>
          <osmand:point_type>home</osmand:point_type></extensions></wpt>
        </gpx>)");
    QVERIFY(writeFile(conflicts, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"}]})"},
        {"favorites.gpx", conflictGpx}
    })));
    Favorites identity(directory.filePath(QStringLiteral("identity/favorites.gpx")));
    Tracks identityTracks(directory.filePath(QStringLiteral("identity/tracks")));
    PlaceBackup identityBackup(identity, identityTracks);
    QVERIFY(identity.add("Local", "Walks", {2, 1}));
    QVERIFY(identity.add("Local default", {}, {2, 1}));
    QVERIFY(identity.add("Old personal", "personal", {2, 1}));
    QVERIFY2(identityBackup.importArchive(QUrl::fromLocalFile(conflicts)), qPrintable(identityBackup.error()));
    QCOMPARE(identity.rowCount(), 6);
    QVERIFY(identity.groups().contains("Walks (1)"));
    QVERIFY(identity.groups().contains("Walks (2)"));
    QVERIFY(identity.groups().contains(" (1)"));
    Favorites reopenedIdentity(directory.filePath(QStringLiteral("identity/favorites.gpx")));
    QCOMPARE(reopenedIdentity.rowCount(), 6);
    QCOMPARE(reopenedIdentity.groups(), identity.groups());
    int sameCount = 0;
    for (int row = 0; row < reopenedIdentity.rowCount(); ++row) {
        const auto details = reopenedIdentity.favoriteDetails(row);
        QVERIFY(details.value("name").toString() != "Old personal");
        if (details.value("name").toString() == "Same") {
            ++sameCount;
            QCOMPARE(details.value("group").toString(), QStringLiteral("Walks (2)"));
            QCOMPARE(details.value("location").toPointF(), QPointF(2, 1));
        }
    }
    QCOMPARE(sameCount, 1);
}

void MapViewTest::roundTripsProfilesInPlaceBackup()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("export.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setActive("car");
    profiles.setDistanceUnit(UnitFormatter::MilesFeet);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks, &profiles);
    QVERIFY(favorites.add("Bridge", "Walks", {24.15, 56.93}));
    auto destination = QUrl::fromLocalFile(directory.filePath("complete.osf"));
    QVERIFY2(backup.exportSelected(destination, true, false, false, true), qPrintable(backup.error()));
    const auto exported = ProfileArchive::read(destination.toLocalFile());
    QVERIFY(exported);
    QCOMPARE(exported->size(), 1);
    QCOMPARE(exported->first().preferences.value("default_metric_system").toString(),
             QStringLiteral("MILES_AND_FEET"));

    QSettings restoredSettings(directory.filePath("import.ini"), QSettings::IniFormat);
    ApplicationProfiles restoredProfiles(restoredSettings);
    restoredProfiles.setActive("car");
    restoredProfiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    Favorites restoredFavorites(directory.filePath("restored/favorites.gpx"));
    Tracks restoredTracks(directory.filePath("restored/tracks"));
    PlaceBackup restore(restoredFavorites, restoredTracks, &restoredProfiles);

    auto broken = QUrl::fromLocalFile(directory.filePath("broken-profile.osf"));
    QVERIFY(writeFile(broken.toLocalFile(), archiveBytes({
        {"items.json", R"({"version":3,"items":[
            {"type":"FAVOURITES","file":"favorites.gpx"},
            {"type":"PROFILE","file":"profile_car.json","appMode":{"stringKey":"car"}}
        ]})"},
        {"favorites.gpx", androidFavoriteGpx},
        {"profile_car.json", "[]"}
    })));
    QVERIFY(!restore.importSelected(broken, true, false, false, true));
    QCOMPARE(restoredFavorites.rowCount(), 0);
    QVERIFY2(restore.importSelected(broken, true, false, false), qPrintable(restore.error()));
    QCOMPARE(restoredFavorites.rowCount(), 1);

    const auto invalidOwner = QUrl::fromLocalFile(directory.filePath("invalid-owner.osf"));
    QVERIFY(writeFile(invalidOwner.toLocalFile(), archiveBytes({
        {"items.json", R"({"version":3,"items":[
            {"type":"FAVOURITES","file":"favorites.gpx"},
            {"type":"PROFILE","pluginId":{},"appMode":{"stringKey":"car"}}
        ]})"},
        {"favorites.gpx", androidFavoriteGpx}
    })));
    Favorites invalidFavorites(directory.filePath("invalid-owner/favorites.gpx"));
    Tracks invalidTracks(directory.filePath("invalid-owner/tracks"));
    PlaceBackup invalidRestore(invalidFavorites, invalidTracks, &restoredProfiles);
    QVERIFY(!invalidRestore.importSelected(invalidOwner, true, false, false, true));
    QCOMPARE(invalidFavorites.rowCount(), 0);
    QVERIFY2(invalidRestore.importSelected(invalidOwner, true, false, false, false), qPrintable(invalidRestore.error()));
    QCOMPARE(invalidFavorites.rowCount(), 1);

    int malformedIndex = 0;
    for (const QByteArray field : {QByteArray(R"("prefs":[])"), QByteArray(R"("prefs":null)"),
                                   QByteArray(R"("file":17)"), QByteArray(R"("file":null)")}) {
        const auto invalidMetadata = QUrl::fromLocalFile(directory.filePath("invalid-metadata.osf"));
        const auto manifest = QByteArray(R"({"version":3,"items":[
            {"type":"FAVOURITES","file":"favorites.gpx"},
            {"type":"PROFILE","appMode":{"stringKey":"car"},)") + field + R"(}
        ]})";
        QVERIFY(writeFile(invalidMetadata.toLocalFile(), archiveBytes({
            {"items.json", manifest}, {"favorites.gpx", androidFavoriteGpx}
        })));
        const auto subdir = QStringLiteral("invalid-metadata-%1").arg(malformedIndex++);
        Favorites otherFavorites(directory.filePath(subdir + "/favorites.gpx"));
        Tracks otherTracks(directory.filePath(subdir + "/tracks"));
        PlaceBackup otherRestore(otherFavorites, otherTracks, &restoredProfiles);
        QVERIFY(!otherRestore.importSelected(invalidMetadata, true, false, false, true));
        QCOMPARE(otherFavorites.rowCount(), 0);
        QVERIFY(otherRestore.importSelected(invalidMetadata, true, false, false, false));
        QCOMPARE(otherFavorites.rowCount(), 1);
    }

    QVERIFY2(restore.importSelected(destination, false, false, false, true), qPrintable(restore.error()));
    QCOMPARE(restoredFavorites.rowCount(), 1);
    QCOMPARE(restoredProfiles.active(), QStringLiteral("car"));
    QCOMPARE(restoredProfiles.distanceUnit(), UnitFormatter::KilometersMeters);
    restoredProfiles.setActive("car_1");
    QCOMPARE(restoredProfiles.active(), QStringLiteral("car_1"));
    QCOMPARE(restoredProfiles.distanceUnit(), UnitFormatter::MilesFeet);

    // Older mixed archives may omit the manifest version. Unselected broken
    // categories must not prevent a profile-only restore.
    const auto older = QUrl::fromLocalFile(directory.filePath("older.osf.zip"));
    QVERIFY(writeFile(older.toLocalFile(), archiveBytes({
        {"items.json", R"({"items":[
            {"type":"FAVOURITES","file":"missing.gpx"},
            {"type":"PROFILE","appMode":{"stringKey":"old","userProfileName":"DRIVING"},
             "prefs":{"future":{"nested":[1,true]}}}
        ]})"}
    })));
    restoredSettings.setValue("units/old_1/distance", 4);
    QVERIFY(!restore.importSelected(older, true, false, false, true));
    QCOMPARE(restoredFavorites.rowCount(), 1);
    QVERIFY2(restore.importSelected(older, false, false, false, true), qPrintable(restore.error()));
    QCOMPARE(restoredSettings.value("units/old_1/distance").toInt(), 4);
    restoredProfiles.setActive("old_2");
    QCOMPARE(restoredProfiles.active(), QStringLiteral("old_2"));
    const auto roundTripPath = directory.filePath("older-roundtrip.osf");
    QVERIFY(restoredProfiles.exportProfile(QUrl::fromLocalFile(roundTripPath)).isEmpty());
    const auto roundTrip = ProfileArchive::read(roundTripPath);
    QVERIFY(roundTrip && roundTrip->size() == 1);
    QCOMPARE(roundTrip->first().preferences.value("future").toObject()
                 .value("nested").toArray(), (QJsonArray{1, true}));
    QCOMPARE(restoredFavorites.rowCount(), 1);
}

void MapViewTest::roundTripsAndroidSmartFolderBackup()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = QUrl::fromLocalFile(directory.filePath(QStringLiteral("android.osf")));
    const auto records = R"({
        "track_filters_settings_pref":"[{\"folderName\":\"River walks\",\"creationTime\":1715850761874,\"filters\":[{\"filterType\":\"NAME\",\"value\":\"river\"},{\"filterType\":\"FOLDER\",\"selectedItems\":[\"Trips\"],\"isSelectAllItemsSelected\":false},{\"filterType\":\"LENGTH\",\"minValue\":0.0,\"maxValue\":700000.0,\"valueFrom\":1000.0,\"valueTo\":700000.0},{\"filterType\":\"DURATION\",\"minValue\":0,\"maxValue\":18000000,\"valueFrom\":0,\"valueTo\":7200000},{\"filterType\":\"MAX_ALTITUDE\",\"minValue\":0,\"maxValue\":12000,\"valueFrom\":100,\"valueTo\":3000},{\"filterType\":\"OTHER\",\"selectedParams\":[\"VISIBLE_ON_MAP\",\"WITH_WAYPOINTS\"]}]},{\"folderName\":\"Vehicle tracks\",\"creationTime\":1715850761874,\"organizeByParams\":{\"type\":\"LENGTH\",\"stepSize\":2000},\"filters\":[{\"filterType\":\"OTHER\",\"selectedParams\":[\"HAS_VEHICLE_METRICS\"]}]}]",
        "unrelated_android_setting":true
    })";
    const auto globalManifest = R"({"version":3,"items":[{"type":"GLOBAL","name":"general_settings"}]})";
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"android.osf/items.json", globalManifest}, {"android.osf/general_settings.json", records}
    })));
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(root);
    PlaceBackup backup(favorites, tracks);
    QVERIFY(tracks.smartFolders()->save({}, "River walks", {{"name", "local"}}));
    QVERIFY2(backup.importArchive(source), qPrintable(backup.error()));
    QCOMPARE(tracks.smartFolders()->names(), (QStringList{"River walks", "River walks (2)", "Vehicle tracks"}));
    const QVariantMap expected{{"name", "river"}, {"folder", "Trips"}, {"minDistance", 1000.0},
        {"maxDuration", 7200.0}, {"minAltitude", 100.0}, {"maxAltitude", 3000.0},
        {"visible", true}, {"waypoints", true}};
    QCOMPARE(tracks.smartFolders()->criteria("River walks (2)"), expected);
    // A present file field wins over name, including when it cannot be restored.
    const auto overriddenManifest = R"({"version":3,"items":[{"type":"GLOBAL","name":"general_settings","file":""}]})";
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"items.json", overriddenManifest}, {"general_settings.json", records}
    })));
    QVERIFY(!backup.importArchive(source));
    QCOMPARE(tracks.smartFolders()->criteria("River walks (2)"), expected);
    QVERIFY(tracks.smartFolders()->isSupported("River walks (2)"));
    const QVariantMap vehicleCriteria{{"vehicleMetrics", true}};
    QVERIFY(tracks.smartFolders()->isSupported("Vehicle tracks"));
    QCOMPARE(tracks.smartFolders()->criteria("Vehicle tracks"), vehicleCriteria);
    QVERIFY(tracks.smartFolders()->save({}, "Local date range",
        {{"from", "2024-06-02"}, {"to", "2024-07-07"}, {"minDuration", 0.0}, {"maxAltitude", -75.0}}));

    Tracks restarted(root);
    QCOMPARE(restarted.smartFolders()->criteria("Vehicle tracks"), vehicleCriteria);
    PlaceBackup reopened(favorites, restarted);
    const auto output = QUrl::fromLocalFile(directory.filePath(QStringLiteral("export.osf")));
    QVERIFY2(reopened.exportArchive(output), qPrintable(reopened.error()));
    Tracks restored(directory.filePath(QStringLiteral("restored")));
    PlaceBackup restore(favorites, restored);
    QVERIFY2(restore.importArchive(output), qPrintable(restore.error()));
    QCOMPARE(restored.smartFolders()->names(), restarted.smartFolders()->names());
    QCOMPARE(restored.smartFolders()->criteria("River walks (2)"), expected);
    QCOMPARE(restored.smartFolders()->criteria("Local date range"), restarted.smartFolders()->criteria("Local date range"));
    QCOMPARE(restored.smartFolders()->criteria("Vehicle tracks"), vehicleCriteria);

    QFile persisted(QDir(directory.filePath(QStringLiteral("restored"))).filePath("smart-folders.json"));
    QVERIFY(persisted.open(QIODevice::ReadOnly));
    const auto archived = QJsonDocument::fromJson(persisted.readAll()).object()
        .value("Vehicle tracks").toObject().value("android").toObject();
    const auto original = QJsonDocument::fromJson(QJsonDocument::fromJson(records).object()
        .value("track_filters_settings_pref").toString().toUtf8()).array().at(1).toObject();
    QCOMPARE(archived, original);

// Android sub-day endpoints remain exact through edits, restart and export.
    const QJsonObject partialDate{{"folderName", "Partial day"},
        {"filters", QJsonArray{QJsonObject{{"filterType", "DATE_CREATION"},
            {"valueFrom", 1388586638305.0}, {"valueTo", 1420036231189.0}}}},
        {"futureMetadata", QJsonObject{{"version", 7}}}};
    const QJsonObject extended{{"folderName", "Extended"},
        {"filters", QJsonArray{QJsonObject{{"filterType", "NAME"}, {"value", "river"},
            {"futureMetadata", QJsonObject{{"color", "blue"}}}}}}};
    const QJsonDocument extraSettings(QJsonObject{{"track_filters_settings_pref",
        QString::fromUtf8(QJsonDocument(QJsonArray{partialDate, extended}).toJson(QJsonDocument::Compact))}});
    const auto extraSource = QUrl::fromLocalFile(directory.filePath(QStringLiteral("extra.osf")));
    QVERIFY(writeFile(extraSource.toLocalFile(), archiveBytes({
        {"items.json", globalManifest}, {"general_settings.json", extraSettings.toJson()}
    })));
    QVERIFY2(restore.importArchive(extraSource), qPrintable(restore.error()));
QVERIFY(restored.smartFolders()->isSupported("Partial day"));
auto partialCriteria = restored.smartFolders()->criteria("Partial day");
QCOMPARE(partialCriteria.value("fromMillis").toLongLong(), qint64(1388586638305));
QCOMPARE(partialCriteria.value("toMillis").toLongLong(), qint64(1420036231189));
partialCriteria.insert("name", "walk");
QVERIFY(restored.smartFolders()->save("Partial day", "Partial day", partialCriteria));
    QVERIFY(restored.smartFolders()->save("Extended", "Extended", {{"name", "lake"}}));

    Tracks extensionRestart(directory.filePath(QStringLiteral("restored")));
QVERIFY(extensionRestart.smartFolders()->isSupported("Partial day"));
QCOMPARE(extensionRestart.smartFolders()->criteria("Partial day"), partialCriteria);
    QCOMPARE(extensionRestart.smartFolders()->criteria("Extended").value("name").toString(),
             QStringLiteral("lake"));
    persisted.close();
    QVERIFY(persisted.open(QIODevice::ReadOnly));
    const auto folders = QJsonDocument::fromJson(persisted.readAll()).object();
const auto partialSaved = folders.value("Partial day").toObject().value("android").toObject();
QCOMPARE(partialSaved.value("futureMetadata"), partialDate.value("futureMetadata"));
const auto partialFilters = partialSaved.value("filters").toArray();
QVERIFY(std::any_of(partialFilters.begin(), partialFilters.end(), [](const QJsonValue &item) {
    const auto filter = item.toObject();
    return filter.value("filterType").toString() == "DATE_CREATION"
        && filter.value("valueFrom").toInteger() == qint64(1388586638305)
        && filter.value("valueTo").toInteger() == qint64(1420036231189);
}));
    const auto filters = folders.value("Extended").toObject().value("android").toObject()
        .value("filters").toArray();
    QCOMPARE(filters.size(), 1);
    const auto filter = filters.first().toObject();
    QCOMPARE(filter.value("value").toString(), QStringLiteral("lake"));
    const QJsonObject expectedMetadata{{"color", "blue"}};
    QCOMPARE(filter.value("futureMetadata").toObject(), expectedMetadata);
}

void MapViewTest::rejectsInvalidSmartFolderBackup()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = QUrl::fromLocalFile(directory.filePath(QStringLiteral("android.osf")));
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(root);
    PlaceBackup backup(favorites, tracks);
    const auto manifest = R"({"version":3,"items":[{"type":"GLOBAL","file":"general_settings.json"},
        {"type":"GPX","file":"/tracks/Hikes/River.gpx","subtype":"gpx"}]})";
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"items.json", manifest}, {"general_settings.json", R"({"track_filters_settings_pref":[{}]})"},
        {"tracks/Hikes/River.gpx", waypointGroupGpx}
    })));
    QVERIFY(!backup.importArchive(source));
    QVERIFY(backup.error().contains("smart folder"));
    QCOMPARE(tracks.rowCount(), 0);
    QVERIFY(tracks.folders().isEmpty());

    // Android decodes a nullable smart-folder list as an empty collection.
    QVERIFY(tracks.smartFolders()->save({}, "Existing", {{"name", "local"}}));
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"items.json", manifest}, {"general_settings.json", R"({"track_filters_settings_pref":"  null "})"},
        {"tracks/Hikes/River.gpx", waypointGroupGpx}
    })));
    QVERIFY2(backup.importArchive(source), qPrintable(backup.error()));
    QCOMPARE(tracks.smartFolders()->names(), QStringList{"Existing"});
    QCOMPARE(tracks.rowCount(), 1);
    Tracks reopened(root);
    QCOMPARE(reopened.smartFolders()->names(), QStringList{"Existing"});
    QVERIFY(tracks.removeTrack(0));
    QVERIFY(tracks.removeFolder(QStringLiteral("Hikes")));
    QVERIFY(tracks.smartFolders()->remove("Existing"));
    QVERIFY(QFile::remove(QDir(root).filePath("smart-folders.json")));

    // An unselected GLOBAL item must not prevent restoring the selected track.
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"items.json", manifest}, {"tracks/Hikes/River.gpx", waypointGroupGpx}
    })));
    QVERIFY2(backup.importSelected(source, false, true, false), qPrintable(backup.error()));
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(tracks.removeTrack(0));
    QVERIFY(tracks.removeFolder(QStringLiteral("Hikes")));

    const auto records = R"({"track_filters_settings_pref":"[{\"folderName\":\"Hikes\",\"filters\":[]}]"})";
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"items.json", manifest}, {"general_settings.json", records}, {"tracks/Hikes/River.gpx", waypointGroupGpx}
    })));
    const auto settings = QDir(root).filePath("smart-folders.json");
    QVERIFY(QDir().mkpath(settings));
    QVERIFY(!backup.importArchive(source));
    QVERIFY(backup.error().contains("smart folders"));
    QCOMPARE(tracks.rowCount(), 0);
    QVERIFY(tracks.folders().isEmpty());
    QVERIFY(tracks.smartFolders()->names().isEmpty());
}

void MapViewTest::rejectsBrokenPlaceBackup_data()
{
    using namespace MapDownloadFixtures;
    QTest::addColumn<QByteArray>("bytes");
    QTest::newRow("non-zip") << QByteArray("invalid");
    QTest::newRow("duplicate manifest") << archiveBytes({
        {"items.json", androidBackupManifest}, {"items.json", androidBackupManifest},
        {"favorites-Walks.gpx", androidFavoriteGpx}, {"tracks/Trips.osf/River.gpx", waypointGroupGpx},
        {"general_settings.json", "{}"}
    });
    auto truncated = archiveBytes({
        {"items.json", androidBackupManifest}, {"favorites-Walks.gpx", androidFavoriteGpx},
        {"tracks/Trips.osf/River.gpx", waypointGroupGpx}, {"general_settings.json", "{}"}
    });
    truncated.truncate(truncated.lastIndexOf(QByteArrayLiteral("PK\x05\x06")));
    QTest::newRow("interrupted archive") << truncated;
    QTest::newRow("missing track") << archiveBytes({
        {"items.json", androidBackupManifest}, {"favorites-Walks.gpx", androidFavoriteGpx}
    });
    QTest::newRow("missing selected global settings") << archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"GLOBAL","file":"general_settings.json"},
            {"type":"GPX","file":"/tracks/River.gpx","subtype":"gpx"}]})"},
        {"tracks/River.gpx", waypointGroupGpx}
    });
    QTest::newRow("duplicate track") << archiveBytes({
        {"items.json", androidBackupManifest}, {"favorites-Walks.gpx", androidFavoriteGpx},
        {"tracks/Trips.osf/River.gpx", waypointGroupGpx}, {"tracks/Trips.osf/River.gpx", waypointGroupGpx}
    });
    QTest::newRow("traversal") << archiveBytes({
        {"items.json", R"({"items":[{"type":"GPX","file":"/tracks/../../River.gpx"}]})"},
        {"tracks/../../River.gpx", waypointGroupGpx}
    });
    QTest::newRow("invalid favorites") << archiveBytes({
        {"items.json", androidBackupManifest}, {"favorites-Walks.gpx", "<gpx><wpt><name>Broken"},
        {"tracks/Trips.osf/River.gpx", waypointGroupGpx}
    });
    QTest::newRow("invalid GPX structure") << archiveBytes({
        {"items.json", androidBackupManifest}, {"favorites-Walks.gpx", androidFavoriteGpx},
        {"tracks/Trips.osf/River.gpx", "<gpx><wpt><wpt/></wpt></gpx>"}
    });
}

void MapViewTest::rejectsBrokenPlaceBackup()
{
    QFETCH(QByteArray, bytes);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup backup(favorites, tracks);
    QVERIFY(favorites.add(QStringLiteral("Keep me"), {}, {24.15, 56.93}));
    const auto archive = directory.filePath(QStringLiteral("broken.osf"));
    QVERIFY(MapDownloadFixtures::writeFile(archive, bytes));
    QVERIFY(!backup.importArchive(QUrl::fromLocalFile(archive)));
    QVERIFY(!backup.error().isEmpty());
    QCOMPARE(favorites.rowCount(), 1);
    QCOMPARE(tracks.rowCount(), 0);
}

void MapViewTest::reportsUnsupportedBackupContents()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("partial.osf");
    QVERIFY(writeFile(path, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"GPX","file":"/tracks/a.gpx","subtype":"gpx","splitType":"distance"},{"type":"GLOBAL","file":"general_settings.json"},{"type":"ACTIVE_MARKERS","file":"missing.json"}]})"},
        {"favorites.gpx", androidFavoriteGpx}, {"tracks/a.gpx", waypointGroupGpx},
        {"general_settings.json", R"({"future_setting":123})"}
    })));
    Favorites favorites(directory.filePath("favorites-local.gpx"));
    Tracks tracks(directory.filePath("tracks-local"));
    PlaceBackup backup(favorites, tracks);
    QVERIFY2(backup.importSelected(QUrl::fromLocalFile(path), true, true, true), qPrintable(backup.error()));
    QCOMPARE(favorites.rowCount(), 1);
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(backup.result().contains("ACTIVE_MARKERS"));
    QVERIFY(backup.result().contains("splitType"));
    QVERIFY(backup.result().contains("future_setting"));

    const auto pluginArchive = directory.filePath("plugin-profile.osf");
    QVERIFY(writeFile(pluginArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"PROFILE","pluginId":"ski","file":"missing-profile.json"}]})"},
        {"favorites.gpx", androidFavoriteGpx}
    })));
    QSettings settings(directory.filePath("profiles.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    Favorites selectedFavorites(directory.filePath("selected.gpx"));
    Tracks selectedTracks(directory.filePath("selected-tracks"));
    PlaceBackup selected(selectedFavorites, selectedTracks, &profiles);
    QVERIFY2(selected.importSelected(QUrl::fromLocalFile(pluginArchive), true, false, false, true), qPrintable(selected.error()));
    QCOMPARE(selectedFavorites.rowCount(), 1);
    QVERIFY2(selected.result().contains("plugin", Qt::CaseInsensitive), qPrintable(selected.result()));
    Favorites unselectedFavorites(directory.filePath("unselected.gpx"));
    Tracks unselectedTracks(directory.filePath("unselected-tracks"));
    PlaceBackup unselected(unselectedFavorites, unselectedTracks, &profiles);
    QVERIFY2(unselected.importSelected(QUrl::fromLocalFile(pluginArchive), true, false, false, false), qPrintable(unselected.error()));
    QCOMPARE(unselectedFavorites.rowCount(), 1);
    QVERIFY(!unselected.result().contains("plugin", Qt::CaseInsensitive));
}

void MapViewTest::rollsBackPlaceBackupWhenFavoritesCannotBeSaved()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto archive = directory.filePath(QStringLiteral("android.osf"));
    QVERIFY(writeFile(archive, archiveBytes({
        {"items.json", androidBackupManifest},
        {"tracks/Trips.osf/River.gpx", waypointGroupGpx},
        {"favorites-Walks.gpx", androidFavoriteGpx},
        {"general_settings.json", "{}"}
    })));
    const auto favoritesPath = directory.filePath(QStringLiteral("favorites.gpx"));
    Favorites favorites(favoritesPath);
    const QDir tracksDirectory(directory.filePath(QStringLiteral("tracks")));
    Tracks tracks(tracksDirectory.path());
    PlaceBackup backup(favorites, tracks);
    const auto existingTrack = directory.filePath(QStringLiteral("Existing.gpx"));
    QVERIFY(writeFile(existingTrack, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(existingTrack)));
    QVERIFY(QDir().mkdir(favoritesPath)); // Make the atomic GPX replacement fail.

    QVERIFY(!backup.importArchive(QUrl::fromLocalFile(archive)));
    QCOMPARE(backup.error(), favorites.error());
    QCOMPARE(favorites.rowCount(), 0);
    QCOMPARE(tracks.rowCount(), 1);
    QCOMPARE(tracks.fileName(0), QStringLiteral("Existing.gpx"));
    QVERIFY(tracks.folders().isEmpty());
    QCOMPARE(tracksDirectory.entryList({QStringLiteral("*.gpx")}, QDir::Files),
             QStringList{QStringLiteral("Existing.gpx")});

    // History is written before favorites, and must be restored if favorites fail.
    const auto historyArchive = directory.filePath(QStringLiteral("history-and-favorites.osf"));
    QVERIFY(writeFile(historyArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"SEARCH_HISTORY","file":"history.json"}]})"},
        {"favorites.gpx", androidFavoriteGpx},
        {"history.json", R"({"items":[{"latitude":56.93,"longitude":24.15,"pointDescription":"location#Imported","lastAccessedTime":1}]})"}
    })));
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QVERIFY(history.record(QStringLiteral("Existing"), QStringLiteral("Local"), {24.15, 56.93}));
    backup.setSearchHistory(&history);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(historyArchive), true, false, false, false, true));
    QCOMPARE(history.count(), 1);
    QVERIFY(history.matching(QStringLiteral("Imported")).isEmpty());
    SearchHistory reloaded(directory.filePath(QStringLiteral("history.json")));
    QCOMPARE(reloaded.count(), 1);
    QVERIFY(reloaded.matching(QStringLiteral("Existing")).size() == 1);

    // A history write failure must not leave the earlier track import behind.
    const auto trackArchive = directory.filePath(QStringLiteral("history-and-track.osf"));
    QVERIFY(writeFile(trackArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"GPX","file":"tracks/New.gpx"},{"type":"SEARCH_HISTORY","file":"history.json"}]})"},
        {"tracks/New.gpx", waypointGroupGpx},
        {"history.json", R"({"items":[{"latitude":56.93,"longitude":24.15,"pointDescription":"location#Imported","lastAccessedTime":1}]})"}
    })));
    const auto blockedHistoryPath = directory.filePath(QStringLiteral("blocked-history.json"));
    SearchHistory blockedHistory(blockedHistoryPath);
    QVERIFY(QDir().mkdir(blockedHistoryPath));
    backup.setSearchHistory(&blockedHistory);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(trackArchive), false, true, false, false, true));
    QCOMPARE(tracks.rowCount(), 1);
    QCOMPARE(tracks.fileName(0), QStringLiteral("Existing.gpx"));
QCOMPARE(blockedHistory.count(), 0);

    QFile sourceMap(QStringLiteral(OSMLIN_TEST_MAP));
    QVERIFY(sourceMap.open(QIODevice::ReadOnly));
    const auto mapArchive = directory.filePath(QStringLiteral("map-and-favorites.osf"));
    QVERIFY(writeFile(mapArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FILE","subtype":"obf_map","file":"Region.obf"},{"type":"FAVOURITES","file":"favorites.gpx"}]})"},
        {"Region.obf", sourceMap.readAll()},
        {"favorites.gpx", androidFavoriteGpx}
    })));
    const auto mapDir = directory.filePath("maps");
    backup.setMapDirectory(mapDir);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(mapArchive), true, false, false, false, false, false, true));
    QVERIFY(!QFileInfo::exists(mapDir + "/Region.obf"));
    QCOMPARE(favorites.rowCount(), 0);
}

void MapViewTest::opensPlaceBackupWithTouch_data()
{
    QTest::addColumn<bool>("import");
    QTest::newRow("export") << false;
    QTest::newRow("import") << true;
}

void MapViewTest::importsExternalBackupWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites source(directory.filePath(QStringLiteral("source.gpx")));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup exporter(source, tracks);
    PlaceBackup backup(favorites, tracks);
    QVERIFY(source.add(QStringLiteral("River walk"), QStringLiteral("Walks"), {24.15, 56.93}));
    const auto original = directory.filePath(QStringLiteral("source.osf"));
    const auto path = directory.filePath(QStringLiteral("River # walk.OSF.ZIP"));
    QVERIFY(exporter.exportArchive(QUrl::fromLocalFile(original)));
    QVERIFY(QFile::rename(original, path));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("placeBackup"), QVariant::fromValue(&backup)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("placeBackupDialog"));
    QVERIFY(dialog);
    const auto openBackup = [window](const QString &filePath) {
        return QMetaObject::invokeMethod(window, "openExternalBackup",
            Q_ARG(QVariant, QVariant(QUrl::fromLocalFile(filePath))),
            Q_ARG(QVariant, QVariant(QFileInfo(filePath).fileName())));
    };
    QVERIFY(openBackup(path));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *description = sceneItem(window->contentItem(), QStringLiteral("backupFileDescription"));
    QVERIFY(description);
    QVERIFY(description->property("text").toString().contains(QStringLiteral("River # walk.OSF.ZIP")));
    QCOMPARE(favorites.rowCount(), 0);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(dialog->property("externalName").toString().isEmpty());
    QCOMPARE(favorites.rowCount(), 0);

    auto *touch = QTest::createTouchDevice();
    const auto tapImport = [window, touch] {
        auto *button = sceneItem(window->contentItem(), QStringLiteral("importPlaceBackup"));
        QVERIFY(button && button->isVisible() && button->isEnabled());
        const auto point = sceneCenter(button);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QVERIFY(openBackup(directory.filePath(QStringLiteral("missing.osf"))));
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->grabWindow();
    tapImport();
    QTRY_VERIFY(!backup.error().isEmpty());
    QCOMPARE(favorites.rowCount(), 0);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(openBackup(path));
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-external-backup.png"));
    tapImport();
    QTRY_COMPARE(favorites.rowCount(), 1);
    QVERIFY(backup.error().isEmpty());
    QVERIFY(dialog->property("externalName").toString().isEmpty());
}

void MapViewTest::opensPlaceBackupWithTouch()
{
    QFETCH(bool, import);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup backup(favorites, tracks);
    backup.setStyleDirectory(directory.filePath(QStringLiteral("rendering")));
    backup.setMapDirectory(directory.filePath(QStringLiteral("maps")));
    QVERIFY(favorites.add(QStringLiteral("River walk"), QStringLiteral("Walks"), {24.15, 56.93}));
    const auto target = directory.filePath(QStringLiteral("walk.osf"));
    if (import) {
        QVERIFY2(backup.exportArchive(QUrl::fromLocalFile(target)), qPrintable(backup.error()));
        QCOMPARE(favorites.rowCount(), 1);
    }
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("placeBackup"), QVariant::fromValue(&backup)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("placeBackupDialog"));
    auto *action = window->findChild<QObject *>(QStringLiteral("placeBackupAction"));
    QVERIFY(dialog && action && action->property("visible").toBool());
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    const auto findAction = [action](auto &&find, QQuickItem *parent) -> QQuickItem * {
        if (parent->property("tAction").value<QObject *>() == action
            && parent->property("pressed").isValid() && parent->isVisible())
            return parent;
        for (auto *child : parent->childItems()) {
            if (auto *match = find(find, child))
                return match;
        }
        return nullptr;
    };
    QTRY_VERIFY(findAction(findAction, content));
    auto *entry = findAction(findAction, content);
    revealControl(entry);
    saveScreenshot(window, QStringLiteral("phone-drawer-backup-icon.png"));
    auto *drawerTouch = QTest::createTouchDevice();
    const auto entryPoint = sceneCenter(entry);
    QTest::touchEvent(window, drawerTouch).press(0, entryPoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, entryPoint, window);
    QTRY_VERIFY(dialog->property("opened").toBool());
    waitForLayers(window);
    QVERIFY(!backup.importArchive(QUrl(QStringLiteral("https://example.invalid/test.osf"))));
    auto *error = sceneItem(window->contentItem(), QStringLiteral("placeBackupError"));
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), backup.error());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *item) {
        QVERIFY(item && item->isVisible());
        revealControl(item);
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *placesGroup = sceneItem(window->contentItem(), QStringLiteral("backupPlacesGroup"));
    auto *placesSelection = sceneItem(window->contentItem(), QStringLiteral("backupPlacesGroupSelection"));
    auto *category = sceneItem(window->contentItem(), QStringLiteral("backupTracks"));
    QVERIFY(placesGroup && placesSelection && category);
    QVERIFY(!category->isVisible());
    QCOMPARE(placesSelection->property("checkState").toInt(), int(Qt::Checked));
    tap(placesGroup);
    QTRY_VERIFY(category->isVisible());
    tap(category);
    QTRY_VERIFY(!category->property("checked").toBool());
    QTRY_COMPARE(placesSelection->property("checkState").toInt(), int(Qt::PartiallyChecked));
    auto *favoriteCategory = sceneItem(window->contentItem(), QStringLiteral("backupFavorites"));
    auto *smartCategory = sceneItem(window->contentItem(), QStringLiteral("backupSmartFolders"));
    auto *importButton = sceneItem(window->contentItem(), QStringLiteral("importPlaceBackup"));
    auto *exportButton = sceneItem(window->contentItem(), QStringLiteral("exportPlaceBackup"));
    QVERIFY(favoriteCategory && smartCategory && importButton && exportButton);
    tap(placesSelection);
    QTRY_COMPARE(placesSelection->property("checkState").toInt(), int(Qt::Checked));
    tap(placesSelection);
    QTRY_COMPARE(placesSelection->property("checkState").toInt(), int(Qt::Unchecked));
    QTRY_VERIFY(!favoriteCategory->property("checked").toBool());
    QTRY_VERIFY(!smartCategory->property("checked").toBool());
    QVERIFY(!importButton->isEnabled());
    QVERIFY(!exportButton->isEnabled());
    tap(sceneItem(window->contentItem(), QStringLiteral("backupResourcesGroup")));
    auto *styleCategory = sceneItem(window->contentItem(), QStringLiteral("backupStyles"));
    QVERIFY(styleCategory);
    QTRY_VERIFY(styleCategory->isVisible());
    tap(styleCategory);
    QTRY_VERIFY(styleCategory->property("checked").toBool());
    QVERIFY(importButton->isEnabled());
    QVERIFY(exportButton->isEnabled());
    tap(styleCategory);
    QTRY_VERIFY(!styleCategory->property("checked").toBool());
    auto *mapCategory = sceneItem(window->contentItem(), QStringLiteral("backupMaps"));
    QVERIFY(mapCategory && mapCategory->isVisible());
    tap(mapCategory);
    QTRY_VERIFY(mapCategory->property("checked").toBool());
    QVERIFY(importButton->isEnabled());
    tap(mapCategory);
    QTRY_VERIFY(!mapCategory->property("checked").toBool());
    tap(favoriteCategory);
    QTRY_VERIFY(favoriteCategory->property("checked").toBool());
    if (!import)
        saveScreenshot(window, QStringLiteral("phone-place-backup.png"));

    const auto name = import ? QStringLiteral("importPlaceBackup") : QStringLiteral("exportPlaceBackup");
    auto *picker = dialog->findChild<QObject *>(name + QStringLiteral("Picker"));
    QVERIFY(picker);
    constexpr int dontUseNativeDialog = 0x00000008;
    QVERIFY(picker->setProperty("options", dontUseNativeDialog));
    QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    auto *button = sceneItem(window->contentItem(), name);
    QVERIFY(button && button->isVisible() && button->isEnabled());
    const auto point = sceneCenter(button);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(picker->property("visible").toBool());

    const auto visibleItem = [](const auto &find) -> QQuickItem * {
        for (auto *topLevel : QGuiApplication::topLevelWindows()) {
            if (auto *quick = qobject_cast<QQuickWindow *>(topLevel); quick && quick->isVisible()) {
                if (auto *item = find(quick->contentItem()); item && item->isVisible())
                    return item;
            }
        }
        return nullptr;
    };
    const auto controlWithText = [](auto &search, QQuickItem *item, const QString &text) -> QQuickItem * {
        if (item->isVisible() && item->property("text").toString() == text)
            return item;
        for (auto *child : item->childItems()) {
            if (auto *control = search(search, child, text))
                return control;
        }
        return nullptr;
    };
    if (import) {
        const auto fileEntry = [&](QQuickItem *root) {
            return controlWithText(controlWithText, root, QStringLiteral("walk.osf"));
        };
        QTRY_VERIFY(visibleItem(fileEntry));
        auto *entry = visibleItem(fileEntry);
        auto *importWindow = entry->window();
        importWindow->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(importWindow));
        QTest::mouseClick(importWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(entry));
        QTRY_COMPARE(picker->property("selectedFile").toUrl(), QUrl::fromLocalFile(target));
        auto *open = controlWithText(controlWithText, importWindow->contentItem(), QStringLiteral("Open"));
        QVERIFY(open);
        QTRY_VERIFY(open->isEnabled());
        QTest::mouseClick(importWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(open));
        QTRY_VERIFY2(favorites.rowCount() == 2, qPrintable(backup.error()));
    } else {
        const auto fileNameField = [](QQuickItem *root) {
            return sceneItem(root, QStringLiteral("fileNameTextField"));
        };
        QTRY_VERIFY(visibleItem(fileNameField));
        auto *field = visibleItem(fileNameField);
        auto *exportWindow = field->window();
        exportWindow->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(exportWindow));
        field->forceActiveFocus();
        QTRY_VERIFY(field->hasActiveFocus());
        QTest::keyClick(exportWindow, Qt::Key_A, Qt::ControlModifier);
        for (const auto key : {Qt::Key_W, Qt::Key_A, Qt::Key_L, Qt::Key_K,
                               Qt::Key_Period, Qt::Key_O, Qt::Key_S, Qt::Key_F})
            QTest::keyClick(exportWindow, key);
        QCOMPARE(field->property("text").toString(), QStringLiteral("walk.osf"));
        auto *save = controlWithText(controlWithText, exportWindow->contentItem(), QStringLiteral("Save"));
        QVERIFY(save);
        QTRY_VERIFY(save->isEnabled());
        QTest::mouseClick(exportWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(save));
        QTRY_VERIFY2(QFile::exists(target), qPrintable(backup.error()));
    }
    QTRY_VERIFY(!picker->property("visible").toBool());
}
