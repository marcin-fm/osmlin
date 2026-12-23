#pragma once

#include <QColor>
#include <QStringList>

#include <memory>
#include <optional>

namespace OsmAnd {
class GpxDocument;
}

// Prepares group transactions without publishing model state or notifications.
class FavoriteGroups
{
public:
    struct Change {
        std::shared_ptr<OsmAnd::GpxDocument> document;
        QString error;
        QString oldName;
        QString newName;
        bool removed = false;
    };

    static QStringList names(const OsmAnd::GpxDocument &document);
    static QColor color(const OsmAnd::GpxDocument &document, const QString &group);
    static QString icon(const OsmAnd::GpxDocument &document, const QString &group);
    static QString background(const OsmAnd::GpxDocument &document, const QString &group);
    static bool visible(const OsmAnd::GpxDocument &document, const QString &group);
    static int removableCount(const OsmAnd::GpxDocument &document, const QString &group);
    static QList<QPair<QString, QString>> changes(const OsmAnd::GpxDocument &document);
    static void recordChange(OsmAnd::GpxDocument &document, const QString &oldName,
                             const std::optional<QString> &newName);
    static Change edit(const OsmAnd::GpxDocument &document, const QString &group, const QString &name,
                       const QString &color, const QString &icon, const QString &background,
                       bool visible, bool applyToExisting);
    static Change remove(const OsmAnd::GpxDocument &document, const QString &group);
};
