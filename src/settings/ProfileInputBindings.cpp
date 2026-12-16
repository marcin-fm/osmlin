#include "ApplicationProfiles.h"

#include <QSettings>

namespace {
const QStringList keyboardSupportedActions{QString(), QStringLiteral("scrollUp"), QStringLiteral("scrollDown"),
    QStringLiteral("scrollLeft"), QStringLiteral("scrollRight"), QStringLiteral("zoomIn"),
    QStringLiteral("zoomOut"), QStringLiteral("myLocation"), QStringLiteral("orientation"),
    QStringLiteral("navigation"), QStringLiteral("search"), QStringLiteral("navigationStartStop"),
    QStringLiteral("navigationPauseResume")};

bool validInputDeviceProfile(const QString &profile)
{
    return QStringList{QStringLiteral("keyboard"), QStringLiteral("parrot"), QStringLiteral("wunderlinq")}
        .contains(profile);
}

QString keyboardActionsKey(const QString &active, const QString &device)
{
    const auto suffix = device == QStringLiteral("keyboard") ? QStringLiteral("/actions")
        : QStringLiteral("/devices/") + device + QStringLiteral("/actions");
    return QStringLiteral("keyboard/") + active + suffix;
}
}

QString ApplicationProfiles::inputDeviceProfile() const
{
    const auto value = m_settings.value(QStringLiteral("keyboard/") + m_active + QStringLiteral("/device"),
                                        QStringLiteral("keyboard")).toString();
    return validInputDeviceProfile(value) ? value : QStringLiteral("keyboard");
}

bool ApplicationProfiles::setInputDeviceProfile(const QString &profile)
{
    if (!validInputDeviceProfile(profile))
        return false;
    if (profile != inputDeviceProfile()) {
        m_settings.setValue(QStringLiteral("keyboard/") + m_active + QStringLiteral("/device"), profile);
        emit keyboardActionsChanged();
    }
    return true;
}

QVariantMap ApplicationProfiles::keyboardActions() const
{
    QVariantMap defaults{{QStringLiteral("Up"), QStringLiteral("scrollUp")},
                         {QStringLiteral("Down"), QStringLiteral("scrollDown")},
                         {QStringLiteral("Left"), QStringLiteral("scrollLeft")},
                         {QStringLiteral("Right"), QStringLiteral("scrollRight")},
                         {QStringLiteral("Plus"), QStringLiteral("zoomIn")},
                         {QStringLiteral("Equals"), QStringLiteral("zoomIn")},
                         {QStringLiteral("Minus"), QStringLiteral("zoomOut")},
                         {QStringLiteral("C"), QStringLiteral("myLocation")},
                         {QStringLiteral("D"), QStringLiteral("orientation")},
                         {QStringLiteral("N"), QStringLiteral("navigation")},
                         {QStringLiteral("S"), QStringLiteral("search")}};
    const auto device = inputDeviceProfile();
    if (device != QStringLiteral("keyboard")) {
        for (auto it = defaults.begin(); it != defaults.end(); ++it)
            it.value() = QString();
        if (device == QStringLiteral("parrot")) {
            defaults[QStringLiteral("Left")] = QStringLiteral("zoomOut");
            defaults[QStringLiteral("Right")] = QStringLiteral("zoomIn");
        } else {
            defaults[QStringLiteral("Up")] = QStringLiteral("zoomIn");
            defaults[QStringLiteral("Down")] = QStringLiteral("zoomOut");
        }
    }
    const auto saved = m_settings.value(keyboardActionsKey(m_active, device)).toMap();
    auto result = defaults;
    for (auto it = saved.cbegin(); it != saved.cend(); ++it)
        if (defaults.contains(it.key()) && it.value().metaType().id() == QMetaType::QString
            && keyboardSupportedActions.contains(it.value().toString()))
            result[it.key()] = it.value();
    return result;
}

bool ApplicationProfiles::setKeyboardAction(const QString &key, const QString &action)
{
    auto actions = keyboardActions();
    if (!actions.contains(key) || !keyboardSupportedActions.contains(action))
        return false;
    if (actions.value(key).toString() == action)
        return true;
    actions[key] = action;
    m_settings.setValue(keyboardActionsKey(m_active, inputDeviceProfile()), actions);
    emit keyboardActionsChanged();
    return true;
}
