#pragma once

#include "WikiArticle.h"

#include <QObject>
#include <QFutureWatcher>
#include <QVariantMap>

#include <memory>

namespace OsmAnd { class IObfsCollection; class SimpleQueryController; }

class WikipediaLookup final : public QObject {
    Q_OBJECT

public:
    explicit WikipediaLookup(QObject *parent = nullptr);
    ~WikipediaLookup() override;

    void setMapSnapshot(uint mapGeneration, const std::shared_ptr<const OsmAnd::IObfsCollection> &collection);
    Q_INVOKABLE void lookup(const QPointF &location, const QString &title, const QString &reference = {});
    Q_INVOKABLE void cancel();
    void waitForFinished();
    void invalidate(uint mapGeneration);

signals:
    void loaded(const QString &language, const QVariantMap &translations);

private:
    void abortActiveRequest();

    uint m_mapGeneration = 0;
    std::shared_ptr<const OsmAnd::IObfsCollection> m_collection;
    quint64 m_request = 0;
    std::shared_ptr<OsmAnd::SimpleQueryController> m_controller;
    QList<QFutureWatcher<WikiArticle::Article> *> m_workers;
};
