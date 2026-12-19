#include <QDateTime>
#include <QLocale>
#include <QTimeZone>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTest>

#include <memory>
#include <ctime>

class ParkingCountdownPresenterTest : public QObject
{
    Q_OBJECT

private slots:
    void showsNoLimitForInvalidPickup();
    void roundsRemainingAndOverdueMinutesUp();
    void treatsThePickupInstantAsNotOverdue();
    void showsFallbackWhenNotParked();
    void includesFormattedPickupDate();
};

static std::unique_ptr<QObject> createPresenter(QQmlComponent &component, QVariantMap properties = {})
{
    const auto now = QDateTime(QDate(2027, 1, 15), QTime(8, 0), QTimeZone::UTC);
    properties.insert(QStringLiteral("pickup"), QVariant::fromValue(QDateTime{}));
    properties.insert(QStringLiteral("now"), now.toMSecsSinceEpoch());
    properties.insert(QStringLiteral("parked"), true);
    return std::unique_ptr<QObject>(component.createWithInitialProperties(properties));
}

void ParkingCountdownPresenterTest::showsNoLimitForInvalidPickup()
{
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(OSMLIN_SOURCE_DIR "/qml/places/ParkingCountdownPresenter.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> presenter = createPresenter(component);
    QVERIFY2(presenter != nullptr, qPrintable(component.errorString()));
    QVERIFY(presenter->setProperty("pickup", QVariant{}));
    QVERIFY(!presenter->property("hasPickupTime").toBool());
    QCOMPARE(presenter->property("countdownText").toString(), QStringLiteral("No time limit"));
}

void ParkingCountdownPresenterTest::roundsRemainingAndOverdueMinutesUp()
{
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(OSMLIN_SOURCE_DIR "/qml/places/ParkingCountdownPresenter.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> presenter = createPresenter(component);
    QVERIFY2(presenter != nullptr, qPrintable(component.errorString()));
    const auto now = QDateTime(QDate(2027, 1, 15), QTime(8, 0), QTimeZone::UTC);
    QVERIFY(presenter->setProperty("now", now.toMSecsSinceEpoch()));
    QVERIFY(presenter->setProperty("pickup", now.addSecs(1)));
    QVERIFY(presenter->property("countdownText").toString().endsWith(QStringLiteral("1 min left")));
    QVERIFY(presenter->setProperty("pickup", now.addSecs(-1)));
    QVERIFY(presenter->property("countdownText").toString().endsWith(QStringLiteral("1 min overdue")));
}

void ParkingCountdownPresenterTest::treatsThePickupInstantAsNotOverdue()
{
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(OSMLIN_SOURCE_DIR "/qml/places/ParkingCountdownPresenter.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> presenter = createPresenter(component);
    QVERIFY2(presenter != nullptr, qPrintable(component.errorString()));
    const auto now = QDateTime(QDate(2027, 1, 15), QTime(8, 0), QTimeZone::UTC);
    QVERIFY(presenter->setProperty("now", now.toMSecsSinceEpoch()));
    QVERIFY(presenter->setProperty("pickup", now));
    QVERIFY(presenter->property("countdownText").toString().endsWith(QStringLiteral("0 min left")));
}

void ParkingCountdownPresenterTest::showsFallbackWhenNotParked()
{
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(OSMLIN_SOURCE_DIR "/qml/places/ParkingCountdownPresenter.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    auto presenter = createPresenter(component);
    QVERIFY2(presenter != nullptr, qPrintable(component.errorString()));
    QVERIFY(presenter->setProperty("fallbackText", QStringLiteral("Favorite details")));
    QVERIFY(presenter->setProperty("parked", false));
    QCOMPARE(presenter->property("text").toString(), QStringLiteral("Favorite details"));
}

void ParkingCountdownPresenterTest::includesFormattedPickupDate()
{
    const QByteArray previousTimezone = qgetenv("TZ");
    const bool hadTimezone = qEnvironmentVariableIsSet("TZ");
    const QLocale previousLocale = QLocale();
    struct TimezoneRestore
    {
        QByteArray value;
        bool wasSet;
        QLocale locale;
        ~TimezoneRestore()
        {
            if (wasSet)
                qputenv("TZ", value);
            else
                qunsetenv("TZ");
            tzset();
            QLocale::setDefault(locale);
        }
    } restoreTimezone{previousTimezone, hadTimezone, previousLocale};
    qputenv("TZ", "UTC");
    tzset();
    const QLocale testLocale(QLocale::English, QLocale::UnitedStates);
    QLocale::setDefault(testLocale);

    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(OSMLIN_SOURCE_DIR "/qml/places/ParkingCountdownPresenter.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    auto presenter = createPresenter(component);
    QVERIFY2(presenter != nullptr, qPrintable(component.errorString()));
    const auto pickup = QDateTime(QDate(2027, 1, 15), QTime(8, 15), QTimeZone::UTC);
    QVERIFY(presenter->setProperty("pickup", pickup));
    const QString text = presenter->property("countdownText").toString();
    QQmlComponent referenceComponent(&engine);
    referenceComponent.setData(R"(
        import QtQuick
        QtObject {
            property var pickup: new Date(2027, 0, 15, 8, 15)
            property string formatted: Qt.formatDateTime(pickup, Locale.ShortFormat)
        }
    )", QUrl());
    QVERIFY2(referenceComponent.isReady(), qPrintable(referenceComponent.errorString()));
    std::unique_ptr<QObject> reference(referenceComponent.create());
    QVERIFY2(reference != nullptr, qPrintable(referenceComponent.errorString()));
    const QString formattedPickup = reference->property("formatted").toString();
    QVERIFY(!formattedPickup.isEmpty());
    const QString expectedText = QStringLiteral("Pick up by %1 · 15 min left").arg(formattedPickup);
    QCOMPARE(text, expectedText);

    const auto differentPickup = pickup.addDays(1).addSecs(60);
    QVERIFY(presenter->setProperty("pickup", differentPickup));
    const QString differentText = presenter->property("countdownText").toString();
    QVERIFY(reference->setProperty("pickup", QVariant::fromValue(differentPickup)));
    const QString differentFormattedPickup = reference->property("formatted").toString();
    QVERIFY(!differentFormattedPickup.isEmpty());
    QVERIFY(differentFormattedPickup != formattedPickup);
    const QString expectedDifferentText =
        QStringLiteral("Pick up by %1 · 1456 min left").arg(differentFormattedPickup);
    QCOMPARE(differentText, expectedDifferentText);
    QVERIFY(differentText != text);
}

QTEST_MAIN(ParkingCountdownPresenterTest)
#include "ParkingCountdownPresenterTest.moc"
