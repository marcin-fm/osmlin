#pragma once

#include <QByteArrayView>
#include <QFile>
#include <QSaveFile>

namespace GpxEdit {
enum class Result { Saved, Changed, Failed };

// Bound the extra memory needed to recheck a large GPX before publication.
// This detects stale input; it does not lock out external writers.
inline bool matchesSource(const QString &path, QByteArrayView expected)
{
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly))
        return false;
    while (!expected.isEmpty()) {
        const auto bytes = input.read(64 * 1024);
        if (bytes.isEmpty() || !expected.startsWith(QByteArrayView(bytes)))
            return false;
        expected = expected.sliced(bytes.size());
    }
    return input.read(1).isEmpty() && input.error() == QFileDevice::NoError;
}

inline Result replace(const QString &path, const QByteArray &source, const QByteArray &result)
{
    if (!matchesSource(path, source))
        return Result::Changed;
    QSaveFile output(path);
    return output.open(QIODevice::WriteOnly) && output.write(result) == result.size() && output.commit()
        ? Result::Saved : Result::Failed;
}
}
