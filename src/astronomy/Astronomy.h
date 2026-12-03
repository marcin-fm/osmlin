#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointF>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration>

class QSettings;

class Astronomy : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString catalogName READ catalogName NOTIFY catalogChanged)
    Q_PROPERTY(bool hasConstellations READ hasConstellations NOTIFY catalogChanged)

public:
    using QObject::QObject;
    explicit Astronomy(QSettings &settings);

    Q_INVOKABLE QVariantList sky(const QPointF &location, const QDateTime &date) const;
    Q_INVOKABLE QVariantList constellationLines(const QPointF &location, const QDateTime &date) const;
    Q_INVOKABLE QVariantList eclipses(const QPointF &location, const QDateTime &date) const;
    Q_INVOKABLE QDateTime adjustObservationTime(const QDateTime &date, const QString &field, int direction) const;
    Q_INVOKABLE bool loadCatalog(const QUrl &file);
    void removeCatalog(const QUrl &file);
    QString catalogName() const;
    bool hasConstellations() const;

signals:
    void catalogChanged();

private:
    struct CatalogObject {
        QString name;
        double rightAscension;
        double declination;
    };

    QList<CatalogObject> m_catalog;
    QHash<int, QPointF> m_constellationStars;
    QList<QPair<int, int>> m_constellationLines;
    QString m_catalogName;
    QSettings *m_settings = nullptr;
};
