#include <OsmAndCore/QtExtensions.h>

#include "places/Favorites.h"
#include "places/FavoriteGpx.h"

#include <OsmAndCore/GpxDocument.h>

#include <QSet>
#include <algorithm>
#include <utility>

namespace {
using Document = OsmAnd::GpxDocument;
using FavoriteGpx::copyDocument;
using FavoriteGpx::copyPoint;
using FavoriteGpx::editableFavorite;
const auto markerId = QStringLiteral("osmlin_marker_id");

QPointF coordinates(const Document::WptPt &point)
{
    return {point.position.longitude, point.position.latitude};
}
}

QVariantList Favorites::mediaAttachmentTargets() const
{
    QVariantList targets;
    for (int row = 0; row < rowCount(); ++row) {
        const auto details = favoriteDetails(row);
        if (details.value(QStringLiteral("editable")).toBool()) {
            auto target = details;
            target.insert(QStringLiteral("row"), row);
            targets.append(target);
        }
    }
    return targets;
}

QVariantMap Favorites::mediaAttachmentSummaries() const
{
    QVariantMap summaries;
    for (const auto &point : m_document->points) {
        QSet<QString> seen;
        for (const auto &link : point->links) {
            if (!link || link->url.scheme() != QLatin1String("osmand")
                || link->url.host() != QLatin1String("media"))
                continue;
            const auto key = link->url.toString();
            if (seen.contains(key))
                continue;
            seen.insert(key);
            auto summary = summaries.value(key).toMap();
            summary.insert(QStringLiteral("name"), point->name);
            summary.insert(QStringLiteral("count"), summary.value(QStringLiteral("count")).toInt() + 1);
            summaries.insert(key, summary);
        }
    }
    return summaries;
}

QVariantList Favorites::favoritesWithMedia(const QUrl &href) const
{
    QVariantList favorites;
    for (const auto &point : m_document->points) {
        const auto attached = std::any_of(point->links.cbegin(), point->links.cend(),
            [&href](const auto &link) { return link && link->url == href; });
        if (attached) {
            favorites.append(QVariantMap{
                {QStringLiteral("id"), point->getValues().value(markerId).toString()},
                {QStringLiteral("name"), point->name},
                {QStringLiteral("group"), point->type},
                {QStringLiteral("location"), coordinates(*point)}
            });
        }
    }
    return favorites;
}

bool Favorites::hasMediaLink(const QUrl &href) const
{
    for (const auto &point : m_document->points)
        for (const auto &link : point->links)
            if (link && link->url == href)
                return true;
    return false;
}

bool Favorites::attachMedia(int row, const QVariantMap &original, const QUrl &href, const QString &title)
{
    const auto current = favoriteDetails(row);
    if (current.isEmpty() || !current.value(QStringLiteral("editable")).toBool() || current != original)
        return fail(tr("This favorite is no longer available for editing."));
    const auto &source = *m_document->points.at(row);
    for (const auto &link : source.links)
        if (link && link->url == href)
            return true;
    auto point = copyPoint(source);
    auto link = std::make_shared<Document::Link>();
    link->url = href;
    link->text = title;
    point->links.append(link);
    auto document = copyDocument(*m_document);
    document->points[row] = std::move(point);
    return save(std::move(document));
}

bool Favorites::detachMedia(const QString &favoriteId, const QUrl &href)
{
    for (int row = 0; row < rowCount(); ++row) {
        const auto &source = *m_document->points.at(row);
        if (source.getValues().value(markerId).toString() != favoriteId || !editableFavorite(source))
            continue;
        auto point = copyPoint(source);
        if (!point->links.removeIf([&href](const auto &link) { return link && link->url == href; }))
            break;
        auto document = copyDocument(*m_document);
        document->points[row] = std::move(point);
        return save(std::move(document));
    }
    return fail(tr("This media attachment is no longer available for editing."));
}

bool Favorites::replaceMediaLink(const QUrl &oldUrl, const QUrl &newUrl, const QString &title)
{
    auto document = copyDocument(*m_document);
    for (auto &point : document->points) {
        std::shared_ptr<Document::WptPt> edited;
        for (qsizetype i = 0; i < point->links.size(); ++i) {
            const auto &link = point->links.at(i);
            if (!link || link->url != oldUrl)
                continue;
            if (!edited)
                edited = copyPoint(*point);
            if (newUrl.isEmpty())
                continue;
            auto replacement = std::make_shared<Document::Link>();
            replacement->value = link->value;
            replacement->attributes = link->attributes;
            replacement->extensions = link->extensions;
            replacement->url = newUrl;
            replacement->text = title;
            edited->links[i] = std::move(replacement);
        }
        if (edited && newUrl.isEmpty())
            edited->links.removeIf([&oldUrl](const auto &link) { return link && link->url == oldUrl; });
        if (edited)
            point = std::move(edited);
    }
    return save(std::move(document));
}
