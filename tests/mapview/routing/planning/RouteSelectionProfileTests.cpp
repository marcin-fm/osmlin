#include "RoutePlannerPublicationTest.h"
#include "mapview/TestSupport.h"
#include "routing/RouteProvider.h"
#include "routing/RoutePlanner.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void RoutePlannerPublicationTest::routePlannerSelectionPublicationProfileAndSettingsChanges()
{
    const QPointF start(0, 0), first(1, 0), second(2, 0), destination(3, 0);
    RoutePlanner profileChanged;
    profileChanged.setProfile(RouteProvider::aircraftProfile);
    QList<QPointF> profilePublished;
    bool changedProfile = false;
    connect(&profileChanged, &RoutePlanner::navigationTargetSelected, &profileChanged,
            [&](const QPointF &point, const QString &, bool) {
        profilePublished.append(point);
        if (!changedProfile) {
            changedProfile = true;
            profileChanged.setProfile(QStringLiteral("car"));
        }
    });
    QVERIFY(profileChanged.beginThrough({start, first, second, destination}));
    QCOMPARE(profilePublished, (QList<QPointF>{destination, first, second}));
    QCOMPARE(profileChanged.profile(), QStringLiteral("car"));
    QCOMPARE(profileChanged.stops(), (QList<QPointF>{first, second}));
}

void RoutePlannerPublicationTest::settingsReplacedDuringSelection()
{
    const QPointF start(0, 0), first(1, 0), second(2, 0), destination(3, 0);
    QTemporaryDir settingsDirectory;
    QVERIFY(settingsDirectory.isValid());
    QSettings firstSettings(settingsDirectory.filePath(QStringLiteral("first.ini")), QSettings::IniFormat);
    QSettings secondSettings(settingsDirectory.filePath(QStringLiteral("second.ini")), QSettings::IniFormat);
    RoutePlanner settingsReplaced;
    settingsReplaced.setProfile(RouteProvider::aircraftProfile);
    settingsReplaced.setSettings(firstSettings);
    QList<QPointF> settingsPublished;
    bool replacedSettings = false;
    connect(&settingsReplaced, &RoutePlanner::navigationTargetSelected, &settingsReplaced,
            [&](const QPointF &point, const QString &, bool) {
        settingsPublished.append(point);
        if (!replacedSettings) {
            replacedSettings = true;
            settingsReplaced.setSettings(secondSettings);
        }
    });
    QVERIFY(settingsReplaced.beginThrough({start, first, second, destination}));
    QCOMPARE(settingsPublished, (QList<QPointF>{destination, first, second}));
    QCOMPARE(settingsReplaced.stops(), (QList<QPointF>{first, second}));

    const auto map = testMap();
    const QPointF mappedStart(24.159547, 56.92607);
    const QPointF mappedEnd(24.169659, 56.923128);
    const QGeoPositionInfo mappedFix(
        QGeoCoordinate(mappedStart.y(), mappedStart.x()), QDateTime::currentDateTimeUtc());
    RoutePlanner beginToSettings;
    beginToSettings.setMaps({map});
    beginToSettings.setProfile(QStringLiteral("car"));
    beginToSettings.setSettings(firstSettings);
    bool replacedBeginToSettings = false;
    connect(&beginToSettings, &RoutePlanner::navigationTargetSelected, &beginToSettings,
            [&](const QPointF &, const QString &, bool) {
        if (!replacedBeginToSettings) {
            replacedBeginToSettings = true;
            beginToSettings.setSettings(secondSettings);
        }
    });
    beginToSettings.beginTo(mappedEnd, mappedFix);
    QVERIFY(replacedBeginToSettings);
    QCOMPARE(beginToSettings.state(), RoutePlanner::Calculating);
    QTRY_COMPARE(beginToSettings.state(), RoutePlanner::Ready);
    QVERIFY(QGeoCoordinate(beginToSettings.points().first().y(), beginToSettings.points().first().x())
                .distanceTo(QGeoCoordinate(mappedStart.y(), mappedStart.x())) < 1);
    QVERIFY(QGeoCoordinate(beginToSettings.points().last().y(), beginToSettings.points().last().x())
                .distanceTo(QGeoCoordinate(mappedEnd.y(), mappedEnd.x())) < 1);
}

