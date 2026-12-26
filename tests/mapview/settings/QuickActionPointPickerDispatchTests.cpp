#include "MapActionTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "settings/ApplicationProfiles.h"

#include <QQmlApplicationEngine>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapActionTest::quickActionPointPickerDispatchContract()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                           {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *picker = window->findChild<QObject *>(QStringLiteral("quickActionPointPicker"));
    QVERIFY(picker);

    const auto dispatch = [picker](const QString &canonical, const QString &original) {
        QVariant accepted;
        const bool invoked = QMetaObject::invokeMethod(
            picker, "dispatchQuickAction", Q_RETURN_ARG(QVariant, accepted),
            Q_ARG(QVariant, canonical), Q_ARG(QVariant, original), Q_ARG(QVariant, true));
        return qMakePair(invoked, accepted.toBool());
    };

    QCOMPARE(dispatch(QStringLiteral("nav.intermediate.add"),
                      QStringLiteral("navAddFirstIntermediate")), qMakePair(true, true));
    QCOMPARE(window->property("navigationPointAction").toString(),
             QStringLiteral("navAddFirstIntermediate"));
    QCOMPARE(picker->property("action").toString(), QStringLiteral("navAddFirstIntermediate"));
    QVERIFY(window->setProperty("navigationPointAction", QStringLiteral("navReplaceDestination")));
    QCOMPARE(picker->property("action").toString(), QStringLiteral("navReplaceDestination"));
    QVERIFY(window->setProperty("navigationPointAction", QString()));

    QCOMPARE(dispatch(QStringLiteral("nav.unknown"), QStringLiteral("navUnknown")),
             qMakePair(true, false));
    QCOMPARE(picker->property("action").toString(), QString());
    for (const auto &id : {QStringLiteral("add.favorite"), QStringLiteral("add.marker"),
                           QStringLiteral("gpx.add")})
        QCOMPARE(dispatch(id, id), qMakePair(true, false));
    QCOMPARE(dispatch(QStringLiteral("add.favorite"), QStringLiteral("add.marker")),
             qMakePair(true, false));

    const QVariant availableService = QVariant::fromValue(static_cast<QObject *>(&profiles));
    for (const auto &service : {QStringLiteral("favorites"), QStringLiteral("markers"),
                                QStringLiteral("tracks")}) {
        QVERIFY(picker->setProperty(service.toLatin1(), availableService));
        const auto id = service == QStringLiteral("favorites") ? QStringLiteral("add.favorite")
                       : service == QStringLiteral("markers") ? QStringLiteral("add.marker")
                                                              : QStringLiteral("gpx.add");
        QCOMPARE(dispatch(id, id), qMakePair(true, true));
        QCOMPARE(picker->property("action").toString(), id);
        QVERIFY(picker->setProperty(service.toLatin1(), QVariant()));
    }
}
