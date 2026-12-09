#pragma once

#include <QString>

#include <optional>

class QByteArray;
class PlaceBackup;

namespace CloudGpx {
constexpr qsizetype downloadLimit = 64 * 1024 * 1024;
constexpr qsizetype appearanceLimit = 64 * 1024;

struct Appearance {
    struct Split {
        QString type;
        double interval;
    };

    QString color;
    QString width;
    std::optional<Split> split;
};

bool validPath(const QString &name);
QByteArray encodeGzip(const QByteArray &plain);
QByteArray decodeGzip(const QByteArray &gzip, qsizetype limit);
std::optional<Appearance> decodeAppearance(const QString &name, const QByteArray &gzip);

// Restore a selected remote version as a local copy, without overwriting existing places.
QString restore(const QString &type, const QString &name, const QByteArray &gzip, const Appearance &appearance,
                PlaceBackup &backup, bool &appearanceSaved, qint64 sourceTime, bool &timeSaved);
}
