#include "FavoriteAppearanceTest.h"

#include "places/Favorites.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

void FavoriteAppearanceTest::rejectsInvalidFavoriteAppearance_data()
{
    QTest::addColumn<QVariantMap>("appearance");
    QTest::addColumn<QString>("expectedError");

    QTest::newRow("invalid-icon")
        << QVariantMap{{QStringLiteral("icon"), QStringLiteral("../bad")},
                       {QStringLiteral("background"), QStringLiteral("bad")},
                       {QStringLiteral("color"), QStringLiteral("bad")}}
        << QCoreApplication::translate(
               "Favorites", "Icon names may contain letters, numbers, and underscores.");
    QTest::newRow("invalid-background")
        << QVariantMap{{QStringLiteral("icon"), QStringLiteral("special_walking")},
                       {QStringLiteral("background"), QStringLiteral("bad")},
                       {QStringLiteral("color"), QStringLiteral("bad")}}
        << QCoreApplication::translate("Favorites", "Choose a supported marker shape.");
    QTest::newRow("invalid-color")
        << QVariantMap{{QStringLiteral("icon"), QStringLiteral("special_walking")},
                       {QStringLiteral("background"), QStringLiteral("square")},
                       {QStringLiteral("color"), QStringLiteral("bad")}}
        << QCoreApplication::translate("Favorites", "Enter a color such as #e6a530.");
}

void FavoriteAppearanceTest::rejectsInvalidFavoriteAppearance()
{
    QFETCH(QVariantMap, appearance);
    QFETCH(QString, expectedError);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("favorites.gpx"));
    Favorites favorites(path);
    const QVariantMap validAppearance{{QStringLiteral("icon"), QStringLiteral("special_walking")},
                                      {QStringLiteral("background"), QStringLiteral("square")},
                                      {QStringLiteral("color"), QStringLiteral("#123456")}};
    QVERIFY(favorites.addFavorite(QStringLiteral("Trail"), QStringLiteral("Outings"), {24.18, 56.96},
                                  QStringLiteral("Details"), QStringLiteral("Forest road"),
                                  validAppearance));
    const auto details = favorites.favoriteDetails(0);
    QCOMPARE(favorites.rowCount(), 1);

    QFile saved(path);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    const auto originalBytes = saved.readAll();
    saved.close();
    QVERIFY(!originalBytes.isEmpty());

    QVERIFY(!favorites.editFavoriteAppearance(0, details, QStringLiteral("Trail"),
                                              QStringLiteral("Outings"),
                                              QStringLiteral("Details"),
                                              QStringLiteral("Forest road"), appearance));
    QCOMPARE(favorites.error(), expectedError);
    QCOMPARE(favorites.favoriteDetails(0), details);
    QCOMPARE(favorites.rowCount(), 1);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), originalBytes);
    saved.close();

    Favorites reopened(path);
    QVERIFY(reopened.error().isEmpty());
    QCOMPARE(reopened.rowCount(), 1);
    const auto persisted = reopened.favoriteDetails(0);
    QVERIFY(!reopened.addFavorite(QStringLiteral("Rejected add"), QStringLiteral("Outings"),
                                  {24.2, 56.9}, {}, {}, appearance));
    QCOMPARE(reopened.error(), expectedError);
    QCOMPARE(reopened.favoriteDetails(0), persisted);
    QCOMPARE(reopened.rowCount(), 1);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), originalBytes);
    saved.close();
}
