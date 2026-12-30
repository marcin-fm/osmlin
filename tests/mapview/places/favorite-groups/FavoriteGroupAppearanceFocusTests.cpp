#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "places/Favorites.h"

#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::favoriteGroupAppearanceCompactFocus()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(favorites.add(QStringLiteral("Sample"), QStringLiteral("Trips"), {0.001, 0.001}));
    const auto before = favorites.favoriteDetails(0);
    const auto groups = favorites.groups();
    const auto color = favorites.groupColor(QStringLiteral("Trips"));
    const auto icon = favorites.groupIcon(QStringLiteral("Trips"));
    const auto background = favorites.groupBackground(QStringLiteral("Trips"));
    const auto visible = favorites.groupVisible(QStringLiteral("Trips"));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                          {QStringLiteral("width"), 360}, {QStringLiteral("height"), 580}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("favoritesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("editFavoriteGroupDialog"));
    QVERIFY(dialog && dialog->setProperty("group", QStringLiteral("Trips")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->resize(580, 258);
    QTest::qWait(300);
    auto *scroll = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupAppearanceScroll"));
    QVERIFY(scroll);
    const QStringList names = {QStringLiteral("favoriteGroupName"), QStringLiteral("favoriteGroupColor"),
                               QStringLiteral("favoriteGroupIcon"), QStringLiteral("favoriteGroupShape"),
                               QStringLiteral("recolorFavorites"), QStringLiteral("favoriteGroupVisible"),
                               QStringLiteral("deleteFavoriteGroup"), QStringLiteral("saveFavoriteGroup")};
    auto traverse = [&](Qt::KeyboardModifiers modifiers) {
        QSet<QString> seen;
        for (int i = 0; i < 40 && seen.size() < names.size(); ++i) {
            QTest::keyClick(window, Qt::Key_Tab, modifiers);
            QTest::qWait(30);
            auto *focused = window->activeFocusItem();
            if (!focused || !names.contains(focused->objectName()))
                continue;
            const auto top = focused->mapToItem(scroll, QPointF(0, 0)).y();
            QVERIFY2(top >= -1 && top + focused->height() <= scroll->height() + 1,
                     qPrintable(QStringLiteral("Focused %1 is clipped").arg(focused->objectName())));
            seen.insert(focused->objectName());
        }
        QCOMPARE(seen.size(), names.size());
    };
    traverse(Qt::NoModifier);
    if (QTest::currentTestFailed())
        return;
    traverse(Qt::ShiftModifier);
    if (QTest::currentTestFailed())
        return;
    window->resize(360, 580);
    QTest::qWait(300);
    traverse(Qt::NoModifier);
    if (QTest::currentTestFailed())
        return;
    traverse(Qt::ShiftModifier);
    if (QTest::currentTestFailed())
        return;
    auto *name = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupName"));
    QVERIFY(name && name->setProperty("text", QStringLiteral("Unsaved")));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(favorites.favoriteDetails(0), before);
    QCOMPARE(favorites.groups(), groups);
    QCOMPARE(favorites.groupColor(QStringLiteral("Trips")), color);
    QCOMPARE(favorites.groupIcon(QStringLiteral("Trips")), icon);
    QCOMPARE(favorites.groupBackground(QStringLiteral("Trips")), background);
    QCOMPARE(favorites.groupVisible(QStringLiteral("Trips")), visible);
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(name->setProperty("text", QStringLiteral("Another unsaved name")));
    QQuickItem *cancel = nullptr;
    for (auto *item : window->findChildren<QQuickItem *>()) {
        if (item->isVisible() && item->property("text").toString() == QStringLiteral("Cancel")) {
            cancel = item;
            break;
        }
    }
    QVERIFY(cancel);
    auto *touch = QTest::createTouchDevice();
    const auto center = sceneCenter(cancel);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).release(0, center, window);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(favorites.favoriteDetails(0), before);
    QCOMPARE(favorites.groups(), groups);
    QCOMPARE(favorites.groupColor(QStringLiteral("Trips")), color);
    QCOMPARE(favorites.groupIcon(QStringLiteral("Trips")), icon);
    QCOMPARE(favorites.groupBackground(QStringLiteral("Trips")), background);
    QCOMPARE(favorites.groupVisible(QStringLiteral("Trips")), visible);
}