void RoutePlannerPublicationTest::beginToConfirmsProfile()
{
    const auto map = testMap();
    const QPointF mappedStart(24.159547, 56.92607);
    const QPointF mappedEnd(24.169659, 56.923128);
    const QGeoPositionInfo mappedFix(
        QGeoCoordinate(mappedStart.y(), mappedStart.x()), QDateTime::currentDateTimeUtc());
    RoutePlanner beginToProfile;
    beginToProfile.setMaps({map});
    beginToProfile.setProfile(QStringLiteral("car"));
    QList<QPointF> beginToPublished;
    bool changedBeginToProfile = false;
    connect(&beginToProfile, &RoutePlanner::navigationTargetSelected, &beginToProfile,
            [&](const QPointF &point, const QString &, bool) {
        beginToPublished.append(point);
        if (!changedBeginToProfile) {
            changedBeginToProfile = true;
            beginToProfile.setProfile(QStringLiteral("car"));
        }
    });
    beginToProfile.beginTo(mappedEnd, mappedFix);
    QCOMPARE(beginToProfile.state(), RoutePlanner::Calculating);
    QCOMPARE(beginToPublished, (QList<QPointF>{mappedEnd}));
    QTRY_COMPARE(beginToProfile.state(), RoutePlanner::Ready);
    QVERIFY(QGeoCoordinate(beginToProfile.points().first().y(), beginToProfile.points().first().x())
                .distanceTo(QGeoCoordinate(mappedStart.y(), mappedStart.x())) < 1);
    QVERIFY(QGeoCoordinate(beginToProfile.points().last().y(), beginToProfile.points().last().x())
                .distanceTo(QGeoCoordinate(mappedEnd.y(), mappedEnd.x())) < 1);
}

void RoutePlannerPublicationTest::choiceConfirmsProfile()
{
    const auto map = testMap();
    const QPointF mappedStart(24.159547, 56.92607);
    const QPointF mappedEnd(24.169659, 56.923128);
    RoutePlanner chosen;
    chosen.setMaps({map});
    chosen.setProfile(QStringLiteral("car"));
    chosen.beginFrom(mappedStart);
    bool confirmedChoiceProfile = false;
    connect(&chosen, &RoutePlanner::navigationTargetSelected, &chosen,
            [&](const QPointF &, const QString &, bool) {
        if (!confirmedChoiceProfile) {
            confirmedChoiceProfile = true;
            chosen.setProfile(QStringLiteral("car"));
        }
    });
    QSignalSpy chosenNext(&chosen, &RoutePlanner::nextTargetChanged);
    chosen.choosePoint(mappedEnd);
    QVERIFY(confirmedChoiceProfile);
    QCOMPARE(chosenNext.size(), 2);
    QCOMPARE(chosen.state(), RoutePlanner::Calculating);
    QTRY_COMPARE(chosen.state(), RoutePlanner::Ready);
    QVERIFY(QGeoCoordinate(chosen.points().first().y(), chosen.points().first().x())
                .distanceTo(QGeoCoordinate(mappedStart.y(), mappedStart.x())) < 1);
    QVERIFY(QGeoCoordinate(chosen.points().last().y(), chosen.points().last().x())
                .distanceTo(QGeoCoordinate(mappedEnd.y(), mappedEnd.x())) < 1);
}

void RoutePlannerPublicationTest::rejectsQuickActionDuringChoice()
{
    const auto map = testMap();
    const QPointF mappedStart(24.159547, 56.92607);
    const QPointF mappedEnd(24.169659, 56.923128);
    RoutePlanner rejectedQuickAction;
    rejectedQuickAction.setMaps({map});
    rejectedQuickAction.setProfile(QStringLiteral("car"));
    rejectedQuickAction.beginFrom(mappedStart);
    QSignalSpy rejectedNext(&rejectedQuickAction, &RoutePlanner::nextTargetChanged);
    bool quickActionRejected = false;
    connect(&rejectedQuickAction, &RoutePlanner::navigationTargetSelected, &rejectedQuickAction,
            [&](const QPointF &point, const QString &, bool) {
        if (point == mappedEnd && !quickActionRejected) {
            quickActionRejected = !rejectedQuickAction.quickActionPoint(mappedEnd, 3);
        }
    });
    rejectedQuickAction.choosePoint(mappedEnd);
    QVERIFY(quickActionRejected);
    QCOMPARE(rejectedNext.size(), 2);
    QCOMPARE(rejectedQuickAction.state(), RoutePlanner::Calculating);
    QTRY_COMPARE(rejectedQuickAction.state(), RoutePlanner::Ready);
    QVERIFY(QGeoCoordinate(rejectedQuickAction.points().first().y(), rejectedQuickAction.points().first().x())
                .distanceTo(QGeoCoordinate(mappedStart.y(), mappedStart.x())) < 1);
    QVERIFY(QGeoCoordinate(rejectedQuickAction.points().last().y(), rejectedQuickAction.points().last().x())
                .distanceTo(QGeoCoordinate(mappedEnd.y(), mappedEnd.x())) < 1);
}

