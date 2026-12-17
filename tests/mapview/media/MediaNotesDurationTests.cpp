#include "mapview/media/MediaNotesTest.h"
#include "mapview/media/MediaTestSupport.h"
#include "settings/ApplicationProfiles.h"
#include "media/MediaNotes.h"

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

void MediaNotesTest::formatsMediaDurations()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);

    QCOMPARE(notes.formatDuration(QVariant()), QString());
    QCOMPARE(notes.formatDuration(QVariant(QString())), QString());
    QCOMPARE(notes.formatDuration(QStringLiteral("not a duration")), QString());
    QCOMPARE(notes.formatDuration(QVariant::fromValue<qint64>(0)), QStringLiteral("00:00"));
    QCOMPARE(notes.formatDuration(QVariant::fromValue<qint64>(-1000)), QStringLiteral("00:00"));
    QCOMPARE(notes.formatDuration(QVariant::fromValue<qint64>(3599999)), QStringLiteral("59:59"));
    QCOMPARE(notes.formatDuration(QVariant::fromValue<qint64>(3600000)), QStringLiteral("1:00:00"));
}

void MediaNotesTest::restoresMediaGridColumns()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto library = directory.filePath(QStringLiteral("avnotes"));

    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        MediaNotes notes(library, settings, profiles);
        QCOMPARE(notes.portraitGridColumns(), 0);
        QCOMPARE(notes.landscapeGridColumns(), 0);
        notes.setPortraitGridColumns(5);
        notes.setLandscapeGridColumns(8);
        notes.setPortraitGridColumns(1);
        notes.setLandscapeGridColumns(9);
        QCOMPARE(notes.portraitGridColumns(), 5);
        QCOMPARE(notes.landscapeGridColumns(), 8);
        settings.sync();
    }

    {
        QSettings reopenedSettings(settingsPath, QSettings::IniFormat);
        ApplicationProfiles reopenedProfiles(reopenedSettings);
        MediaNotes reopenedGrid(library, reopenedSettings, reopenedProfiles);
        QCOMPARE(reopenedGrid.portraitGridColumns(), 5);
        QCOMPARE(reopenedGrid.landscapeGridColumns(), 8);
        reopenedGrid.setPortraitGridColumns(2);
        QCOMPARE(reopenedGrid.landscapeGridColumns(), 8);
    }
}

