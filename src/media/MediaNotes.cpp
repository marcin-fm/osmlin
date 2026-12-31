#include "MediaNotes.h"

#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"

#include <QDateTime>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QGeoCoordinate>
#include <QGuiApplication>
#include <QMediaPlayer>
#include <QMediaMetaData>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>

#include <algorithm>
#include <limits>

namespace {
struct MediaType {
    const char *name;
    const char *icon;
};

std::optional<MediaType> mediaType(const QString &extension)
{
    static const QStringList photos{
        QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("gif"),
        QStringLiteral("webp"), QStringLiteral("bmp"), QStringLiteral("heic"), QStringLiteral("heif"),
        QStringLiteral("svg"),
    };
    static const QStringList videos{
        QStringLiteral("mp4"), QStringLiteral("m4v"), QStringLiteral("mov"), QStringLiteral("avi"),
        QStringLiteral("mkv"), QStringLiteral("webm"),
    };
    static const QStringList audio{
        QStringLiteral("3gp"), QStringLiteral("3gpp"), QStringLiteral("3ga"), QStringLiteral("mp3"),
        QStringLiteral("m4a"), QStringLiteral("aac"), QStringLiteral("wav"), QStringLiteral("ogg"),
        QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("amr"),
    };
    const auto suffix = extension.toLower();
    if (photos.contains(suffix))
        return MediaType{"Photo", "camera-photo"};
    if (videos.contains(suffix))
        return MediaType{"Video", "camera-video"};
    if (audio.contains(suffix))
        return MediaType{"Audio", "audio-input-microphone"};
    return std::nullopt;
}

constexpr QLatin1StringView shortLinkAlphabet("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_~");
constexpr quint32 shortLinkScale = 1u << 24;

QPointF decodeShortLink(QStringView link)
{
    quint32 x = 0;
    quint32 y = 0;
    for (const auto digit : link.first(8)) {
        const auto value = shortLinkAlphabet.indexOf(digit == QLatin1Char('@') ? QLatin1Char('~') : digit);
        for (int bit = 2; bit >= 0; --bit) {
            x = (x << 1) | ((value >> (2 * bit + 1)) & 1);
            y = (y << 1) | ((value >> (2 * bit)) & 1);
        }
    }
    return {x * 360.0 / shortLinkScale - 180.0, y * 180.0 / shortLinkScale - 90.0};
}

QString encodeShortLink(const QPointF &location)
{
    const auto x = std::min(quint32((location.x() + 180) / 360 * shortLinkScale), shortLinkScale - 1);
    const auto y = std::min(quint32((location.y() + 90) / 180 * shortLinkScale), shortLinkScale - 1);
    QString link;
    for (int group = 21; group >= 0; group -= 3) {
        int digit = 0;
        for (int bit = group + 2; bit >= group; --bit) {
            digit = (digit << 2) | (((x >> bit) & 1) << 1) | ((y >> bit) & 1);
        }
        link.append(shortLinkAlphabet.at(digit));
    }
    return link + QStringLiteral("--");
}

struct MediaName {
    QString description;
    std::optional<QPointF> location;
    qsizetype suffixStart = -1;
    QDateTime recorded;
};

MediaName mediaName(const QString &stem, const MediaType &type)
{
    static const QRegularExpression current(QStringLiteral(
        R"(\A(?:(.+) )?(Photo|Video|Audio)_(\d{4}-\d{2}-\d{2}_\d{2}-\d{2}-\d{2})(?:_([A-Za-z0-9_~@]{8}--))?(?:_([1-9]\d*))?\z)"));
    static const QRegularExpression legacy(QStringLiteral(
        R"(\A(?:(.+)[ _])?([A-Za-z0-9_~@]{8}--)[.-]([1-9]\d*)\z)"));
    const auto match = current.match(stem);
    if (match.hasMatch() && match.capturedView(2) == QLatin1StringView(type.name)) {
        const auto timestamp = match.capturedView(3);
        const auto date = QDate::fromString(timestamp.first(10), QStringLiteral("yyyy-MM-dd"));
        const auto time = QTime::fromString(timestamp.last(8), QStringLiteral("HH-mm-ss"));
        if (date.isValid() && time.isValid()) {
            const auto link = match.capturedView(4);
            return {match.captured(1), link.isEmpty() ? std::nullopt : std::optional(decodeShortLink(link)),
                    match.capturedStart(2), QDateTime(date, time)};
        }
    }
    const auto old = legacy.match(stem);
    if (old.hasMatch())
        return {old.captured(1), decodeShortLink(old.capturedView(2)), old.capturedStart(2), {}};
    return {};
}
}

