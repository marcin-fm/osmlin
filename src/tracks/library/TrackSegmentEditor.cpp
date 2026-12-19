#include "TrackSegmentEditor.h"

#include "GpxEdit.h"
#include "GpxTrackLoader.h"
#include "tracks/TrackSegments.h"
#include "tracks/Tracks.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryFile>

TrackSegmentEditor::Result TrackSegmentEditor::remove(const QString &path, int selected, int count,
                                                      const QByteArray &revision)
{
    QFile input(path);
    if (path.isEmpty() || revision.isEmpty() || !input.open(QIODevice::ReadOnly))
        return Result::Unavailable;

    const auto source = input.readAll();
    if (input.error() != QFileDevice::NoError
        || QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex() != revision)
        return Result::Changed;

    QByteArray output;
    if (!TrackSegments::remove(source, output, selected, count))
        return Result::InvalidSegments;

    QTemporaryFile preview;
    if (!preview.open() || preview.write(output) != output.size() || !preview.flush())
        return Result::SaveFailed;
    if (!Tracks::hasContent(GpxTrackLoader::load(preview.fileName())))
        return Result::LastGeometry;

    input.close();
    switch (GpxEdit::replace(path, source, output)) {
    case GpxEdit::Result::Saved:
        return Result::Saved;
    case GpxEdit::Result::Changed:
        return Result::Changed;
    case GpxEdit::Result::Failed:
        return Result::SaveFailed;
    }
    return Result::SaveFailed;
}
