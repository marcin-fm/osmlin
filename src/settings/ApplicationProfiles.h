#pragma once

#include "UnitFormatter.h"
#include "backup/ProfileArchive.h"

#include <QColor>
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration>

class QSettings;

class ApplicationProfiles : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY availabilityChanged FINAL)
    Q_PROPERTY(QVariantList profileIcons READ profileIcons CONSTANT FINAL)
    Q_PROPERTY(QString active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(QString routingProfile READ routingProfile NOTIFY activeChanged FINAL)
    Q_PROPERTY(QString startup READ startup WRITE setStartup NOTIFY startupChanged FINAL)
    Q_PROPERTY(bool rememberLast READ rememberLast WRITE setRememberLast NOTIFY startupChanged FINAL)
    Q_PROPERTY(int myPlacesTab READ myPlacesTab WRITE setMyPlacesTab NOTIFY myPlacesTabChanged FINAL)
    Q_PROPERTY(QVariantMap dashboardOptions READ dashboardOptions NOTIFY dashboardOptionsChanged FINAL)
    Q_PROPERTY(QString dashboardEntry READ dashboardEntry WRITE setDashboardEntry NOTIFY dashboardEntryChanged FINAL)
    Q_PROPERTY(QVariantList widgets READ widgets NOTIFY widgetsChanged FINAL)
    Q_PROPERTY(bool quickActionsEnabled READ quickActionsEnabled WRITE setQuickActionsEnabled NOTIFY quickActionsChanged FINAL)
    Q_PROPERTY(QStringList quickActions READ quickActions NOTIFY quickActionsChanged FINAL)
    Q_PROPERTY(bool trackQuickActionAsk READ trackQuickActionAsk NOTIFY quickActionsChanged FINAL)
    Q_PROPERTY(QStringList trackQuickActionChoices READ trackQuickActionChoices NOTIFY quickActionsChanged FINAL)
    Q_PROPERTY(bool showFavorites READ showFavorites WRITE setShowFavorites NOTIFY showFavoritesChanged FINAL)
    Q_PROPERTY(QVariantMap keyboardActions READ keyboardActions NOTIFY keyboardActionsChanged FINAL)
    Q_PROPERTY(QString inputDeviceProfile READ inputDeviceProfile NOTIFY keyboardActionsChanged FINAL)
    Q_PROPERTY(UnitFormatter::DistanceUnit distanceUnit READ distanceUnit WRITE setDistanceUnit NOTIFY unitsChanged FINAL)
    Q_PROPERTY(UnitFormatter::SpeedUnit speedUnit READ speedUnit WRITE setSpeedUnit NOTIFY unitsChanged FINAL)
    Q_PROPERTY(UnitFormatter::AltitudeUnit altitudeUnit READ altitudeUnit WRITE setAltitudeUnit NOTIFY unitsChanged FINAL)
    Q_PROPERTY(UnitFormatter::AngleUnit angleUnit READ angleUnit WRITE setAngleUnit NOTIFY unitsChanged FINAL)
    Q_PROPERTY(double accessibilitySpeechRate READ accessibilitySpeechRate WRITE setAccessibilitySpeechRate NOTIFY accessibilitySpeechRateChanged FINAL)
    Q_PROPERTY(bool systemScreenTimeout READ systemScreenTimeout WRITE setSystemScreenTimeout NOTIFY screenWakeChanged FINAL)
    Q_PROPERTY(int screenWakeSeconds READ screenWakeSeconds WRITE setScreenWakeSeconds NOTIFY screenWakeChanged FINAL)
    Q_PROPERTY(bool screenWakeInstructions READ screenWakeInstructions WRITE setScreenWakeInstructions NOTIFY screenWakeChanged FINAL)
    Q_PROPERTY(QStringList coordinateFormatIds READ coordinateFormatIds WRITE setCoordinateFormatIds NOTIFY coordinateFormatsChanged FINAL)
    Q_PROPERTY(QVariantList coordinateFormatChoices READ coordinateFormatChoices CONSTANT FINAL)

public:
    struct RoutingChoice {
        QString id;
        QVariant name;
        QString routingProfile;
    };

    explicit ApplicationProfiles(QSettings &settings);

    QVariantList profiles() const;
    QList<RoutingChoice> availableRoutingChoices() const;
    QVariantList profileIcons() const;
    QString active() const { return m_active; }
    quint64 activeGeneration() const { return m_activeGeneration; }
    Q_INVOKABLE QString activeToken() const { return QString::number(m_activeGeneration); }
    QString routingProfile() const;
    QString routingProfileFor(const QString &id) const;
    QString startup() const { return m_startup; }
    bool rememberLast() const { return m_rememberLast; }
    int myPlacesTab() const;
    void setActive(const QString &id);
    void setStartup(const QString &id);
    void setRememberLast(bool enabled);
    void setMyPlacesTab(int tab);
    QVariantMap dashboardOptions() const;
    Q_INVOKABLE bool setDashboardOptions(const QVariantMap &options);
    QString dashboardEntry() const;
    void setDashboardEntry(const QString &entry);
    Q_INVOKABLE bool setAvailable(const QString &id, bool enabled);
    Q_INVOKABLE QString importProfiles(const QUrl &file);
    Q_INVOKABLE QString importProfilesSkippingConflicts(const QUrl &file);
    void setPluginProfiles(const QString &owner, const QList<ProfileArchive::Profile> &profiles);
    Q_INVOKABLE QString exportProfile(const QUrl &file) const;
    Q_INVOKABLE QString createProfile(const QString &sourceId, const QString &name);
    Q_INVOKABLE bool renameProfile(const QString &id, const QString &name);
    Q_INVOKABLE bool updateProfileAppearance(const QString &id, const QString &icon, const QColor &color);
    Q_INVOKABLE bool removeProfile(const QString &id);
    QVariantList widgets() const;
    Q_INVOKABLE QVariantList widgetsForLayout(const QString &layout) const;
    Q_INVOKABLE bool moveWidgetInPanel(const QString &id, int offset, const QString &layout);
    Q_INVOKABLE bool setWidgetVisible(const QString &id, bool visible);
    Q_INVOKABLE bool moveVisibleWidgetInPanel(const QString &id, int offset, const QString &layout);
    Q_INVOKABLE void cycleMemoryWidgetMode();
    Q_INVOKABLE void cycleZoomWidgetMode();
    Q_INVOKABLE void cycleRecordingSlopeMode();
    Q_INVOKABLE void cycleRecordingMovingTimeMode();
    Q_INVOKABLE void cycleRecordingSpeedMode(const QString &id);
    Q_INVOKABLE bool setWidgetCoordinateFormat(const QString &id, const QString &format);
    Q_INVOKABLE bool setSolarWidgetTimeLeft(const QString &id, bool showTimeLeft);
    Q_INVOKABLE bool setSolarWidgetEvent(const QString &event);
    Q_INVOKABLE bool setMarkerWidgetOption(const QString &id, const QString &option, const QString &value);
    Q_INVOKABLE bool setAverageSpeedOptions(int seconds, bool skipStops);
    Q_INVOKABLE bool moveWidget(const QString &id, int offset);
    Q_INVOKABLE bool setWidgetPlacement(const QString &id, const QString &panel);
    Q_INVOKABLE void resetWidgets();
    bool quickActionsEnabled() const;
    void setQuickActionsEnabled(bool enabled);
    QStringList quickActions() const;
    bool showFavorites() const;
    void setShowFavorites(bool show);
    QVariantMap keyboardActions() const;
    Q_INVOKABLE bool setKeyboardAction(const QString &key, const QString &action);
    QString inputDeviceProfile() const;
    Q_INVOKABLE bool setInputDeviceProfile(const QString &profile);
    Q_INVOKABLE bool addQuickAction(const QString &id);
    Q_INVOKABLE bool removeQuickAction(const QString &id);
    Q_INVOKABLE bool moveQuickAction(const QString &id, int offset);
    Q_INVOKABLE bool moveQuickActionTo(const QString &id, int index);
    Q_INVOKABLE QStringList mapQuickActionChoices(const QString &id) const;
    Q_INVOKABLE void setMapQuickActionChoices(const QString &id, const QStringList &choices);
    Q_INVOKABLE QVariantMap savedQuickActionOptions(const QString &id) const;
    Q_INVOKABLE void setSavedQuickActionOptions(const QString &id, const QVariantMap &options);
    bool trackQuickActionAsk() const
    {
        return savedQuickActionOptions(QStringLiteral("tracks.showhide")).value(QStringLiteral("ask")).toBool();
    }
    QStringList trackQuickActionChoices() const
    {
        return mapQuickActionChoices(QStringLiteral("tracks.showhide"));
    }
    void relocateQuickActionTracks(const QMap<QString, QString> &paths);
    Q_INVOKABLE bool navigationQuickActionManual(const QString &id) const;
    Q_INVOKABLE void setNavigationQuickActionManual(const QString &id, bool manual);
    Q_INVOKABLE bool navigationQuickActionConfirmStop() const;
    Q_INVOKABLE void setNavigationQuickActionConfirmStop(bool confirm);
    Q_INVOKABLE QVariantMap gpxSimulationQuickAction() const;
    Q_INVOKABLE void setGpxSimulationQuickAction(const QVariantMap &options);
    Q_INVOKABLE bool mapQuickActionShowsDialog(const QString &id) const;
    Q_INVOKABLE void setMapQuickActionShowsDialog(const QString &id, bool show);
    Q_PROPERTY(int radiusRulerMode READ radiusRulerMode WRITE setRadiusRulerMode NOTIFY widgetsChanged FINAL)
    int radiusRulerMode() const;
    Q_INVOKABLE void setRadiusRulerMode(int mode);
    UnitFormatter::DistanceUnit distanceUnit() const;
    UnitFormatter::SpeedUnit speedUnit() const;
    UnitFormatter::AltitudeUnit altitudeUnit() const;
    UnitFormatter::AngleUnit angleUnit() const;
    Q_INVOKABLE int angleUnitForProfile(const QString &id) const;
    Q_INVOKABLE bool setAngleUnitForProfile(const QString &id, int unit);
    double accessibilitySpeechRate() const;
    bool systemScreenTimeout() const;
    void setSystemScreenTimeout(bool value);
    int screenWakeSeconds() const;
    void setScreenWakeSeconds(int value);
    bool screenWakeInstructions() const;
    void setScreenWakeInstructions(bool value);
    Q_INVOKABLE bool setAccessibilitySpeechRate(double rate);
    static double qtSpeechRate(double rate);
    void setDistanceUnit(UnitFormatter::DistanceUnit unit);
    void setSpeedUnit(UnitFormatter::SpeedUnit unit);
    void setAltitudeUnit(UnitFormatter::AltitudeUnit unit);
    void setAngleUnit(UnitFormatter::AngleUnit unit);
    QStringList coordinateFormatIds() const;
    QVariantList coordinateFormatChoices() const;
    void setCoordinateFormatIds(const QStringList &ids);
    Q_INVOKABLE QString formatCoordinates(const QString &id, const QPointF &location) const;
    Q_INVOKABLE QString coordinateFormatTitle(const QString &id) const;
    Q_INVOKABLE QVariantList searchProjectedFormats(const QString &query, const QStringList &excluded) const;

signals:
    void screenWakeChanged();
    void activeChanged();
    void startupChanged();
    void availabilityChanged();
    void myPlacesTabChanged();
    void dashboardOptionsChanged();
    void dashboardEntryChanged();
    void widgetsChanged();
    void quickActionsChanged();
    void showFavoritesChanged();
    void keyboardActionsChanged();
    void unitsChanged();
    void profileAngleUnitChanged(const QString &id);
    void coordinateFormatsChanged();
    void accessibilitySpeechRateChanged();

private:
    friend class PlaceBackup;
    friend class LocalBackupExport;
    friend class LocalBackupImport;
    ProfileArchive::Profile activeProfileForBackup() const;
    QString importProfileArchive(const QUrl &file, bool skipConflicts);
    bool addProfiles(const QList<ProfileArchive::Profile> &profiles, const QString &owner = {}, bool skipConflicts = false,
                     bool checkSave = false);
    QVariantMap customProfile(const QString &id) const;
    bool validProfileName(const QString &name, const QString &exceptId = {}) const;
    bool hasProfile(const QString &id) const;
    QString availableOrDefault(const QString &id) const;
    void removeAvailability(const QString &id);
    QString widgetKey(const QString &setting) const;
    QStringList widgetOrder() const;
    void saveQuickActions(const QStringList &actions);
    QString unitKey(const QString &setting) const;
    void setUnit(const QString &setting, int unit, int maximum);

    QSettings &m_settings;
    QStringList m_available;
    QVariantList m_custom;
    QString m_active;
    quint64 m_activeGeneration = 0;
    QString m_startup;
    bool m_rememberLast;
};
