#include <OsmAndCore/QtExtensions.h>

#include "mapview/places/FavoriteAppearanceTest.h"
#include "places/FavoriteGroupJournal.h"
#include "places/Favorites.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

void FavoriteAppearanceTest::favoriteGroupTransactionsPublishOnlyAfterSave()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("favorites.gpx"));
    Favorites favorites(path);
    QVERIFY(favorites.add(QStringLiteral("Cafe"), QStringLiteral("Trips"), {24.15, 56.93}));
    QStringList events;
    connect(&favorites, &Favorites::groupRenamed, &favorites, [&](const auto &, const auto &) {
        events.append(QStringLiteral("renamed"));
    });
    connect(&favorites, &Favorites::locationsChanged, &favorites, [&] {
        events.append(QStringLiteral("locations"));
    });
    connect(&favorites, &Favorites::groupRemoved, &favorites, [&](const auto &) {
        events.append(QStringLiteral("removed"));
    });

    QVERIFY(QFile::rename(path, path + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(path));
    QVERIFY(!favorites.editGroup(QStringLiteral("Trips"), QStringLiteral("Walks"),
                                  QStringLiteral("#123abc"), false, false));
    QVERIFY(events.isEmpty());
    QCOMPARE(favorites.groups(), QStringList{QStringLiteral("Trips")});
    QVERIFY(!favorites.error().isEmpty());
    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(path + QStringLiteral(".saved"), path));

    QVERIFY(favorites.editGroup(QStringLiteral("Trips"), QStringLiteral("Walks"),
                                 QStringLiteral("#123abc"), false, false));
    QCOMPARE(events, QStringList({QStringLiteral("renamed"), QStringLiteral("locations")}));
    QCOMPARE(favorites.markerGroupChanges().size(), 1);
    QCOMPARE(favorites.markerGroupChanges().at(0), qMakePair(QStringLiteral("Trips"), QStringLiteral("Walks")));
    Favorites reopened(path);
    QCOMPARE(reopened.groups(), QStringList{QStringLiteral("Walks")});
    QVERIFY(!reopened.groupVisible(QStringLiteral("Walks")));

    events.clear();
    QVERIFY(favorites.removeGroup(QStringLiteral("Walks")));
    QCOMPARE(events, QStringList({QStringLiteral("locations"), QStringLiteral("removed")}));
    QCOMPARE(favorites.markerGroupChanges().size(), 2);
    QCOMPARE(favorites.markerGroupChanges().at(1), qMakePair(QStringLiteral("Walks"), QString()));
    Favorites empty(path);
    QVERIFY(empty.groups().isEmpty());
}

void FavoriteAppearanceTest::renameCallerIdentityDuringReset()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(favorites.add(QStringLiteral("Cafe"), QStringLiteral("Trips"), {24.15, 56.93}));
    QString selected = QStringLiteral("Trips");
    QString emittedOld;
    QString emittedNew;
    connect(&favorites, &QAbstractItemModel::modelReset, &favorites, [&] {
        selected = QStringLiteral("Other");
    });
    connect(&favorites, &Favorites::groupRenamed, &favorites, [&](const QString &oldName, const QString &newName) {
        emittedOld = oldName;
        emittedNew = newName;
    });
    QVERIFY(favorites.editGroupAppearance(selected, QStringLiteral("Walks"), QStringLiteral("#123abc"),
                                           QString(), QStringLiteral("circle"), true, false));
    QCOMPARE(selected, QStringLiteral("Other"));
    QCOMPARE(favorites.groups(), QStringList{QStringLiteral("Walks")});
    QCOMPARE(favorites.markerGroupChanges().size(), 1);
    QCOMPARE(favorites.markerGroupChanges().at(0).first, QStringLiteral("Trips"));
    QCOMPARE(emittedOld, QStringLiteral("Other"));
    QCOMPARE(emittedNew, QStringLiteral("Walks"));
}

void FavoriteAppearanceTest::favoriteGroupJournalReplaysFromRevision()
{
    const auto encoded = FavoriteGroupJournal::append({}, QStringLiteral("旅行"),
                                                       QStringLiteral("散歩 🚶"));
    const auto renamed = FavoriteGroupJournal::decode(encoded);
    QCOMPARE(renamed.size(), 1);
    QCOMPARE(renamed.first(), qMakePair(QStringLiteral("旅行"), QStringLiteral("散歩 🚶")));

    const auto deleted = FavoriteGroupJournal::append(encoded, QStringLiteral("散歩 🚶"), std::nullopt);
    const auto changes = FavoriteGroupJournal::decode(deleted);
    QCOMPARE(changes.size(), 2);

    const auto once = FavoriteGroupJournal::replay({QStringLiteral("旅行")}, changes, 0);
    QVERIFY(once.groups.isEmpty());
    QCOMPARE(once.revision, 2);

    const auto repeated = FavoriteGroupJournal::replay(once.groups, changes, once.revision);
    QCOMPARE(repeated.groups, once.groups);
    QCOMPARE(repeated.revision, once.revision);

    const auto afterDelete = FavoriteGroupJournal::replay({QStringLiteral("散歩 🚶")}, changes, 1);
    QVERIFY(afterDelete.groups.isEmpty());
    QCOMPARE(afterDelete.revision, 2);

    const auto duplicate = FavoriteGroupJournal::replay(
        {QStringLiteral("旅行"), QStringLiteral("旅行")}, renamed, -1);
    QCOMPARE(duplicate.groups, (QStringList{QStringLiteral("散歩 🚶"), QStringLiteral("旅行")}));
    QCOMPARE(duplicate.revision, 1);

    const auto future = FavoriteGroupJournal::replay({QStringLiteral("旅行")}, changes, 99);
    QCOMPARE(future.groups, (QStringList{QStringLiteral("旅行")}));
    QCOMPARE(future.revision, 2);

    const auto malformed = QString::fromLatin1(
        QByteArray(R"([["a","b"],["bad"],["c",null],["x",4],42])").toBase64());
    const auto valid = FavoriteGroupJournal::decode(malformed);
    QCOMPARE(valid.size(), 2);
    QCOMPARE(valid.at(0), qMakePair(QStringLiteral("a"), QStringLiteral("b")));
    QCOMPARE(valid.at(1).first, QStringLiteral("c"));
    QVERIFY(valid.at(1).second.isNull());
}
