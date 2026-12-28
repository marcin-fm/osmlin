#include "places/LinkedGpxArchive.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class LinkedGpxArchiveTest : public QObject
{
    Q_OBJECT

private slots:
    void linkedGpxArchiveTransaction();
    void rejectsMalformedJournal();
};

static bool writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

static void recoverInterruptedMove(const QString &store, const QString &active,
                                   const QString &archived, QJsonObject &state)
{
    const auto journal = store + QStringLiteral(".gpx-journal");
    const QJsonObject before = state;
    auto after = before;
    after.insert(QStringLiteral("probe"), true);
    const auto writeJournal = [&] {
        return writeFile(journal, QJsonDocument(QJsonObject{
            {QStringLiteral("source"), active}, {QStringLiteral("destination"), archived},
            {QStringLiteral("hash"), QString::fromLatin1(LinkedGpxArchive::digest(active))},
            {QStringLiteral("before"), before}, {QStringLiteral("after"), after}}).toJson());
    };
    QVERIFY(writeJournal());
    QVERIFY(LinkedGpxArchive::recover(store));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state, before);
    QVERIFY(writeJournal());
    QVERIFY(QFile::rename(active, archived));
    QVERIFY(LinkedGpxArchive::recover(store));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state, after);
    QVERIFY(QFile::rename(archived, active));
}

void LinkedGpxArchiveTest::linkedGpxArchiveTransaction()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto store = directory.filePath(QStringLiteral("markers.json"));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("tracks"))));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("maps/backup"))));
    const auto active = directory.filePath(QStringLiteral("tracks/active.gpx"));
    const auto archived = directory.filePath(QStringLiteral("maps/backup/active.gpx"));
    const auto name = QStringLiteral("active.gpx");
    const QJsonObject marker{{QStringLiteral("trackFile"), name}, {QStringLiteral("id"), QStringLiteral("identity")},
                             {QStringLiteral("passed"), true}, {QStringLiteral("visitedAt"), 123}};
    const QJsonObject standalone{{QStringLiteral("id"), QStringLiteral("other")}};
    const QJsonObject initial{{QStringLiteral("markers"), QJsonArray{standalone, marker}},
                              {QStringLiteral("trackGroups"), QJsonObject{{name, QJsonArray{QStringLiteral("group")}}}}};
    QVERIFY(writeFile(active, "original"));
    QVERIFY(writeFile(store, QJsonDocument(initial).toJson()));
    QString error;
    QVERIFY(writeFile(archived, "collision"));
    QVERIFY(!LinkedGpxArchive::operate(store, name, active, archived, 0, &error));
    QJsonObject state;
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state, initial);
    QVERIFY(QFile::remove(archived));
    QVERIFY(LinkedGpxArchive::operate(store, name, active, archived, 0, &error));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state.value(QStringLiteral("markers")).toArray(), QJsonArray{standalone});
    QVERIFY(!state.value(QStringLiteral("trackGroups")).toObject().contains(name));
    QVERIFY(writeFile(active, "new download"));
    QVERIFY(!LinkedGpxArchive::operate(store, name, archived, active, 1, &error));
    QVERIFY(QFile::remove(active));
    QVERIFY(writeFile(archived, "changed"));
    QVERIFY(!LinkedGpxArchive::operate(store, name, archived, active, 1, &error));
    QVERIFY(writeFile(archived, "original"));
    QVERIFY(LinkedGpxArchive::operate(store, name, archived, active, 1, &error));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state.value(QStringLiteral("markers")).toArray(), (QJsonArray{standalone, marker}));
    QCOMPARE(state.value(QStringLiteral("trackGroups")).toObject(), initial.value(QStringLiteral("trackGroups")).toObject());
    QVERIFY(LinkedGpxArchive::operate(store, name, active, archived, 0, &error));
    QVERIFY(LinkedGpxArchive::operate(store, name, archived, {}, 2, &error));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QVERIFY(state.value(QStringLiteral("archivedTracks")).toObject().isEmpty());
    QVERIFY(writeFile(active, "new download"));
    QVERIFY(LinkedGpxArchive::operate(store, name, active, archived, 0, &error));
    QVERIFY(LinkedGpxArchive::operate(store, name, archived, active, 1, &error));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state.value(QStringLiteral("markers")).toArray(), QJsonArray{standalone});
    recoverInterruptedMove(store, active, archived, state);
}

void LinkedGpxArchiveTest::rejectsMalformedJournal()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto store = directory.filePath(QStringLiteral("markers.json"));
    QVERIFY(writeFile(store, "{}"));
    const auto journal = store + QStringLiteral(".gpx-journal");
    QVERIFY(writeFile(journal, "{broken"));
    QVERIFY(!LinkedGpxArchive::recover(store));
    QVERIFY(QFile::remove(journal));
}

QTEST_GUILESS_MAIN(LinkedGpxArchiveTest)
#include "LinkedGpxArchiveTest.moc"
