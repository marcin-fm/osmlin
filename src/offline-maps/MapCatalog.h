#pragma once

#include <QList>
#include <QByteArray>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <memory>
#include <mutex>
#include <functional>
#include <utility>

namespace MapCatalog {

struct InstallControl {
    std::mutex mutex;
    bool cancelled = false;
    bool committed = false;
    bool protectTrack = false;
    std::function<QString(const QString &)> validateStaged;
    bool cancel();
    bool isCancelled();
};

enum class Type { Standard, Roads, Contours, Wikipedia, Depth, Travel, StarMap, Font, Hillshade, Slope, Sqlite, DepthContour, GeoTiff, Gpx, Weather, Voice };

struct Entry {
    QString title;
    QString archiveName;
    QString fileName;
    qint64 downloadSize = 0;
    qint64 installedSize = 0;
    qint64 timestamp = 0;
    Type type = Type::Standard;
    bool incremental = false;
    QString description;
    QString regionId;
    QUrl sourceUrl;
    QString firstSubName;
    QString secondSubName;
    QString sourceName;
    QString subfolder;
    bool deprecated = false;
    QString downloadActionLabel;
    QVariantList descriptionLinks;
    QString catalogOwner;

    QString catalogId() const { return sourceUrl.isEmpty() ? archiveName : fileName; }
    bool matchesTitle(const QString &filter) const;
};

struct Index {
    QList<Entry> entries;
    QString error;
};

std::pair<const Entry *, bool> findEntry(const QList<Entry> &entries,
                                         const QString &catalogId);

Index readIndex(const QByteArray &gzip);
Index readLiveIndex(const QByteArray &xml, const QString &region, qint64 since);
Type fileType(const QString &name);
QString typeLabel(Type type);
QString fileTitle(const QString &name);
QUrl downloadUrl(QUrl endpoint, const Entry &entry);
QString liveRegion(const QString &baseMap);
QString livePatchRegion(const QString &name);
QUrl liveIndexUrl(QUrl endpoint, const QString &region, qint64 since);
qint64 installedTimestamp(const QString &path);
qint64 liveTimestamp(const QString &path);
bool validMapFile(const QString &path);
bool validElevationFile(const QString &path);
QString installArchive(const QString &archivePath, const Entry &entry, const QString &directory,
                       std::shared_ptr<InstallControl> control = {});

}