MediaNotes::MediaNotes(const QString &directory, QSettings &settings, ApplicationProfiles &profiles,
                       DirectoryCheck check)
    : m_directory(QDir(directory).absolutePath())
    , m_check(std::move(check))
    , m_settings(settings)
    , m_profiles(profiles)
{
    const int mode = m_settings.value(QStringLiteral("mediaNotes/sortMode"), NameAscending).toInt();
    if (mode >= NameAscending && mode <= ShortestFirst)
        m_sortMode = mode;
    m_grouped = m_settings.value(QStringLiteral("mediaNotes/grouped"), false).toBool();
    m_gridView = m_settings.value(QStringLiteral("mediaNotes/gridView"), false).toBool();
    connect(&profiles, &ApplicationProfiles::activeChanged, this, &MediaNotes::loadVisibility);
    connect(&profiles, &ApplicationProfiles::unitsChanged, this, [this] {
        if (m_sortMode == Nearest)
            emit notesChanged();
    });
    loadVisibility();
    refresh();
}

QVariantMap MediaNotes::Note::details() const
{
    auto format = QFileInfo(id).suffix().toUpper();
    if (format == QLatin1String("JPG"))
        format = QStringLiteral("JPEG");
    else if (format == QLatin1String("3GPP") || format == QLatin1String("3GA"))
        format = QStringLiteral("3GP");
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("title"), title},
        {QStringLiteral("description"), description},
        {QStringLiteral("type"), type},
        {QStringLiteral("icon"), icon},
        {QStringLiteral("modified"), modified},
        {QStringLiteral("created"), recorded.isValid() ? recorded : modified},
        {QStringLiteral("format"), format},
        {QStringLiteral("size"), size},
        {QStringLiteral("duration"), duration.value_or(0)},
        {QStringLiteral("durationKnown"), durationKnown},
        {QStringLiteral("hasLocation"), location.has_value()},
        {QStringLiteral("location"), location.value_or(QPointF())},
    };
}

bool MediaNotes::Note::operator==(const Note &other) const
{
    return id == other.id && modified == other.modified && size == other.size;
}

QVariantList MediaNotes::notes() const
{
    QList<const Note *> ordered;
    ordered.reserve(m_notes.size());
    for (const auto &note : m_notes)
        ordered.append(&note);
    if (m_sortMode == Nearest && m_sortReference) {
        const QGeoCoordinate reference(m_sortReference->y(), m_sortReference->x());
        const auto distance = [&reference](const Note *note) {
            return note->location
                ? reference.distanceTo(QGeoCoordinate(note->location->y(), note->location->x()))
                : std::numeric_limits<double>::infinity();
        };
        std::stable_sort(ordered.begin(), ordered.end(), [&distance](const Note *first, const Note *second) {
            return distance(first) < distance(second);
        });
    } else if (m_sortMode == LongestFirst || m_sortMode == ShortestFirst) {
        std::stable_sort(ordered.begin(), ordered.end(), [this](const Note *first, const Note *second) {
            if (first->durationKnown != second->durationKnown)
                return first->durationKnown;
            if (!first->durationKnown)
                return false;
            const auto firstDuration = *first->duration;
            const auto secondDuration = *second->duration;
            return m_sortMode == LongestFirst ? firstDuration > secondDuration : firstDuration < secondDuration;
        });
    }
    QVariantList items;
    items.reserve(ordered.size());
    for (const auto *note : ordered) {
        auto details = note->details();
        if (m_sortMode == Nearest && m_sortReference && note->location) {
            const QGeoCoordinate reference(m_sortReference->y(), m_sortReference->x());
            const QGeoCoordinate target(note->location->y(), note->location->x());
            if (reference.isValid() && target.isValid())
                details.insert(QStringLiteral("distanceText"),
                               UnitFormatter::distance(reference.distanceTo(target), m_profiles.distanceUnit()));
        }
        items.append(details);
    }
    return items;
}

