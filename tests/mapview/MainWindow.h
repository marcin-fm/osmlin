#pragma once

#include <QDebug>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTest>
#include <QUrl>
#include <QVariantMap>

namespace MapViewTestSupport
{
enum class MainWindowReady {
    Active,
    Exposed,
    ActiveMaximized,
    AlwaysMaximizedExposed,
};

inline QQuickWindow *loadMainWindow(QQmlApplicationEngine &engine, const QVariantMap &properties,
                                    MainWindowReady ready = MainWindowReady::Active)
{
    engine.setInitialProperties(properties);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    const auto roots = engine.rootObjects();
    if (roots.size() != 1) {
        qWarning() << "Main window load expected exactly one root object, found" << roots.size();
        return nullptr;
    }
    auto *window = qobject_cast<QQuickWindow *>(roots.constFirst());
    if (!window) {
        qWarning() << "Main window load root object is not a QQuickWindow";
        return nullptr;
    }
    const bool exposed = ready == MainWindowReady::Exposed
        || ready == MainWindowReady::AlwaysMaximizedExposed;
    if (ready == MainWindowReady::AlwaysMaximizedExposed
        || (ready == MainWindowReady::ActiveMaximized
            && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED")))
        window->showMaximized();
    const bool readyForInput = exposed
        ? QTest::qWaitForWindowExposed(window) : QTest::qWaitForWindowActive(window);
    if (!readyForInput) {
        qWarning() << "Main window did not become"
                   << (exposed ? "exposed" : "active");
        return nullptr;
    }
    return window;
}
} // namespace MapViewTestSupport
