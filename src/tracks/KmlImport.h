#pragma once

#include <memory>

class QString;
namespace OsmAnd { class GpxDocument; }

namespace KmlImport {
std::shared_ptr<OsmAnd::GpxDocument> load(const QString &path);
}
