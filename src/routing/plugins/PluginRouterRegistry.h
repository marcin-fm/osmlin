#pragma once

#include <QByteArray>
#include <QString>

#include <optional>
#include <string>

namespace PluginRouterRegistry {

struct PluginRouter {
    QString fileName;
    QString name;
    QByteArray xml;

    std::string nativeKey() const { return (fileName + u'/' + name).toStdString(); }
};

std::optional<PluginRouter> findPluginRouter(const QString &id);

} // namespace PluginRouterRegistry
