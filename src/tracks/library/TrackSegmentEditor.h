#pragma once

#include <QByteArray>
#include <QString>

// Owns the file transaction for deleting one selected GPX track segment.
class TrackSegmentEditor
{
public:
    enum class Result { Saved, Unavailable, Changed, InvalidSegments, SaveFailed, LastGeometry };

    static Result remove(const QString &path, int selected, int count, const QByteArray &revision);
};