QVariantMap MediaNotes::details(const QString &id) const
{
    const auto note = std::find_if(m_notes.cbegin(), m_notes.cend(),
                                   [&id](const Note &item) { return item.id == id; });
    return note == m_notes.cend() ? QVariantMap{} : note->details();
}

QList<MediaNotes::Pin> MediaNotes::pins() const
{
    QList<Pin> pins;
    if (m_showOnMap) {
        for (const auto &note : m_notes) {
            if (note.location)
                pins.append({note.id, *note.location});
        }
    }
    return pins;
}

void MediaNotes::refresh()
{
    // Keep the last known library while a selected volume is detached, and
    // do not enumerate a different filesystem mounted at the same path.
    if ((m_check || m_settings.contains(QStringLiteral("storage/media"))) && !prepareDirectory())
        return;
    QList<Note> notes;
    const auto files = QDir(m_directory).entryInfoList(QDir::Files | QDir::Readable | QDir::NoSymLinks);
    for (const auto &file : files) {
        const auto type = mediaType(file.suffix());
        if (!type || file.size() <= 0)
            continue;
        const auto stem = file.completeBaseName();
        const auto name = mediaName(stem, *type);
        notes.append({file.fileName(), name.description.isEmpty() ? stem : name.description,
                      name.suffixStart >= 0 ? name.description : stem,
                      QString::fromLatin1(type->name), QString::fromLatin1(type->icon),
                      file.lastModified(), name.recorded, file.size(), name.location, {}});
    }
    std::sort(notes.begin(), notes.end(), [this](const Note &first, const Note &second) {
        if (m_sortMode == LastModified && first.modified != second.modified)
            return first.modified > second.modified;
        if ((m_sortMode == SizeDescending || m_sortMode == SizeAscending) && first.size != second.size)
            return m_sortMode == SizeDescending ? first.size > second.size : first.size < second.size;
        if (m_sortMode == NewestFirst || m_sortMode == OldestFirst) {
            const auto &firstDate = first.recorded.isValid() ? first.recorded : first.modified;
            const auto &secondDate = second.recorded.isValid() ? second.recorded : second.modified;
            if (firstDate != secondDate)
                return m_sortMode == NewestFirst ? firstDate > secondDate : firstDate < secondDate;
        }
        const int byName = QString::compare(first.title, second.title, Qt::CaseInsensitive);
        if (byName != 0)
            return m_sortMode == NameDescending ? byName > 0 : byName < 0;
        return first.id < second.id;
    });
    if (m_notes != notes) {
        QHash<QString, const Note *> previous;
        for (const auto &note : std::as_const(m_notes))
            previous.insert(note.id, &note);
        for (auto &note : notes) {
            const auto *old = previous.value(note.id);
            if (old && *old == note) {
                note.duration = old->duration;
                note.durationKnown = old->durationKnown;
            }
        }
        m_notes = std::move(notes);
        emit notesChanged();
    }
    readNextDuration();
}

void MediaNotes::setSortMode(int mode)
{
    if (mode < NameAscending || mode > ShortestFirst || mode == m_sortMode)
        return;
    const bool derivedOrderChanged = m_sortMode >= Nearest || mode >= Nearest;
    m_sortMode = mode;
    m_settings.setValue(QStringLiteral("mediaNotes/sortMode"), mode);
    emit sortModeChanged();
    refresh();
    if (derivedOrderChanged)
        emit notesChanged();
}

