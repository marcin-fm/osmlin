#pragma once

#include <QByteArray>
#include <QDir>
#include <QMap>
#include <QUrl>
#include <QVariantList>

#include <memory>

namespace OsmAnd {
class MapStylesCollection;
}

class MapStyles
{
public:
    static constexpr qsizetype maxStyleBytes = 8 * 1024 * 1024;

    static QVariantList builtInChoices();
    static std::shared_ptr<OsmAnd::MapStylesCollection> bundled();

    void load(const QString &directory);
    QVariantList choices() const;
    bool contains(const QString &id) const;
    bool isExternal(const QString &id) const;
    QString importFile(const QUrl &file, QString &error);
    bool remove(const QString &id, QString &error);
    bool setPluginStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error);
    std::shared_ptr<OsmAnd::MapStylesCollection> collection() const { return m_collection; }

private:
    struct Style {
        QByteArray data;
        QString fileName;
        QString parent;
        QString owner;
    };
    using Styles = QMap<QString, Style>;

    static bool readStyle(const QString &path, Style &style, QString &error);
    static bool validFileName(const QString &name);
    static std::shared_ptr<OsmAnd::MapStylesCollection> resolve(const Styles &styles, QString &error);

    QDir m_directory;
    Styles m_styles;
    std::shared_ptr<OsmAnd::MapStylesCollection> m_collection;
    bool m_configured = false;
};