void RoutePlannerPublicationTest::nestedChoiceDuringQuickAction()
{
    const auto map = testMap();
    const QPointF mappedStart(24.159547, 56.92607);
    const QPointF mappedEnd(24.169659, 56.923128);
    RoutePlanner nestedChoice;
    nestedChoice.setMaps({map});
    nestedChoice.setProfile(QStringLiteral("car"));
    nestedChoice.beginFrom(mappedStart);
    QStringList nestedChoiceOrder;
    bool nestedChoiceMade = false;
    connect(&nestedChoice, &RoutePlanner::navigationTargetSelected, &nestedChoice,
            [&](const QPointF &point, const QString &, bool) {
        nestedChoiceOrder.append(QStringLiteral("selected"));
        if (point == mappedEnd && !nestedChoiceMade) {
            nestedChoiceMade = true;
            nestedChoice.choosePoint(mappedEnd);
        }
    });
    connect(&nestedChoice, &RoutePlanner::nextTargetChanged, &nestedChoice,
            [&] { nestedChoiceOrder.append(QStringLiteral("target")); });
    connect(&nestedChoice, &RoutePlanner::stateChanged, &nestedChoice, [&] {
        if (nestedChoice.state() == RoutePlanner::Calculating)
            nestedChoiceOrder.append(QStringLiteral("calculating"));
    });
    QVERIFY(nestedChoice.quickActionPoint(mappedEnd, 1));
    QVERIFY(nestedChoiceMade);
    QCOMPARE(nestedChoiceOrder,
             (QStringList{QStringLiteral("selected"), QStringLiteral("selected"),
                          QStringLiteral("target"), QStringLiteral("calculating"),
                          QStringLiteral("target")}));
    QTRY_COMPARE(nestedChoice.state(), RoutePlanner::Ready);
    QVERIFY(QGeoCoordinate(nestedChoice.points().first().y(), nestedChoice.points().first().x())
                .distanceTo(QGeoCoordinate(mappedStart.y(), mappedStart.x())) < 1);
    QVERIFY(QGeoCoordinate(nestedChoice.points().last().y(), nestedChoice.points().last().x())
                .distanceTo(QGeoCoordinate(mappedEnd.y(), mappedEnd.x())) < 1);
}

void RoutePlannerPublicationTest::quickActionConfirmsProfile()
{
    const auto map = testMap();
    const QPointF mappedStart(24.159547, 56.92607);
    const QPointF mappedEnd(24.169659, 56.923128);
    RoutePlanner quickAction;
    quickAction.setMaps({map});
    quickAction.setProfile(QStringLiteral("car"));
    QVERIFY(quickAction.quickActionPoint(mappedStart, 0));
    bool confirmedQuickActionProfile = false;
    connect(&quickAction, &RoutePlanner::navigationTargetSelected, &quickAction,
            [&](const QPointF &, const QString &, bool) {
        if (!confirmedQuickActionProfile) {
            confirmedQuickActionProfile = true;
            quickAction.setProfile(QStringLiteral("car"));
        }
    });
    QSignalSpy quickActionNext(&quickAction, &RoutePlanner::nextTargetChanged);
    QVERIFY(quickAction.quickActionPoint(mappedEnd, 1));
    QVERIFY(confirmedQuickActionProfile);
    QCOMPARE(quickActionNext.size(), 3);
    QCOMPARE(quickAction.state(), RoutePlanner::Calculating);
    QTRY_COMPARE(quickAction.state(), RoutePlanner::Ready);
    QVERIFY(QGeoCoordinate(quickAction.points().first().y(), quickAction.points().first().x())
                .distanceTo(QGeoCoordinate(mappedStart.y(), mappedStart.x())) < 1);
    QVERIFY(QGeoCoordinate(quickAction.points().last().y(), quickAction.points().last().x())
                .distanceTo(QGeoCoordinate(mappedEnd.y(), mappedEnd.x())) < 1);
}

