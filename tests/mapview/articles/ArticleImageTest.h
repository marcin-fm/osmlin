#pragma once

#include <QObject>

class ArticleImageTest : public QObject
{
    Q_OBJECT

private slots:
    void displaysArticleImages_data();
    void displaysArticleImages();
};
