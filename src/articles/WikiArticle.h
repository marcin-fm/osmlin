#pragma once

#include <QHash>
#include <QPointF>
#include <QStringList>
#include <QVariantList>

#include <memory>

namespace OsmAnd { class Amenity; class IObfsCollection; class IQueryController; }

namespace WikiArticle {

struct Text {
    QString title;
    QString body;
    QVariantList sections;
    QVariantList links;
    int imageCount = 0;
    QVariantList images;
};

struct Article {
    QHash<QString, Text> translations;
    QString language;
};

QString linkedTitle(const QString &reference);
QVariantList overlayLanguages();
bool matchesOverlayLanguages(const OsmAnd::Amenity &amenity, const QStringList &languages);
Article fromTags(const QHash<QString, QString> &tags, const QHash<QString, QString> &names,
                 const QString &title, const QString &preferredLanguage);
Article find(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
             const QPointF &location, const QString &title, const QString &language,
             const QString &reference = {},
             const std::shared_ptr<const OsmAnd::IQueryController> &controller = {});

}
