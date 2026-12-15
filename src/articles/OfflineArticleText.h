#pragma once

#include <QString>
#include <QVariantList>

namespace OfflineArticleText {
struct Parsed {
    QString plainText;
    QVariantList sections;
    QVariantList links;
    QVariantList images;
    int imageCount = 0;
};

Parsed parse(const QString &source, const QString &articleBase = {});
QString plainText(const QString &source);
int imageCount(const QString &source);
bool isEmbeddedImage(const QString &source);
QVariantList images(const QString &source);
QVariantList links(const QString &source, const QString &articleBase = {});
QVariantList sections(const QString &source);
}