void MediaNotes::readNextDuration()
{
    if (m_durationNote || (m_sortMode != LongestFirst && m_sortMode != ShortestFirst))
        return;
    const auto next = std::find_if(m_notes.cbegin(), m_notes.cend(), [](const Note &note) {
        return note.type != QLatin1String("Photo") && !note.duration;
    });
    if (next == m_notes.cend())
        return;
    if ((m_check || m_settings.contains(QStringLiteral("storage/media"))) && !prepareDirectory())
        return;

    if (!m_durationReader) {
        m_durationReader = new QMediaPlayer(this);
        m_durationTimeout = new QTimer(this);
        m_durationTimeout->setSingleShot(true);
        connect(m_durationTimeout, &QTimer::timeout, this, [this] { finishDuration(0); });
        connect(m_durationReader, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
            if (status == QMediaPlayer::LoadedMedia || status == QMediaPlayer::InvalidMedia)
                finishDuration(status == QMediaPlayer::LoadedMedia ? m_durationReader->duration() : 0,
                               status == QMediaPlayer::LoadedMedia
                                   && m_durationReader->metaData().value(QMediaMetaData::Duration).isValid());
        });
    }

    m_durationNote = *next;
    m_durationTimeout->start(3000);
    const QFileInfo file(QDir(m_directory).filePath(next->id));
    if (file.isFile() && !file.isSymLink() && file.isReadable())
        m_durationReader->setSource(QUrl::fromLocalFile(file.absoluteFilePath()));
    else
        finishDuration(0);
}

void MediaNotes::finishDuration(qint64 milliseconds, bool known)
{
    if (!m_durationNote)
        return;
    const auto note = std::find(m_notes.begin(), m_notes.end(), *m_durationNote);
    if (note != m_notes.end()) {
        note->duration = qMax<qint64>(0, milliseconds);
        note->durationKnown = known;
    }
    m_durationNote.reset();
    m_durationTimeout->stop();
    m_durationReader->setSource({});
    emit notesChanged();
    QTimer::singleShot(0, this, &MediaNotes::readNextDuration);
}

void MediaNotes::setSortReference(const QPointF &location)
{
    const auto reference = QGeoCoordinate(location.y(), location.x()).isValid()
        ? std::optional(location) : std::nullopt;
    if (m_sortReference == reference)
        return;
    m_sortReference = reference;
    if (m_sortMode == Nearest)
        emit notesChanged();
}

void MediaNotes::setGrouped(bool grouped)
{
    if (m_grouped == grouped)
        return;
    m_grouped = grouped;
    m_settings.setValue(QStringLiteral("mediaNotes/grouped"), grouped);
    emit groupedChanged();
}

void MediaNotes::setGridView(bool gridView)
{
    if (m_gridView == gridView)
        return;
    m_gridView = gridView;
    m_settings.setValue(QStringLiteral("mediaNotes/gridView"), gridView);
    emit gridViewChanged();
}

int MediaNotes::portraitGridColumns() const
{
    const int columns = m_settings.value(QStringLiteral("mediaNotes/portraitGridColumns")).toInt();
    return columns >= 2 && columns <= 5 ? columns : 0;
}

void MediaNotes::setPortraitGridColumns(int columns)
{
    if (columns < 2 || columns > 5 || columns == portraitGridColumns())
        return;
    m_settings.setValue(QStringLiteral("mediaNotes/portraitGridColumns"), columns);
    emit gridColumnsChanged();
}

int MediaNotes::landscapeGridColumns() const
{
    const int columns = m_settings.value(QStringLiteral("mediaNotes/landscapeGridColumns")).toInt();
    return columns >= 4 && columns <= 8 ? columns : 0;
}

void MediaNotes::setLandscapeGridColumns(int columns)
{
    if (columns < 4 || columns > 8 || columns == landscapeGridColumns())
        return;
    m_settings.setValue(QStringLiteral("mediaNotes/landscapeGridColumns"), columns);
    emit gridColumnsChanged();
}

QString MediaNotes::visibilityKey() const
{
    return QStringLiteral("profiles/%1/mediaNotes/showOnMap").arg(m_profiles.active());
}

void MediaNotes::loadVisibility()
{
    const bool show = m_settings.value(visibilityKey(), true).toBool();
    if (show == m_showOnMap)
        return;
    m_showOnMap = show;
    emit showOnMapChanged();
}