void MediaNotesTest::restoresMediaGridView()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto gridPath = directory.filePath(QStringLiteral("grid.ini"));
    const auto listPath = directory.filePath(QStringLiteral("list.ini"));
    const auto library = directory.filePath(QStringLiteral("avnotes"));

    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        MediaNotes notes(library, settings, profiles);
        QVERIFY(!notes.gridView());
        notes.setGridView(true);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }

    // Read each saved file under a fresh path to bypass QSettings' shared cache.
    QVERIFY(QFile::copy(settingsPath, gridPath));
    {
        QSettings settings(gridPath, QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        MediaNotes notes(library, settings, profiles);
        QVERIFY(notes.gridView());
        notes.setGridView(false);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }

    QVERIFY(QFile::copy(gridPath, listPath));
    QSettings settings(listPath, QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(library, settings, profiles);
    QVERIFY(!notes.gridView());
    QCOMPARE(settings.status(), QSettings::NoError);
}

void MediaNotesTest::sortsMediaByCachedDuration()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);

    // Keep an unreadable video and a photo in the mixed library during both sorts.
    for (const auto &name : {QStringLiteral("Video_2026-03-09_13-00-00_1.mp4"),
                             QStringLiteral("Photo_2026-02-29_13-00-00_wAAAAAAA--.jpg")}) {
        const auto path = directory.filePath(name);
        QVERIFY(MediaTestSupport::writeFixture(path, "test fixture"));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
    }

    const auto importWave = [&](const QString &name, quint32 milliseconds) {
        const auto path = directory.filePath(name);
        return MediaTestSupport::writeWaveFixture(path, milliseconds)
            && notes.importFile(QUrl::fromLocalFile(path));
    };
    const auto shortName = QStringLiteral("Short.wav");
    const auto longName = QStringLiteral("Long.wav");
    const auto zeroName = QStringLiteral("Zero.wav");
    const auto unknownName = QStringLiteral("A-unknown.wav");
    QVERIFY(importWave(shortName, 200));
    QVERIFY(importWave(longName, 600));
    QVERIFY(importWave(zeroName, 0));
    const auto unknownPath = directory.filePath(unknownName);
    QVERIFY(MediaTestSupport::writeFixture(unknownPath, "not audio"));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(unknownPath)));

    notes.setSortMode(MediaNotes::ShortestFirst);
    QTRY_COMPARE(notes.details(longName).value(QStringLiteral("duration")).toLongLong(), 600);
    QTRY_COMPARE(notes.details(shortName).value(QStringLiteral("duration")).toLongLong(), 200);
    QTRY_VERIFY(notes.details(zeroName).value(QStringLiteral("durationKnown")).toBool());
    QCOMPARE(notes.details(zeroName).value(QStringLiteral("duration")).toLongLong(), 0);
    const auto unknownDurationCached = [&notes, &unknownName] {
        const auto unknown = std::find_if(notes.m_notes.cbegin(), notes.m_notes.cend(),
                                          [&unknownName](const auto &note) { return note.id == unknownName; });
        return unknown != notes.m_notes.cend() && unknown->duration.has_value() && !unknown->durationKnown;
    };
    QTRY_VERIFY(unknownDurationCached());

    const auto shortestFirst = notes.notes();
    QCOMPARE(shortestFirst.size(), 6);
    QCOMPARE(shortestFirst.at(0).toMap().value(QStringLiteral("id")).toString(), zeroName);
    QCOMPARE(shortestFirst.at(1).toMap().value(QStringLiteral("id")).toString(), shortName);
    QCOMPARE(shortestFirst.at(2).toMap().value(QStringLiteral("id")).toString(), longName);
    QCOMPARE(shortestFirst.at(3).toMap().value(QStringLiteral("id")).toString(), unknownName);

    notes.setSortMode(MediaNotes::LongestFirst);
    const auto longestFirst = notes.notes();
    QCOMPARE(longestFirst.size(), 6);
    QCOMPARE(longestFirst.at(0).toMap().value(QStringLiteral("id")).toString(), longName);
    QCOMPARE(longestFirst.at(1).toMap().value(QStringLiteral("id")).toString(), shortName);
    QCOMPARE(longestFirst.at(2).toMap().value(QStringLiteral("id")).toString(), zeroName);
    QCOMPARE(longestFirst.at(3).toMap().value(QStringLiteral("id")).toString(), unknownName);

    // A library rebuild preserves cached durations, distinguishing known zero from unknown.
    const auto photoName = QStringLiteral("A-refresh.jpg");
    QVERIFY(MediaTestSupport::writeFixture(QDir(notes.m_directory).filePath(photoName), "photo"));
    notes.refresh();
    QVERIFY(!notes.details(photoName).isEmpty());
    QVERIFY(unknownDurationCached());
    QVERIFY(notes.details(zeroName).value(QStringLiteral("durationKnown")).toBool());
    QCOMPARE(notes.details(zeroName).value(QStringLiteral("duration")).toLongLong(), 0);
    const auto rebuiltNotes = notes.notes();
    QCOMPARE(rebuiltNotes.size(), 7);
    QCOMPARE(rebuiltNotes.at(2).toMap().value(QStringLiteral("id")).toString(), zeroName);
    notes.setSortMode(MediaNotes::ShortestFirst);
    const auto shortestAfterRebuild = notes.notes();
    QVERIFY(!shortestAfterRebuild.isEmpty());
    QCOMPARE(shortestAfterRebuild.first().toMap().value(QStringLiteral("id")).toString(), zeroName);
}
