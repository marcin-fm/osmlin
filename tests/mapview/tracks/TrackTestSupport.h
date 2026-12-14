#pragma once

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTest>
#include <QUrl>
#include <QVariantMap>

namespace TrackTestSupport
{
enum class MainWindowReady {
    Active,
    Exposed,
    ActiveMaximized,
};

inline QQuickWindow *loadMainWindow(QQmlApplicationEngine &engine, const QVariantMap &properties,
                                    MainWindowReady ready = MainWindowReady::Active)
{
    engine.setInitialProperties(properties);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    const auto roots = engine.rootObjects();
    if (roots.size() != 1)
        return nullptr;
    auto *window = qobject_cast<QQuickWindow *>(roots.constFirst());
    if (window && ready == MainWindowReady::ActiveMaximized
        && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    if (!window)
        return nullptr;
    const bool readyForInput = ready == MainWindowReady::Exposed
        ? QTest::qWaitForWindowExposed(window) : QTest::qWaitForWindowActive(window);
    if (!readyForInput)
        return nullptr;
    return window;
}
} // namespace TrackTestSupport
