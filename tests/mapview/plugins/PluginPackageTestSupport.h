#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>

namespace PluginPackageTestSupport {
inline const auto renderManifest = QByteArrayLiteral(
    R"({"version":3,"items":[)"
    R"({"type":"FILE","pluginId":"example.styles","name":"/rendering/valley.render.xml"},)"
    R"({"type":"PLUGIN","pluginId":"example.styles","name":{"":"Valley styles"}},)"
    R"({"type":"DOWNLOADS","pluginId":"example.styles"},)"
    R"({"type":"FILE","pluginId":"example.styles","subtype":"rendering_style","file":"resources/ridge.render.xml"},)"
    R"({"type":"FILE","pluginId":"another","subtype":"rendering_style","file":"rendering/unowned.render.xml"}]})");
inline const auto valleyStyle = QByteArrayLiteral(R"(<renderingStyle name="Valley" depends="default"/>)");
inline const auto ridgeStyle = QByteArrayLiteral(R"(<renderingStyle name="Ridge" depends="valley"/>)");

inline bool writeBytes(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}
}
