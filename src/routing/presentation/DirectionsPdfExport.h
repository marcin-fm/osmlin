#pragma once

#include <QString>
#include <QVariantList>
#include <functional>

class QUrl;

namespace DirectionsPdfExport {
QString html(const QString &title, const QString &summary, const QVariantList &directions);
bool save(const QUrl &file, const QVariantList &directions,
          const std::function<bool()> &publicTransport, const std::function<QString()> &summary);
}
