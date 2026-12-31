#pragma once

#include <QDateTime>
#include <QObject>
#include <QPointF>
#include <QQmlEngine>
#include <QSet>
#include <QUrl>
#include <QVariantList>

#include <functional>
#include <optional>

class ApplicationProfiles;
class Favorites;
class QMediaPlayer;
class QSettings;
class QTimer;

class MediaNotes final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Media notes are created by the application")
    Q_PROPERTY(QVariantList notes READ notes NOTIFY notesChanged FINAL)
    Q_PROPERTY(bool showOnMap READ showOnMap WRITE setShowOnMap NOTIFY showOnMapChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(int sortMode READ sortMode WRITE setSortMode NOTIFY sortModeChanged FINAL)
    Q_PROPERTY(bool grouped READ grouped WRITE setGrouped NOTIFY groupedChanged FINAL)
    Q_PROPERTY(bool gridView READ gridView WRITE setGridView NOTIFY gridViewChanged FINAL)
    Q_PROPERTY(int portraitGridColumns READ portraitGridColumns WRITE setPortraitGridColumns NOTIFY gridColumnsChanged FINAL)
    Q_PROPERTY(int landscapeGridColumns READ landscapeGridColumns WRITE setLandscapeGridColumns NOTIFY gridColumnsChanged FINAL)

public:
    static constexpr int MinimumZoom = 10;
    enum SortMode {
        NameAscending, NameDescending, LastModified, SizeDescending, SizeAscending,
        NewestFirst, OldestFirst, Nearest, LongestFirst, ShortestFirst
    };
    Q_ENUM(SortMode)

    struct Pin {
        QString id;
        QPointF location;
    };

    using DirectoryCheck = std::function<bool(const QString &)>;
    MediaNotes(const QString &directory, QSettings &settings, ApplicationProfiles &profiles,
               DirectoryCheck check = {});
    QVariantList notes() const;
    QList<Pin> pins() const;
    bool showOnMap() const { return m_showOnMap; }
    void setShowOnMap(bool show);
    QString error() const { return m_error; }
    int sortMode() const { return m_sortMode; }
    void setSortMode(int mode);
    bool grouped() const { return m_grouped; }
    void setGrouped(bool grouped);
    bool gridView() const { return m_gridView; }
    void setGridView(bool gridView);
    int portraitGridColumns() const;
    void setPortraitGridColumns(int columns);
    int landscapeGridColumns() const;
    void setLandscapeGridColumns(int columns);
    void setFavorites(Favorites *favorites) { m_favorites = favorites; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setSortReference(const QPointF &location);
    Q_INVOKABLE bool importFile(const QUrl &source);
    Q_INVOKABLE bool openFile(const QString &id);
    Q_INVOKABLE QUrl localUrl(const QString &id);
    Q_INVOKABLE void copyDetail(const QString &value);
    Q_INVOKABLE QString formatDuration(const QVariant &milliseconds) const;
    Q_INVOKABLE bool saveCopy(const QString &id, const QUrl &destination);
    Q_INVOKABLE bool shareNotes(const QStringList &ids);
    Q_INVOKABLE bool attachToFavorite(const QString &id, int row, const QVariantMap &original);
    Q_INVOKABLE QVariantList attachedFavorites(const QString &id) const;
    Q_INVOKABLE QString attachmentKey(const QString &id) const;
    Q_INVOKABLE bool detachFromFavorite(const QString &id, const QString &favoriteId);
    Q_INVOKABLE QString renameNote(const QString &id, const QString &description);
    Q_INVOKABLE void beginSelection(QObject *owner);
    Q_INVOKABLE void endSelection(QObject *owner);
    Q_INVOKABLE bool removeNote(const QString &id, QObject *selectionOwner = nullptr);
    Q_INVOKABLE QVariantMap details(const QString &id) const;

signals:
    void notesChanged();
    void showOnMapChanged();
    void errorChanged();
    void sortModeChanged();
    void groupedChanged();
    void gridViewChanged();
    void gridColumnsChanged();

private:
    friend class MediaCapture;
    friend class MediaNotesTest;

    struct Note {
        QString id;
        QString title;
        QString description;
        QString type;
        QString icon;
        QDateTime modified;
        QDateTime recorded;
        qint64 size;
        std::optional<QPointF> location;
        std::optional<qint64> duration;
        bool durationKnown = false;
        QVariantMap details() const;
        bool operator==(const Note &other) const;
    };
    bool fail(const QString &message);
    bool prepareDirectory();
    QString notePath(const QString &id);
    QString saveCapture(const QString &recording, const QPointF &location);
    void setError(const QString &message);
    QString visibilityKey() const;
    void loadVisibility();
    void readNextDuration();
    void finishDuration(qint64 milliseconds, bool known = false);

    QString m_directory;
    DirectoryCheck m_check;
    QSettings &m_settings;
    Favorites *m_favorites = nullptr;
    ApplicationProfiles &m_profiles;
    QList<Note> m_notes;
    QHash<QObject *, QSet<QString>> m_selectionNoteIds;
    bool m_showOnMap = true;
    int m_sortMode = NameAscending;
    std::optional<QPointF> m_sortReference;
    QMediaPlayer *m_durationReader = nullptr;
    QTimer *m_durationTimeout = nullptr;
    std::optional<Note> m_durationNote;
    bool m_grouped = false;
    bool m_gridView = false;
    QString m_error;
};