void MediaNotes::setShowOnMap(bool show)
{
    if (m_showOnMap == show)
        return;
    m_settings.setValue(visibilityKey(), show);
    m_showOnMap = show;
    emit showOnMapChanged();
}

bool MediaNotes::prepareDirectory()
{
    // Never recreate a selected removable location after it has disappeared:
    // doing so would silently save notes on the underlying filesystem.
    if (m_check || m_settings.contains(QStringLiteral("storage/media"))) {
        const QFileInfo directory(m_directory);
        const QStorageInfo mount(m_directory);
        const auto device = m_settings.value(QStringLiteral("storage/mediaDevice")).toByteArray();
        if ((m_check && !m_check(m_directory)) || directory.isSymLink() || !directory.isDir()
            || !directory.isReadable() || !directory.isWritable()
            || !mount.isValid() || !mount.isReady() || mount.isReadOnly()
            || (!device.isEmpty() && mount.device() != device))
            return fail(tr("The media notes storage is unavailable. Reconnect it and try again."));
        setError({});
        return true;
    }
    if (!QDir().mkpath(m_directory))
        return fail(tr("Could not create the media notes folder."));
    setError({});
    return true;
}

bool MediaNotes::importFile(const QUrl &source)
{
    const QFileInfo file(source.toLocalFile());
    if (!source.isLocalFile() || !file.isFile() || !file.isReadable() || !mediaType(file.suffix()))
        return fail(tr("Choose a readable photo, audio, or video file."));
    if (file.size() <= 0)
        return fail(tr("The media file is empty."));
    if (!prepareDirectory())
        return false;
    const auto destination = QDir(m_directory).filePath(file.fileName());
    if (QFileInfo::exists(destination))
        return fail(tr("A media note with this filename already exists."));
    if (!QFile::copy(file.absoluteFilePath(), destination))
        return fail(tr("Could not copy the media note."));
    setError({});
    refresh();
    return true;
}

QString MediaNotes::notePath(const QString &id)
{
    if (!prepareDirectory())
        return {};
    if (!details(id).isEmpty()) {
        const QFileInfo file(QDir(m_directory).filePath(id));
        if (file.isFile() && !file.isSymLink() && file.isReadable() && file.size() > 0)
            return file.absoluteFilePath();
        refresh();
    }
    fail(tr("This media note is no longer available."));
    return {};
}

QUrl MediaNotes::localUrl(const QString &id)
{
    const auto path = notePath(id);
    if (path.isEmpty())
        return {};
    setError({});
    return QUrl::fromLocalFile(path);
}

QString MediaNotes::formatDuration(const QVariant &milliseconds) const
{
    bool valid = false;
    const auto value = milliseconds.toLongLong(&valid);
    if (!milliseconds.isValid() || milliseconds.isNull() || !valid)
        return {};
    const auto seconds = qMax<qint64>(0, value) / 1000;
    const auto minutes = seconds / 60;
    const auto tail = QString::number(seconds % 60).rightJustified(2, QLatin1Char('0'));
    if (minutes < 60)
        return QString::number(minutes).rightJustified(2, QLatin1Char('0')) + QLatin1Char(':') + tail;
    return QString::number(minutes / 60) + QLatin1Char(':')
        + QString::number(minutes % 60).rightJustified(2, QLatin1Char('0')) + QLatin1Char(':') + tail;
}

void MediaNotes::copyDetail(const QString &value)
{
    QGuiApplication::clipboard()->setText(value);
}

bool MediaNotes::openFile(const QString &id)
{
    const auto url = localUrl(id);
    if (url.isEmpty())
        return false;
    if (!QDesktopServices::openUrl(url))
        return fail(tr("Could not open the media note in a local player."));
    return true;
}

