#pragma once

#include <QColor>
#include <QGuiApplication>
#include <QPalette>
#include <QStyleHints>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <functional>

// GTK's platform theme on Phosh reports the portal scheme but can retain a
// light palette. Keep all palette roles coherent instead of mixing styles.
class PhonePalette : public QObject
{
    Q_OBJECT
public:
    static bool shouldManage(const QString &desktop, const QByteArray &quickStyle,
                             const QByteArray &platformTheme, const QStringList &arguments,
                             const QByteArray &followSystem = {}, bool explicitPalette = false,
                             const QByteArray &quickConfig = {})
    {
        return desktop.split(QLatin1Char(':'), Qt::SkipEmptyParts)
                   .contains(QStringLiteral("Phosh"), Qt::CaseInsensitive)
               && quickStyle.isEmpty() && platformTheme.isEmpty()
               && followSystem != "0" && !explicitPalette && quickConfig.isEmpty()
               && !arguments.contains(QStringLiteral("-style"))
               && !arguments.contains(QStringLiteral("--style"))
               && !arguments.contains(QStringLiteral("-platformtheme"));
    }

    explicit PhonePalette(QObject *parent = nullptr,
                          std::function<void()> resetPlatform = {})
        : QObject(parent), m_light(QGuiApplication::palette()),
          m_resetPlatform(resetPlatform ? std::move(resetPlatform) : [] {
              QPalette palette;
              palette.setResolveMask(0);
              QGuiApplication::setPalette(palette);
          })
    {
        // A dark startup palette supplies no reliable light baseline. Leave
        // the platform in charge rather than restoring dark on a light change.
        if (m_light.color(QPalette::Window).lightness() < 128)
            return;
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
                this, [this](Qt::ColorScheme scheme) {
                    if (!m_portalPreference) apply(scheme);
                });
        apply(QGuiApplication::styleHints()->colorScheme());
        auto bus = QDBusConnection::sessionBus();
        bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"),
                    QStringLiteral("/org/freedesktop/portal/desktop"),
                    QStringLiteral("org.freedesktop.portal.Settings"),
                    QStringLiteral("SettingChanged"), this,
                    SLOT(settingChanged(QString,QString,QDBusVariant)));
        QDBusInterface portal(QStringLiteral("org.freedesktop.portal.Desktop"),
                              QStringLiteral("/org/freedesktop/portal/desktop"),
                              QStringLiteral("org.freedesktop.portal.Settings"), bus);
        auto *watcher = new QDBusPendingCallWatcher(portal.asyncCall(
            QStringLiteral("Read"), QStringLiteral("org.freedesktop.appearance"),
            QStringLiteral("color-scheme")), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
            QDBusPendingReply<QDBusVariant> reply = *w;
            if (!reply.isError() && !m_portalChanged)
                updatePortal(reply.value().variant());
            w->deleteLater();
        });
    }

public slots:
    void settingChanged(const QString &group, const QString &key, const QDBusVariant &value)
    {
        if (group != QStringLiteral("org.freedesktop.appearance") ||
            key != QStringLiteral("color-scheme")) return;
        m_portalChanged = true;
        updatePortal(value.variant());
    }

public:
    void updatePortal(const QVariant &value)
    {
        QVariant unwrapped = value;
        while (unwrapped.metaType() == QMetaType::fromType<QDBusVariant>())
            unwrapped = qvariant_cast<QDBusVariant>(unwrapped).variant();
        bool ok = false;
        const uint preference = unwrapped.toUInt(&ok);
        if (!ok || preference > 2) return;
        m_portalPreference = preference != 0;
        if (preference == 0 && m_darkApplied) {
            m_resetPlatform();
            m_darkApplied = false;
            return;
        }
        apply(preference == 1 ? Qt::ColorScheme::Dark
             : preference == 2 ? Qt::ColorScheme::Light
             : QGuiApplication::styleHints()->colorScheme());
    }

    void apply(Qt::ColorScheme scheme)
    {
        if (!m_supported || scheme == Qt::ColorScheme::Unknown)
            return;
        if (scheme != Qt::ColorScheme::Dark) {
            if (m_darkApplied) {
                // Reacquire the current theme, not the potentially stale
                // palette observed before the platform changed.
                m_resetPlatform();
                m_darkApplied = false;
            }
            return;
        }
        QPalette p = m_light;
        for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
            const bool disabled = group == QPalette::Disabled;
            p.setColor(group, QPalette::Window, QColor("#202124"));
            p.setColor(group, QPalette::WindowText, QColor(disabled ? "#888888" : "#f1f3f4"));
            p.setColor(group, QPalette::Base, QColor("#292a2d"));
            p.setColor(group, QPalette::AlternateBase, QColor("#35363a"));
            p.setColor(group, QPalette::Text, QColor(disabled ? "#888888" : "#f1f3f4"));
            p.setColor(group, QPalette::Button, QColor("#35363a"));
            p.setColor(group, QPalette::ButtonText, QColor(disabled ? "#888888" : "#f1f3f4"));
            p.setColor(group, QPalette::Highlight, QColor("#8ab4f8"));
            p.setColor(group, QPalette::HighlightedText, QColor("#202124"));
            p.setColor(group, QPalette::ToolTipBase, QColor("#35363a"));
            p.setColor(group, QPalette::ToolTipText, QColor("#f1f3f4"));
            p.setColor(group, QPalette::Link, QColor("#8ab4f8"));
            p.setColor(group, QPalette::LinkVisited, QColor("#c58af9"));
            p.setColor(group, QPalette::PlaceholderText, QColor("#aaaaaa"));
        }
        QGuiApplication::setPalette(p);
        m_darkApplied = true;
    }

private:
    QPalette m_light;
    std::function<void()> m_resetPlatform;
    bool m_darkApplied = false;
    bool m_supported = m_light.color(QPalette::Window).lightness() >= 128;
    bool m_portalPreference = false;
    bool m_portalChanged = false;
};
