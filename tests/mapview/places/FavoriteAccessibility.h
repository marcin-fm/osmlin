#pragma once

#include "mapview/TestSupport.h"

#include <QAccessible>
#include <QtTest>

namespace FavoriteAccessibility {

inline void checkPlaceActions(QQuickItem *primaryActions)
{
    const QList<QPair<QString, QString>> accessibleActions = {
        {QStringLiteral("favoritePlace"), QStringLiteral("Add favorite")},
        {QStringLiteral("markPlace"), QStringLiteral("Add map marker")},
        {QStringLiteral("sharePlace"), QStringLiteral("Share location")},
        {QStringLiteral("openPlaceActions"), QStringLiteral("Actions")},
    };
    for (const auto &[name, label] : accessibleActions) {
        auto *action = MapViewTestSupport::sceneItem(primaryActions, name);
        auto *accessible = QAccessible::queryAccessibleInterface(action);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), label);
        QCOMPARE(accessible->role(), QAccessible::Button);
    }
}

inline QAccessibleInterface *dialogAncestor(QAccessibleInterface *interface)
{
    for (auto *parent = interface->parent(); parent; parent = parent->parent()) {
        if (parent->role() == QAccessible::Dialog)
            return parent;
    }
    return nullptr;
}

inline QAccessibleInterface *findHeading(QAccessibleInterface *interface)
{
    if (interface->role() == QAccessible::Heading
        && interface->text(QAccessible::Name) == QStringLiteral("Exit without saving?"))
        return interface;
    for (int i = 0; i < interface->childCount(); ++i) {
        if (auto *child = interface->child(i)) {
            if (auto *heading = findHeading(child))
                return heading;
        }
    }
    return nullptr;
}

inline void checkExitConfirmation(QQuickItem *scene)
{
    const QList<QPair<QString, QString>> buttons = {
        {QStringLiteral("discardFavorite"), QStringLiteral("Exit")},
        {QStringLiteral("saveFavoriteFromExit"), QStringLiteral("Save")},
        {QStringLiteral("keepEditingFavorite"), QStringLiteral("Cancel")},
    };
    QAccessibleInterface *dialog = nullptr;
    for (const auto &[name, label] : buttons) {
        auto *button = MapViewTestSupport::sceneItem(scene, name);
        QVERIFY2(button && button->isVisible(), qPrintable(name));
        auto *accessible = QAccessible::queryAccessibleInterface(button);
        QVERIFY2(accessible, qPrintable(name));
        QCOMPARE(accessible->role(), QAccessible::Button);
        QCOMPARE(accessible->text(QAccessible::Name), label);
        auto *ancestor = dialogAncestor(accessible);
        QVERIFY2(ancestor, qPrintable(name));
        if (!dialog)
            dialog = ancestor;
        QCOMPARE(ancestor, dialog);
    }
    QVERIFY(dialog);
    auto *heading = findHeading(dialog);
    QVERIFY(heading);
    QCOMPARE(dialogAncestor(heading), dialog);
    QCOMPARE(dialog->text(QAccessible::Name), heading->text(QAccessible::Name));
    QCOMPARE(dialog->text(QAccessible::Name), QStringLiteral("Exit without saving?"));
}

} // namespace FavoriteAccessibility
