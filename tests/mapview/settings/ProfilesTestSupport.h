#pragma once

#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "settings/ApplicationProfiles.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QUrl>
#include <QVariant>
#include <QtTest>

class QSettings;

namespace MapViewTestSupport {

inline bool widgetPrecedes(const QStringList &ids, const QString &first, const QString &second)
{
    const auto index = ids.indexOf(first);
    return index >= 0 && index < ids.indexOf(second);
}

void editAndResetProfileWidgets(QQuickWindow *window, QPointingDevice *touch,
                                ApplicationProfiles &profiles, QSettings &settings);

inline QQuickWindow *loadPhoneProfilesWindow(QQmlApplicationEngine &engine, ApplicationProfiles &profiles)
{
    return loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                   {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
}

inline bool profileLayersReady(QQuickWindow *window)
{
    waitForLayers(window);
    return !QTest::currentTestFailed();
}

inline bool triggerProfilesAction(QQuickWindow *window)
{
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    return action && QMetaObject::invokeMethod(action, "trigger");
}

inline bool profilePopupVisible(QQuickItem *combo)
{
    auto *popup = combo ? combo->property("popup").value<QObject *>() : nullptr;
    return popup && popup->property("visible").toBool();
}

inline bool controlInViewport(QQuickWindow *window, QQuickItem *control)
{
    if (!control || !control->isVisible() || !control->isEnabled() ||
        control->width() <= 0 || control->height() <= 0)
        return false;

    const auto center = sceneCenter(control);
    if (!QRectF(QPointF(), QSizeF(window->size())).contains(center))
        return false;
    for (auto *parent = control->parentItem(); parent; parent = parent->parentItem()) {
        if (parent->clip() && !parent->contains(parent->mapFromScene(center)))
            return false;
    }
    return true;
}

inline bool choiceReady(QQuickWindow *window, QObject *sheet, const QString &name, QQuickItem *&choice)
{
    choice = sceneItem(window->contentItem(), name);
    return choice && choice->isVisible() && choice->isEnabled() && choice->width() > 0 &&
           choice->height() > 0 && choice->width() == sheet->property("width").toReal();
}

inline bool waitForVisibleChoice(QQuickWindow *window, QObject *sheet, const QString &name, QQuickItem *&choice)
{
    return QTest::qWaitFor([&] {
        return choiceReady(window, sheet, name, choice) && controlInViewport(window, choice);
    });
}

inline bool prepareChoice(QQuickWindow *window, QObject *sheet, const QString &name, QQuickItem *&choice)
{
    if (!QTest::qWaitFor([&] { return choiceReady(window, sheet, name, choice); }))
        return false;
    revealControl(choice);
    return waitForVisibleChoice(window, sheet, name, choice);
}

} // namespace MapViewTestSupport