bool MediaNotes::saveCopy(const QString &id, const QUrl &destination)
{
    const auto path = notePath(id);
    if (path.isEmpty())
        return false;
    if (!destination.isLocalFile() || destination.toLocalFile().isEmpty())
        return fail(tr("Choose a local destination for the media note."));
    const QFileInfo target(destination.toLocalFile());
    if (target.exists() || target.isSymLink())
        return fail(tr("A file already exists at the destination."));
    if (!QFile::copy(path, target.absoluteFilePath()))
        return fail(tr("Could not save a copy of the media note."));
    setError({});
    return true;
}

bool MediaNotes::shareNotes(const QStringList &ids)
{
    if (ids.isEmpty())
        return fail(tr("Select at least one media note."));
    QStringList arguments;
    for (const auto &id : ids) {
        const auto path = notePath(id);
        if (path.isEmpty())
            return false;
        arguments << QStringLiteral("--attach") << path;
    }
    const auto email = QStandardPaths::findExecutable(QStringLiteral("xdg-email"));
    if (email.isEmpty() || !QProcess::startDetached(email, arguments))
        return fail(tr("Could not launch the email sharing application."));
    setError({});
    return true;
}

bool MediaNotes::attachToFavorite(const QString &id, int row, const QVariantMap &original)
{
    if (notePath(id).isEmpty())
        return false;
    if (!m_favorites)
        return fail(tr("Favorites are unavailable."));
    const QUrl href(QStringLiteral("osmand://media/") + id);
    if (!m_favorites->attachMedia(row, original, href, details(id).value(QStringLiteral("title")).toString()))
        return fail(m_favorites->error());
    setError({});
    return true;
}

QString MediaNotes::attachmentKey(const QString &id) const
{
    return QUrl(QStringLiteral("osmand://media/") + id).toString();
}

QVariantList MediaNotes::attachedFavorites(const QString &id) const
{
    if (!m_favorites || id.isEmpty())
        return {};
    return m_favorites->favoritesWithMedia(QUrl(QStringLiteral("osmand://media/") + id));
}

bool MediaNotes::detachFromFavorite(const QString &id, const QString &favoriteId)
{
    if (!m_favorites)
        return fail(tr("Favorites are unavailable."));
    if (id.isEmpty() || favoriteId.isEmpty())
        return fail(tr("Choose a media attachment to detach."));
    if (!m_favorites->detachMedia(favoriteId, QUrl(QStringLiteral("osmand://media/") + id)))
        return fail(m_favorites->error());
    setError({});
    return true;
}

QString MediaNotes::renameNote(const QString &id, const QString &description)
{
    const auto path = notePath(id);
    if (path.isEmpty())
        return {};
    const auto name = description.trimmed();
    static const QRegularExpression illegal(QStringLiteral(R"([<>:"/\\|?*\x00-\x1f\x7f])"));
    if (name.isEmpty() || name.startsWith(QLatin1Char('.')) || name.contains(illegal)) {
        fail(tr("Choose a nonempty name without filename separators or special characters."));
        return {};
    }

    const QFileInfo file(path);
    const auto stem = file.completeBaseName();
    const auto parsed = mediaName(stem, *mediaType(file.suffix()));
    const auto newStem = parsed.suffixStart >= 0
        ? name + QLatin1Char(' ') + stem.mid(parsed.suffixStart) : name;
    const auto newId = newStem + QLatin1Char('.') + file.suffix();
    if (newId == id) {
        setError({});
        return id;
    }
    if (newId.toUtf8().size() > 255) {
        fail(tr("The media note name is too long."));
        return {};
    }
    const QFileInfo destination(QDir(m_directory).filePath(newId));
    if (destination.exists() || destination.isSymLink()) {
        fail(tr("A media note with this filename already exists."));
        return {};
    }
    const QUrl href(QStringLiteral("osmand://media/") + id);
    if (m_favorites && m_favorites->hasMediaLink(href)) {
        // Keep both paths valid while the favorites document is replaced.
        const QString newPath = destination.absoluteFilePath();
        if (!QFile::copy(path, newPath)) {
            fail(tr("Could not copy the media note to its new name."));
            return {};
        }
        const QUrl newHref(QStringLiteral("osmand://media/") + newId);
        if (!m_favorites->replaceMediaLink(href, newHref, newId)) {
            const auto error = m_favorites->error();
            if (!QFile::remove(newPath))
                refresh();
            fail(error);
            return {};
        }
        if (!QFile::remove(path)) {
            refresh();
            fail(tr("The note was renamed, but its original copy could not be removed."));
            return newId;
        }
    } else if (!QFile::rename(path, destination.absoluteFilePath())) {
        fail(tr("Could not rename the media note."));
        return {};
    }
    setError({});
    refresh();
    return newId;
}

