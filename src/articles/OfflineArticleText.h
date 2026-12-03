#pragma once

#include <QString>
#include <QVariantList>

namespace OfflineArticleText {
QString plainText(const QString &source);
int imageCount(const QString &source);
bool isEmbeddedImage(const QString &source);
QVariantList images(const QString &source);
QVariantList links(const QString &source, const QString &articleBase = {});
QVariantList sections(const QString &source);
}