void RoutePlannerPublicationTest::stopInsertionConfirmsProfile()
{
    const auto map = testMap();
    const QPointF mappedStart(24.159547, 56.92607);
    const QPointF mappedEnd(24.169659, 56.923128);
    const QGeoPositionInfo mappedFix(
        QGeoCoordinate(mappedStart.y(), mappedStart.x()), QDateTime::currentDateTimeUtc());
    const auto route = RouteProvider::calculate({map}, mappedStart, mappedEnd, QStringLiteral("car"));
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));

    RoutePlanner inserted;
    inserted.setMaps({map});
    inserted.setProfile(QStringLiteral("car"));
    inserted.beginTo(mappedEnd, mappedFix);
    QVERIFY(inserted.hasDestination());
    QTRY_COMPARE(inserted.state(), RoutePlanner::Ready);
    const auto insertedStop = route.points.at(route.points.size() / 2);
    bool confirmedInsertProfile = false;
    QSignalSpy insertedStopsChanged(&inserted, &RoutePlanner::stopsChanged);
    QSignalSpy insertedNext(&inserted, &RoutePlanner::nextTargetChanged);
    connect(&inserted, &RoutePlanner::navigationTargetSelected, &inserted,
            [&](const QPointF &, const QString &, bool) {
        if (!confirmedInsertProfile) {
            confirmedInsertProfile = true;
            inserted.setProfile(QStringLiteral("car"));
        }
    });
    QVERIFY(inserted.insertStop(insertedStop, 1));
    QVERIFY(confirmedInsertProfile);
    QCOMPARE(insertedStopsChanged.size(), 1);
    QCOMPARE(insertedNext.size(), 3);
    QCOMPARE(inserted.state(), RoutePlanner::Calculating);
    QTRY_COMPARE(inserted.state(), RoutePlanner::Ready);
    QVERIFY(inserted.stops().contains(insertedStop));
    QVERIFY(QGeoCoordinate(inserted.points().first().y(), inserted.points().first().x())
                .distanceTo(QGeoCoordinate(mappedStart.y(), mappedStart.x())) < 1);
    QVERIFY(QGeoCoordinate(inserted.points().last().y(), inserted.points().last().x())
                .distanceTo(QGeoCoordinate(mappedEnd.y(), mappedEnd.x())) < 1);

    RoutePlanner edited;
    edited.setMaps({map});
    edited.setProfile(QStringLiteral("car"));
    edited.beginTo(mappedEnd, mappedFix);
    QVERIFY(edited.hasDestination());
    QTRY_COMPARE(edited.state(), RoutePlanner::Ready);
    edited.beginStopEdit();
    QVERIFY(edited.insertStop(insertedStop, 1));
    bool confirmedEditProfile = false;
    connect(&edited, &RoutePlanner::navigationTargetSelected, &edited,
            [&](const QPointF &, const QString &, bool) {
        if (!confirmedEditProfile) {
            confirmedEditProfile = true;
            edited.setProfile(QStringLiteral("car"));
        }
    });
    QVERIFY(edited.applyStopEdit());
    QVERIFY(confirmedEditProfile);
    QCOMPARE(edited.state(), RoutePlanner::Calculating);
    QTRY_COMPARE(edited.state(), RoutePlanner::Ready);
    QVERIFY(edited.stops().contains(insertedStop));
    QVERIFY(QGeoCoordinate(edited.points().first().y(), edited.points().first().x())
                .distanceTo(QGeoCoordinate(mappedStart.y(), mappedStart.x())) < 1);
    QVERIFY(QGeoCoordinate(edited.points().last().y(), edited.points().last().x())
                .distanceTo(QGeoCoordinate(mappedEnd.y(), mappedEnd.x())) < 1);
}