void MediaNotes::beginSelection(QObject *owner)
{
    if (!owner)
        return;
    if (!m_selectionNoteIds.contains(owner))
        connect(owner, &QObject::destroyed, this, [this, owner] { m_selectionNoteIds.remove(owner); });
    auto &ids = m_selectionNoteIds[owner];
    ids.clear();
    for (const auto &note : std::as_const(m_notes))
        ids.insert(note.id);
}

void MediaNotes::endSelection(QObject *owner)
{
    auto it = m_selectionNoteIds.find(owner);
    if (it != m_selectionNoteIds.end())
        it->clear();
}

bool MediaNotes::removeNote(const QString &id, QObject *selectionOwner)
{
    // A selected item can outlive a refresh after its file was removed externally.
    // Restrict missing-file cleanup to the active selection snapshot.
    if (!QFileInfo(m_directory).isDir() || !prepareDirectory())
        return fail(tr("The media notes storage is unavailable. Reconnect it and try again."));
    if (id.isEmpty() || QFileInfo(id).fileName() != id)
        return fail(tr("This media note is no longer available."));
    const bool current = !details(id).isEmpty();
    if (!current && !m_selectionNoteIds.value(selectionOwner).contains(id))
        return fail(tr("This media note is no longer available."));
    const QFileInfo file(QDir(m_directory).filePath(id));
    if (file.isSymLink() || (file.exists() && (!current
                                               || !file.isFile() || !file.isReadable() || file.size() <= 0)))
        return fail(tr("This media note is no longer available."));
    const bool missing = !file.exists();
    const auto path = file.absoluteFilePath();
    const QUrl href(QStringLiteral("osmand://media/") + id);
    const bool attached = m_favorites && m_favorites->hasMediaLink(href);
    // Save the links first so a failed save never leaves a reference to a deleted file.
    if (attached && !m_favorites->replaceMediaLink(href, {}, {}))
        return fail(m_favorites->error());
    if (!missing && !QFile::remove(path))
        return fail(attached ? tr("Favorite attachments were removed, but the media file could not be deleted.")
                             : tr("Could not delete the media note."));
    if (selectionOwner && m_selectionNoteIds.contains(selectionOwner))
        m_selectionNoteIds[selectionOwner].remove(id);
    setError({});
    refresh();
    return true;
}

QString MediaNotes::saveCapture(const QString &recording, const QPointF &location)
{
    setError({});
    if (!prepareDirectory())
        return {};
    const QFileInfo file(recording);
    const auto type = mediaType(file.suffix());
    if (!type || !file.isFile() || file.isSymLink() || file.size() <= 0) {
        fail(tr("The captured media is empty or unavailable."));
        return {};
    }
    const auto stem = QStringLiteral("%1_%2_%3").arg(
        QLatin1StringView(type->name),
        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss")),
        encodeShortLink(location));
    const QDir directory(m_directory);
    for (int suffix = 1; suffix <= 1000; ++suffix) {
        const auto id = QStringLiteral("%1_%2.%3").arg(stem).arg(suffix).arg(file.suffix());
        const auto destination = directory.filePath(id);
        const QFileInfo existing(destination);
        if (existing.exists() || existing.isSymLink())
            continue;
        if (QFile::rename(recording, destination)) {
            setShowOnMap(true);
            refresh();
            return id;
        }
        break;
    }
    fail(tr("Could not save the media note."));
    return {};
}

bool MediaNotes::fail(const QString &message)
{
    setError(message);
    return false;
}

void MediaNotes::setError(const QString &message)
{
    if (m_error == message)
        return;
    m_error = message;
    emit errorChanged();
}
