#pragma once

#include <OsmAndCore/GpxDocument.h>

namespace FavoriteGpx {
using Document = OsmAnd::GpxDocument;
std::shared_ptr<Document> copyDocument(const Document &source);
std::shared_ptr<Document::WptPt> copyPoint(const Document::WptPt &source);
void setExtension(Document::WptPt &point, const QString &name, const QString &value);
bool editableFavorite(const Document::WptPt &point);
}
