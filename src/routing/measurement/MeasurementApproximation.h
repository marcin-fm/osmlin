#pragma once

#include "routing/RouteProvider.h"

#include <QFutureWatcher>
#include <QObject>
#include <QTimer>
#include <functional>
#include <memory>

// Owns one approximation job until its finished notification, including cancellation.
class MeasurementApproximation : public QObject
{
    Q_OBJECT
public:
    using Function = std::function<RouteProvider::Route(
        const QList<QUrl> &, const QList<QPointF> &, const QString &, double,
        const RouteProvider::Options &, const std::shared_ptr<RouteProvider::ApproximationProgress> &)>;

    struct Request {
        QList<QList<QPointF>> paths;
        QList<QUrl> maps;
        QString router;
        double distance;
        RouteProvider::Options options;
        quint64 routerGeneration;
    };
    struct Result {
        int revision = 0;
        quint64 routerGeneration = 0;
        QList<RouteProvider::Route> segments;
        QString error;
    };

    explicit MeasurementApproximation(Function function);
    ~MeasurementApproximation() override;
    void start(Request request);
    void cancel();
    void waitForFinished();
    bool running() const { return m_running; }
    double progress() const;

signals:
    void progressChanged();
    void finished(const Result &result, bool current);

private:
    Function m_function;
    QFutureWatcher<Result> m_worker;
    QTimer m_timer;
    std::shared_ptr<RouteProvider::ApproximationProgress> m_progress;
    int m_revision = 0;
    bool m_running = false;
};
