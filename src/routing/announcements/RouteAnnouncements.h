#pragma once

#include <QString>
#include <optional>

class RouteAnnouncements
{
public:
    enum Prompt { None, Continue, Prepare, Approach, Now };

    void reset();
    Prompt update(qsizetype maneuver, double distance, double groundSpeed, const QString &profile,
                  bool keep, double arrivalFactor = 1.0);
    static Prompt repeat(double distance, double groundSpeed, const QString &profile, double arrivalFactor = 1.0);
    static bool includesFollowingTurn(Prompt prompt, double distance, double groundSpeed,
                                      const QString &profile, double arrivalFactor = 1.0);
    bool intermediateTurnArrival(qsizetype maneuver, double distance, const QString &profile, Prompt prompt, bool repeat = false);
    bool intermediateStraightArrival(qsizetype maneuver, Prompt prompt, bool repeat);
    static QString spokenStreet(const QString &ref, const QString &name, const QString &language);
    bool speedingWarningDue(qint64 timestamp);
    void clearPendingSpeedWarning();
    void resetSpeedWarning();
    bool recalculationDue(qint64 timestamp, bool againstMovement);
    void observeRouteFollowing(qint64 timestamp, bool following);
    void resetRecalculation();

private:
    qsizetype m_maneuver = -1;
    Prompt m_stage = None;
    bool m_longPreparePassed = false;
    double m_continueAt = 0;
    qsizetype m_intermediateArrivalManeuver = -1;
    std::optional<qint64> m_speedWarningStarted;
    std::optional<qint64> m_lastSpeedWarning;
    std::optional<qint64> m_firstSuppressedRecalculation;
    qint64 m_lastSuppressedRecalculation = 0;
    qint64 m_lastRecalculationPrompt = 0;
    qint64 m_recalculationPromptInterval = 0;
    std::optional<qint64> m_followingSince;
};
