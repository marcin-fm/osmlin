#include "MapViewTest.h"

#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "map/MapView.h"
#include "imagery/StreetImageryLayer.h"
#include "mapview/imagery/StreetImageryTileServer.h"
#include "imagery/PanoramaxTile.h"
#include "mapview/TestSupport.h"

#include <proto/vector_tile.pb.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>
#include <ctime>
#include <limits>

using namespace MapViewTestSupport;

namespace {

using OsmAnd::VectorTile::Tile_Feature;
using OsmAnd::VectorTile::Tile_Layer;

void addProperty(Tile_Layer *layer, Tile_Feature *feature, const char *name, const char *text)
{
    feature->add_tags(layer->keys_size());
    feature->add_tags(layer->values_size());
    layer->add_keys(name);
    layer->add_values()->set_string_value(text);
}

QByteArray sampleTile(const char *timestamp = "2024-07-18 07:48:24.248987+02",
                      const char *sequenceDate = "2024-07-18", const char *sequenceTimestamp = nullptr,
                      const char *sequenceType = nullptr, bool omitPictureDate = false)
{
    OsmAnd::VectorTile::Tile tile;
    auto *pictures = tile.add_layers();
    pictures->set_name("pictures");
    pictures->set_version(2);
    pictures->set_extent(1024);
    auto *image = pictures->add_features();
    image->set_type(OsmAnd::VectorTile::Tile_GeomType_POINT);
    image->add_geometry(9);
    image->add_geometry(1024);
    image->add_geometry(1024);
    addProperty(pictures, image, "id", "sample-image");
    if (!omitPictureDate)
        addProperty(pictures, image, timestamp ? "ts" : "date", timestamp ? timestamp : "2024-07-18");
    addProperty(pictures, image, "type", "equirectangular");
    addProperty(pictures, image, "first_sequence", "sample-sequence");
    addProperty(pictures, image, "account_id", "sample-account");
    image->add_tags(pictures->keys_size());
    image->add_tags(pictures->values_size());
    pictures->add_keys("heading");
    pictures->add_values()->set_float_value(45);

    auto *truncated = pictures->add_features();
    truncated->set_type(OsmAnd::VectorTile::Tile_GeomType_POINT);
    truncated->add_geometry(9);
    truncated->add_geometry(2);
    addProperty(pictures, truncated, "id", "truncated");

    auto *sequences = tile.add_layers();
    sequences->set_name("sequences");
    sequences->set_version(2);
    sequences->set_extent(1024);
    auto *line = sequences->add_features();
    line->set_type(OsmAnd::VectorTile::Tile_GeomType_LINESTRING);
    for (const int word : {9, 0, 0, 18, 1024, 1024, 511, 0, 9, 1024, 0, 10, 0, 511})
        line->add_geometry(word);
    addProperty(sequences, line, "date", sequenceDate);
    if (sequenceTimestamp)
        addProperty(sequences, line, "ts", sequenceTimestamp);
    addProperty(sequences, line, "account_id", "sample-account");
    if (sequenceType)
        addProperty(sequences, line, "type", sequenceType);
    return QByteArray::fromStdString(tile.SerializeAsString());
}

}

void MapViewTest::opensPanoramaxPictureWithTouch()
{
    StreetImageryTileServer server(sampleTile());
    server.selectedPath = "/api/map/2/17/74332/40204.mvt";
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto decoded = Panoramax::decodeTile(sampleTile(), 17, 74332, 40204);
    QVERIFY(decoded && decoded->pictures.size() == 1);
    const auto coordinate = decoded->pictures.first().coordinate;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    StreetImageryLayer layer(settings, &profiles, server.endpoint());
    layer.setContributorEndpoint(server.endpoint().resolved(QUrl(QStringLiteral("/api/users/search"))));
    server.usersBody = R"({"features":[{"id":"wrong","name":"Alice2","label":"Alice2@elsewhere"},{"id":"sample-account","name":"Alice","label":"Alice@federated.example"}]})";
    layer.setSequenceEndpoint(server.endpoint().resolved(QUrl(QStringLiteral("/api/"))));
    server.sequenceBody = R"({"features":[
      {"id":"sample-image","collection":"sample-sequence","geometry":{"coordinates":[2,48]},
       "properties":{"datetime":"2024-07-18T05:48:24Z","pers:interior_orientation":{"field_of_view":360}},
       "providers":[{"id":"sample-account","roles":["producer"]}]},
      {"id":"outside-viewport","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z","pers:interior_orientation":{"field_of_view":360}},
       "providers":[{"id":"sample-account","roles":["producer"]}]}],"links":[]})";
    QVERIFY(layer.setFilters(QDate(2024, 7, 18), QDate(2024, 7, 18), true));
    QVERIFY(layer.setContributor(QStringLiteral("sample-account")));
    StreetImageryLayer restored(settings, &profiles, server.endpoint());
    QCOMPARE(restored.from(), QDate(2024, 7, 18));
    QCOMPARE(restored.through(), QDate(2024, 7, 18));
    QVERIFY(restored.panoramaOnly());
    QCOMPARE(restored.contributor(), QStringLiteral("sample-account"));
    layer.lookupContributor(QStringLiteral("aLiCe"));
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("sample-account"));
    QCOMPARE(layer.contributorLookupLabel(), QStringLiteral("Alice@federated.example"));
    QVERIFY(server.requests.contains("/api/users/search?q=aLiCe"));
    layer.lookupContributor(QStringLiteral("A&B=1+# Café"));
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("wrong"));
    const QUrl encodedLookup = QUrl::fromEncoded(server.requests.last());
    const auto lookupItems = QUrlQuery(encodedLookup).queryItems(QUrl::FullyDecoded);
    QCOMPARE(lookupItems.size(), 1);
    QCOMPARE(lookupItems.first().first, QStringLiteral("q"));
    QCOMPARE(lookupItems.first().second, QStringLiteral("A&B=1+# Café"));
    layer.lookupContributor(QStringLiteral("Alice@federated.example"));
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("sample-account"));
    layer.lookupContributor(QStringLiteral("unknown"));
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("wrong"));
    server.usersBody = R"({"features":[{"id":"","name":"Alice"},{"id":"valid","name":"Alice2"},{"id":"sample-account","name":"Alice","label":"Alice@federated.example"}]})";
    layer.lookupContributor(QStringLiteral("Alice"));
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("sample-account"));
    server.usersBody = R"({"features":[{"id":"","name":"Invalid"},{"id":"  ","name":"Invalid"},{"id":"missing-label","name":"  "},{"id":"valid","name":"Valid"}]})";
    layer.lookupContributor(QStringLiteral("unknown"));
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("valid"));
    server.usersBody = R"({"features":[{"id":"alice","name":"Alice","label":"   "}]})";
    layer.lookupContributor(QStringLiteral("Alice"));
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("alice"));
    QCOMPARE(layer.contributorLookupLabel(), QStringLiteral("Alice"));
    server.usersBody = R"({"features":[{"id":"invalid","name":"  ","label":"   "}]})";
    layer.lookupContributor(QStringLiteral("invalid"));
    QTRY_VERIFY(!layer.contributorLookupError().isEmpty());
    QCOMPARE(layer.contributor(), QStringLiteral("sample-account"));
    server.usersBody = QJsonDocument(QJsonObject{{QStringLiteral("features"), QJsonArray{
        QJsonObject{{QStringLiteral("id"), QString(129, u'x')}, {QStringLiteral("name"), QStringLiteral("Alice")}},
        QJsonObject{{QStringLiteral("id"), QStringLiteral("long-label")}, {QStringLiteral("label"), QString(257, u'x')}},
        QJsonObject{{QStringLiteral("id"), QStringLiteral("valid")}, {QStringLiteral("name"), QStringLiteral("Alice")}}
    }}}).toJson();
    layer.lookupContributor(QStringLiteral("Alice"));
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("valid"));
    QCOMPARE(layer.contributorLookupLabel(), QStringLiteral("Alice"));
    server.usersBody = R"({"features":[{"id":"","name":"Invalid"},{"id":"missing-label"}]})";
    layer.lookupContributor(QStringLiteral("invalid"));
    QTRY_VERIFY(!layer.contributorLookupError().isEmpty());
    QCOMPARE(layer.contributor(), QStringLiteral("sample-account"));
    server.usersBody = R"({"features":[]})";
    layer.lookupContributor(QStringLiteral("nobody"));
    QTRY_VERIFY(!layer.contributorLookupError().isEmpty());
    QCOMPARE(layer.contributor(), QStringLiteral("sample-account"));
    server.usersBody = R"({"features":[{"id":"","name":"Alice"},{"id":"wrong","name":"Alice2","label":"Alice2@elsewhere"},{"id":"sample-account","name":"Alice","label":"Alice@federated.example"}]})";
    layer.lookupContributor(QStringLiteral("Alice"));
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("sample-account"));
    QVERIFY(layer.setContributorWithLabel(layer.contributorLookupId(), layer.contributorLookupLabel()));
    StreetImageryLayer namedRestored(settings, &profiles, server.endpoint());
    QCOMPARE(namedRestored.contributor(), QStringLiteral("sample-account"));
    QCOMPARE(namedRestored.contributorLabel(), QStringLiteral("Alice@federated.example"));
    server.usersStatus = "206 Partial Content";
    server.usersBody = R"({"features":[{"id":"other","name":"Other"}]})";
    layer.lookupContributor(QStringLiteral("other"));
    QTRY_VERIFY(!layer.contributorLookupError().isEmpty());
    QVERIFY(layer.contributorLookupId().isEmpty());
    QCOMPARE(layer.contributor(), QStringLiteral("sample-account"));
    server.usersStatus = "200 OK";
    layer.lookupContributor(QStringLiteral("other"));
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("other"));
    server.usersBody = QByteArray("invalid");
    layer.lookupContributor(QStringLiteral("bad"));
    QTRY_VERIFY(!layer.contributorLookupError().isEmpty());
    QCOMPARE(layer.contributor(), QStringLiteral("sample-account"));
    QCOMPARE(layer.from(), QDate(2024, 7, 18));
    server.usersBody = QByteArray(1024 * 1024, ' ') + R"({"features":[{"id":"other","name":"Other"}]})";
    layer.lookupContributor(QStringLiteral("other"));
    QTRY_VERIFY(!layer.contributorLookupError().isEmpty());
    const auto requestsBeforeLongQuery = server.requests.size();
    layer.lookupContributor(QString(129, u'x'));
    QVERIFY(layer.contributorLookupError().contains(QStringLiteral("128")));
    QCOMPARE(server.requests.size(), requestsBeforeLongQuery);
    QCOMPARE(layer.contributor(), QStringLiteral("sample-account"));
    server.usersBody = R"({"features":[{"id":"","name":"Alice"},{"id":"wrong","name":"Alice2","label":"Alice2@elsewhere"},{"id":"sample-account","name":"Alice","label":"Alice@federated.example"}]})";
    server.requests.clear();
    QVERIFY(!layer.setFilters(QDate(2024, 7, 19), QDate(2024, 7, 18), false));
    QVERIFY(!layer.setContributor(QString(129, QLatin1Char('a'))));
    QVERIFY(layer.setFilters({}, {}, false));
    QVERIFY(layer.setContributor({}));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("panoramax"), QVariant::fromValue(&layer)},
    });
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))},
                     {coordinate.longitude(), coordinate.latitude()}, 17);
    QTRY_VERIFY(map->mapAvailable());
    QVERIFY(!layer.enabled());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.panoramax"), true));
    QTRY_VERIFY(layer.enabled());
    QVERIFY(server.requests.isEmpty());

    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("mapConfigurationList"));
    auto *list = item("mapConfigurationList");
    const auto entries = list->property("model").toList();
    int index = 0;
    while (index < entries.size()
        && !entries.at(index).toMap().value(QStringLiteral("panoramax")).toBool())
        ++index;
    QVERIFY(index < entries.size());
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex",
        Q_ARG(int, index), Q_ARG(int, 2))); // ListView.Center
    window->grabWindow();
    QTRY_VERIFY(item("showPanoramax"));
    auto *touch = QTest::createTouchDevice();
    QTRY_VERIFY(item("panoramaxSettings"));
    const QPoint settingsPoint = sceneCenter(item("panoramaxSettings"));
    QTest::touchEvent(window, touch).press(0, settingsPoint, window);
    QTest::touchEvent(window, touch).release(0, settingsPoint, window);
    auto *settingsDialog = window->findChild<QObject *>(QStringLiteral("panoramaxSettingsDialog"));
    QTRY_VERIFY(settingsDialog && settingsDialog->property("opened").toBool());
    QTRY_VERIFY(item("panoramaxContributor"));
    auto touchItem = [&](const char *name) {
        auto *control = item(name);
        QVERIFY(control && control->isVisible());
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    touchItem("panoramaxContributor");
    for (auto key : {Qt::Key_A, Qt::Key_L, Qt::Key_I, Qt::Key_C, Qt::Key_E})
        QTest::keyClick(window, key);
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("sample-account"));
    QCOMPARE(layer.contributor(), QString());
    QTest::keyClick(window, Qt::Key_2);
    QTRY_VERIFY(layer.contributorLookupId().isEmpty());
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("wrong"));
    QTest::keyClick(window, Qt::Key_Backspace);
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("sample-account"));
    touchItem("selectPanoramaxContributor");
    item("panoramaxFrom")->setProperty("text", QStringLiteral("2024-07-18"));
    touchItem("pickPanoramaxFrom");
    QTRY_VERIFY(item("imageryMonthGrid") && item("imageryMonthGrid")->isVisible());
    QCOMPARE(item("imagerySelectedDate")->property("text").toString(), QStringLiteral("2024-07-18"));
    touchItem("imageryNextMonth");
    touchItem("imageryDateCancel");
    QCOMPARE(item("panoramaxFrom")->property("text").toString(), QStringLiteral("2024-07-18"));
    touchItem("pickPanoramaxFrom");
    QTRY_VERIFY(item("imageryDay-2024-07-17"));
    touchItem("imageryDay-2024-07-17");
    QTRY_COMPARE(item("imagerySelectedDate")->property("text").toString(), QStringLiteral("2024-07-17"));
    saveScreenshot(window, QStringLiteral("phone-panoramax-date-picker.png"));
    touchItem("imageryDateAccept");
    saveScreenshot(window, QStringLiteral("phone-panoramax-contributor.png"));
    touchItem("applyPanoramaxFilters");
    QTRY_COMPARE(layer.contributor(), QStringLiteral("sample-account"));
    QCOMPARE(layer.from(), QDate(2024, 7, 17));
    QCOMPARE(layer.contributorLabel(), QStringLiteral("Alice@federated.example"));
    QVERIFY(QMetaObject::invokeMethod(settingsDialog, "open"));
    QTRY_VERIFY(settingsDialog->property("opened").toBool());
    server.usersBody = QByteArray("not json");
    item("panoramaxContributor")->setProperty("text", QStringLiteral("offline"));
    touchItem("lookupPanoramaxContributor");
    QTRY_VERIFY(!layer.contributorLookupError().isEmpty());
    touchItem("applyPanoramaxFilters");
    QTRY_VERIFY(item("panoramaxContributorUnresolved")->isVisible());
    QVERIFY(settingsDialog->property("opened").toBool());
    QCOMPARE(layer.contributor(), QStringLiteral("sample-account"));
    QCOMPARE(layer.contributorLabel(), QStringLiteral("Alice@federated.example"));
    QCOMPARE(layer.from(), QDate(2024, 7, 17));
    server.usersBody = R"({"features":[{"id":"sample-account","name":"Alice","label":"Alice@federated.example"}]})";
    item("panoramaxContributor")->setProperty("text", QStringLiteral("Alice"));
    touchItem("lookupPanoramaxContributor");
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("sample-account"));
    touchItem("selectPanoramaxContributor");
    touchItem("applyPanoramaxFilters");
    QTRY_VERIFY(!settingsDialog->property("opened").toBool());
    QCOMPARE(layer.contributor(), QStringLiteral("sample-account"));
    QVERIFY(QMetaObject::invokeMethod(settingsDialog, "open"));
    QTRY_VERIFY(settingsDialog->property("opened").toBool());
    const QString longLabel(200, u'L');
    item("panoramaxContributor")->setProperty("text", QString(129, u'x'));
    const auto requestsBeforeLongName = server.requests.size();
    touchItem("lookupPanoramaxContributor");
    QTRY_VERIFY(layer.contributorLookupError().contains(QStringLiteral("128")));
    QCOMPARE(server.requests.size(), requestsBeforeLongName);
    touchItem("applyPanoramaxFilters");
    QTRY_VERIFY(item("panoramaxContributorUnresolved")->isVisible());
    QCOMPARE(layer.contributor(), QStringLiteral("sample-account"));
    server.usersBody = QJsonDocument(QJsonObject{{QStringLiteral("features"), QJsonArray{
        QJsonObject{{QStringLiteral("id"), QStringLiteral("long-account")}, {QStringLiteral("label"), longLabel}}
    }}}).toJson();
    item("panoramaxContributor")->setProperty("text", QStringLiteral("long"));
    touchItem("lookupPanoramaxContributor");
    QTRY_COMPARE(layer.contributorLookupId(), QStringLiteral("long-account"));
    touchItem("selectPanoramaxContributor");
    QCOMPARE(item("panoramaxContributor")->property("text").toString(), longLabel);
    touchItem("applyPanoramaxFilters");
    QTRY_VERIFY(!settingsDialog->property("opened").toBool());
    QCOMPARE(layer.contributor(), QStringLiteral("long-account"));
    QCOMPARE(layer.contributorLabel(), longLabel);
    StreetImageryLayer longLabelRestored(settings, &profiles, server.endpoint());
    QCOMPARE(longLabelRestored.contributorLabel(), longLabel);
    QVERIFY(QMetaObject::invokeMethod(settingsDialog, "open"));
    QTRY_VERIFY(settingsDialog->property("opened").toBool());
    QCOMPARE(item("panoramaxContributor")->property("text").toString(), longLabel);
    touchItem("applyPanoramaxFilters");
    QTRY_VERIFY(!settingsDialog->property("opened").toBool());
    layer.setContributor({});
    layer.setFilters({}, {}, false);
    QVERIFY(QMetaObject::invokeMethod(settingsDialog, "close"));
    QTRY_VERIFY(!settingsDialog->property("opened").toBool());
    const QPoint toggle = sceneCenter(item("showPanoramax"));
    QVERIFY(QRect(QPoint(), window->size()).contains(toggle));
    QTest::touchEvent(window, touch).press(0, toggle, window);
    QTest::touchEvent(window, touch).release(0, toggle, window);
    QTRY_VERIFY(layer.showOnMap());
    auto *back = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    QVERIFY(layer.cacheBytes() > 0);
    server.malformed = true;
    const auto requestsBeforeClear = server.requests.size();
    QVERIFY(QMetaObject::invokeMethod(configure, "trigger"));
    QTRY_VERIFY(item("mapConfigurationList"));
    list = item("mapConfigurationList");
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex",
        Q_ARG(int, index), Q_ARG(int, 2)));
    QTRY_VERIFY(item("panoramaxSettings"));
    QTest::qWait(500);
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-panoramax-cache-settings-target.png"));
    QVERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(item("panoramaxSettings"))));
    touchItem("panoramaxSettings");
    settingsDialog = window->findChild<QObject *>(QStringLiteral("panoramaxSettingsDialog"));
    QVERIFY(settingsDialog);
    QTRY_VERIFY(settingsDialog->property("opened").toBool());
    touchItem("clearPanoramaxCache");
    QTRY_VERIFY(server.requests.size() > requestsBeforeClear);
    QTRY_VERIFY(!layer.error().isEmpty());
    QVERIFY(layer.features().pictures.isEmpty());
    server.malformed = false;
    const auto requestsBeforeRetry = server.requests.size();
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-panoramax-cache-error.png"));
    qInfo() << "retry target" << sceneCenter(item("retryPanoramax"))
            << "window" << window->size();
    touchItem("retryPanoramax");
    QTest::qWait(1500);
    if (server.requests.size() <= requestsBeforeRetry) {
        qInfo() << "retry touch did not issue request; testing direct model retry";
        layer.retry();
        QTRY_VERIFY(server.requests.size() > requestsBeforeRetry);
        QFAIL("Retry touch did not issue a request; direct model retry did");
    }
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    QVERIFY(layer.error().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-panoramax-cache-retry.png"));
    QVERIFY(QMetaObject::invokeMethod(settingsDialog, "close"));
    QTRY_VERIFY(!settingsDialog->property("opened").toBool());
    back = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    window->grabWindow();
    const QPoint pin = sceneCenter(map);
    const QSignalSpy selected(map, &MapView::panoramaxPictureSelected);
    QTest::touchEvent(window, touch).press(0, pin, window);
    QTest::touchEvent(window, touch).release(0, pin, window);
    QTRY_COMPARE(selected.size(), 1);
    QCOMPARE(selected.first().first().toString(), QStringLiteral("sample-image"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("panoramaxPictureDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("nextImageryPicture") && item("nextImageryPicture")->isEnabled());
    const auto sequenceRequests = server.requests.size();
    touchItem("retryImagerySequence");
    QTRY_VERIFY(server.requests.size() > sequenceRequests);
    QTRY_VERIFY(item("nextImageryPicture") && item("nextImageryPicture")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-panoramax-sequence-retry.png"));
    const QPoint next = sceneCenter(item("nextImageryPicture"));
    QTest::touchEvent(window, touch).press(0, next, window);
    QTest::touchEvent(window, touch).release(0, next, window);
    QTRY_COMPARE(dialog->property("picture").toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("outside-viewport"));
    QTRY_VERIFY(item("openPanoramaxPicture") && item("openPanoramaxPicture")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-panoramax-picture.png"));
}

void MapViewTest::showsPanoramaxCaptureDate_data()
{
    QTest::addColumn<QByteArray>("timestamp");
    QTest::addColumn<QDateTime>("expectedDate");
    QTest::newRow("epoch") << QByteArray("1970-01-01 00:00:00+00")
                           << QDateTime::fromMSecsSinceEpoch(0, QTimeZone::utc());
    QTest::newRow("beforeEpoch") << QByteArray("1969-12-31 00:00:00+00")
                                 << QDateTime::fromMSecsSinceEpoch(-86400000, QTimeZone::utc());
    QTest::newRow("offsetCrossesEpoch") << QByteArray("1970-01-01 00:30:00+01:00")
                                        << QDateTime::fromMSecsSinceEpoch(-1800000, QTimeZone::utc());
    QTest::newRow("offsetReachesEpoch") << QByteArray("1969-12-31 23:30:00-00:30")
                                        << QDateTime::fromMSecsSinceEpoch(0, QTimeZone::utc());
    QTest::newRow("invalidCalendarDate") << QByteArray("2023-02-29 12:00:00+00") << QDateTime();
    QTest::newRow("invalid") << QByteArray("not-a-date") << QDateTime();
}

void MapViewTest::showsPanoramaxCaptureDate()
{
    QFETCH(QByteArray, timestamp);
    QFETCH(QDateTime, expectedDate);
    const QByteArray tile = sampleTile(timestamp.constData());
    StreetImageryTileServer server(tile);
    server.selectedPath = "/api/map/2/17/74332/40204.mvt";
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto decoded = Panoramax::decodeTile(tile, 17, 74332, 40204);
    QVERIFY(decoded && decoded->pictures.size() == 1);
    const auto coordinate = decoded->pictures.first().coordinate;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    StreetImageryLayer layer(settings, &profiles, server.endpoint());
    layer.setSequenceEndpoint(server.endpoint().resolved(QUrl(QStringLiteral("/api/"))));
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.panoramax"), true));
    layer.setShowOnMap(true);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("panoramax"), QVariant::fromValue(&layer)},
    });
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))},
                     {coordinate.longitude(), coordinate.latitude()}, 17);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    QCOMPARE(layer.pictureDetails(QStringLiteral("sample-image")).value(QStringLiteral("capturedAt")).toDateTime(),
             expectedDate);
    window->grabWindow();
    auto *touch = QTest::createTouchDevice();
    const QPoint pin = sceneCenter(map);
    QTest::touchEvent(window, touch).press(0, pin, window);
    QTest::touchEvent(window, touch).release(0, pin, window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("panoramaxPictureDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *content = qvariant_cast<QQuickItem *>(dialog->property("contentItem"));
    QVERIFY(content);
    auto *date = sceneItem(content, QStringLiteral("imageryCaptureDate"));
    QVERIFY(date);
    QCOMPARE(date->isVisible(), expectedDate.isValid());
    QCOMPARE(date->property("text").toString().isEmpty(), !expectedDate.isValid());
    saveScreenshot(window, QStringLiteral("phone-panoramax-capture-%1.png")
                               .arg(QString::fromLatin1(QTest::currentDataTag())));
}

void MapViewTest::decodesPanoramaxTiles()
{
    const QByteArray bytes = sampleTile();
    const auto decoded = Panoramax::decodeTile(bytes, 17, 65536, 65536);
    QVERIFY(decoded.has_value());
    QCOMPARE(decoded->pictures.size(), 1);
    const auto &picture = decoded->pictures.front();
    QCOMPARE(picture.id, QStringLiteral("sample-image"));
    QCOMPARE(picture.capturedAt.toString(Qt::ISODateWithMs), QStringLiteral("2024-07-18T05:48:24.248Z"));
    QCOMPARE(picture.heading.value_or(-1), 45);
    QCOMPARE(picture.sequenceId, QStringLiteral("sample-sequence"));
    QCOMPARE(picture.accountId, QStringLiteral("sample-account"));
    QVERIFY(picture.panorama);
    QVERIFY(qAbs(picture.coordinate.longitude() - 0.001373291) < 0.00000001);
    QVERIFY(qAbs(picture.coordinate.latitude() + 0.001373291) < 0.00000001);
    QCOMPARE(decoded->sequences.size(), 2);
    QCOMPARE(decoded->sequences.front().path.size(), 3);
    QVERIFY(decoded->sequences.front().path.at(2).longitude() < picture.coordinate.longitude());
    QCOMPARE(decoded->sequences.back().path.size(), 2);
    QCOMPARE(decoded->sequences.back().capturedOn, QDate(2024, 7, 18));
    QCOMPARE(decoded->sequences.back().accountId, QStringLiteral("sample-account"));

    for (int fixture = 0; fixture < 8; ++fixture) {
        OsmAnd::VectorTile::Tile source;
        QVERIFY(source.ParseFromArray(bytes.constData(), int(bytes.size())));
        auto *value = source.mutable_layers(0)->mutable_values(5);
        value->Clear();
        switch (fixture) {
        case 0: value->set_string_value("45"); break;
        case 1: value->set_bool_value(true); break;
        case 2: value->set_int_value(0); break;
        case 3: value->set_sint_value(-15); break;
        case 4: value->set_uint_value(270); break;
        case 5: value->set_double_value(12.5); break;
        case 6: value->set_double_value(std::numeric_limits<double>::infinity()); break;
        case 7: break; // A present protobuf value with no type.
        }
        const auto modified = QByteArray::fromStdString(source.SerializeAsString());
        const auto result = Panoramax::decodeTile(modified, 17, 65536, 65536);
        QVERIFY(result && result->pictures.size() == 1);
        const auto heading = result->pictures.front().heading;
        QCOMPARE(heading.has_value(), fixture >= 2 && fixture <= 5);
        if (heading) {
            const double expected[] = {0, 0, 0, -15, 270, 12.5, 0};
            QCOMPARE(*heading, expected[fixture]);
        }
    }

    for (const int fixture : {0, 1, 2, 3, 4, 5, 6, 7, 8}) {
        OsmAnd::VectorTile::Tile source;
        QVERIFY(source.ParseFromArray(bytes.constData(), int(bytes.size())));
        auto *pictures = source.mutable_layers(0);
        auto *value = pictures->mutable_values(1);
        value->Clear();
        switch (fixture) {
        case 0: value->set_int_value(0); break;
        case 1: value->set_sint_value(-86400000); break;
        case 2: value->set_uint_value(1721289600000ULL); break;
        case 3: value->set_double_value(1721289600000.0); break;
        case 4: value->set_uint_value(std::numeric_limits<quint64>::max()); break;
        case 5: value->set_double_value(std::numeric_limits<double>::infinity()); break;
        case 6: value->set_double_value(1.5); break;
        case 7: value->set_bool_value(true); break;
        case 8: value->set_double_value(-1.5); break;
        }
        const auto modified = QByteArray::fromStdString(source.SerializeAsString());
        const auto result = Panoramax::decodeTile(modified, 17, 65536, 65536);
        QVERIFY(result && result->pictures.size() == 1);
        const auto time = result->pictures.front().capturedAt;
        const bool valid = fixture < 4 || fixture == 6 || fixture == 8;
        QCOMPARE(time.isValid(), valid);
        if (valid) {
            const qint64 expected[] = {0, -86400000, 1721289600000LL, 1721289600000LL, 0, 0, 1, 0, -1};
            QCOMPARE(time.toMSecsSinceEpoch(), expected[fixture]);
        }
    }

    const QList<QPair<QByteArray, QByteArray>> dates = {
        {"2024-07-18Z", "2024-07-18T00:00:00.000Z"},
        {"2024-07-18 +02", "2024-07-17T22:00:00.000Z"},
        {"2024-07-18-0530", "2024-07-18T05:30:00.000Z"},
        {"2024-07-18+02:30", "2024-07-17T21:30:00.000Z"},
        {"2024-07-18", "2024-07-18T00:00:00.000Z"},
        {"2024-07-18 07:48:24.248987+02", "2024-07-18T05:48:24.248Z"},
        {"2024-07-18+18:00", "2024-07-17T06:00:00.000Z"},
        {"2024-07-18-18:00", "2024-07-18T18:00:00.000Z"},
        {"2024-07-18+18:01", ""},
        {"2024-07-18-19:00", ""},
        {"2024-07-18+00:99", "2024-07-17T22:21:00.000Z"},
        {"2024-07-18+01:99", "2024-07-17T21:21:00.000Z"},
        {"2024-07-18+17:99", ""},
        {"2024-07-18 07:48+18:00", "2024-07-17T13:48:00.000Z"},
        {"2024-02-30Z", ""},
        {"2024-07-18+99", ""},
        {"2024-07-18garbage", ""}
    };
    for (const auto &fixture : dates) {
        const auto result = Panoramax::decodeTile(sampleTile(fixture.first.constData()), 17, 65536, 65536);
        QVERIFY(result && result->pictures.size() == 1);
        const auto actual = result->pictures.front().capturedAt;
        const auto expected = QDateTime::fromString(QString::fromLatin1(fixture.second), Qt::ISODateWithMs);
        QCOMPARE(actual.isValid(), expected.isValid());
        if (expected.isValid())
            QCOMPARE(actual.toMSecsSinceEpoch(), expected.toMSecsSinceEpoch());
    }

    for (const bool explicitInvalid : {false, true}) {
        OsmAnd::VectorTile::Tile source;
        QVERIFY(source.ParseFromArray(bytes.constData(), int(bytes.size())));
        auto *pictures = source.mutable_layers(0);
        auto *feature = pictures->mutable_features(0);
        if (explicitInvalid) {
            pictures->mutable_values(1)->set_string_value("not-a-date");
        } else {
            for (int i = 2; i + 2 < feature->tags_size(); ++i)
                feature->mutable_tags()->Set(i, feature->tags(i + 2));
            feature->mutable_tags()->RemoveLast();
            feature->mutable_tags()->RemoveLast();
        }
        addProperty(pictures, feature, "date", "2024-07-18");
        const auto result = Panoramax::decodeTile(QByteArray::fromStdString(source.SerializeAsString()), 17, 65536, 65536);
        QVERIFY(result && result->pictures.size() == 1);
        const auto time = result->pictures.front().capturedAt;
        QCOMPARE(time.isValid(), !explicitInvalid);
        if (!explicitInvalid) {
            QCOMPARE(time.toUTC().date(), QDate(2024, 7, 18));
            Mapillary::Filters filter;
            filter.from = QDate(2024, 7, 17);
            filter.through = QDate(2024, 7, 19);
            QVERIFY(filter.accepts(result->pictures.front()));
            filter.from = QDate(2025, 1, 1);
            QVERIFY(!filter.accepts(result->pictures.front()));
        }
    }

    const auto overview = Panoramax::decodeTile(bytes, 15, 16384, 16384);
    QVERIFY(overview && overview->pictures.isEmpty());
    QCOMPARE(overview->sequences.size(), 2);
    QVERIFY(!Panoramax::decodeTile(bytes, 14, 0, 0));
    QVERIFY(!Panoramax::decodeTile(bytes, 17, 131072, 0));
    QVERIFY(!Panoramax::decodeTile(bytes.chopped(1), 17, 0, 0));
    QVERIFY(!Panoramax::decodeTile(QByteArray(Panoramax::MaxTileBytes + 1, '\0'), 17, 0, 0));
    const auto empty = Panoramax::decodeTile({}, 17, 0, 0);
    QVERIFY(empty && empty->pictures.isEmpty() && empty->sequences.isEmpty());

    const QUrl url = StreetImageryLayer::viewerUrl(QStringLiteral("one&pic=two"));
    QCOMPARE(url.host(), QStringLiteral("api.panoramax.xyz"));
    const QUrlQuery fragment(url.fragment(QUrl::FullyEncoded));
    QCOMPARE(fragment.queryItems(QUrl::FullyDecoded).size(), 2);
    QCOMPARE(fragment.queryItemValue(QStringLiteral("pic"), QUrl::FullyDecoded), QStringLiteral("one&pic=two"));
    QVERIFY(StreetImageryLayer::viewerUrl({}).isEmpty());
}

void MapViewTest::loadsPanoramaxViewport()
{
    StreetImageryTileServer server(sampleTile());
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("panoramax.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    StreetImageryLayer layer(settings, &profiles, server.endpoint());
    const QGeoRectangle bounds({-0.0005, 0.0005}, {-0.001, 0.001});
    layer.setViewport(bounds, 14);
    layer.setShowOnMap(true);
    layer.setEnabled(true);
    QTest::qWait(250);
    QVERIFY(server.requests.isEmpty());
    layer.setViewport(bounds, 16);
    QTRY_COMPARE(server.requests, QList<QByteArray>{"/api/map/2/15/16384/16384.mvt"});
    QTRY_VERIFY(!layer.loading());
    QCOMPARE(layer.features().sequences.size(), 2);
    QVERIFY(layer.features().pictures.isEmpty());

    layer.setViewport(bounds, 17);
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    layer.setSequenceEndpoint(server.endpoint().resolved(QUrl(QStringLiteral("/api/"))));
    const QByteArray firstPage = "/api/collections/sample-sequence/items?limit=100";
    server.sequenceBodies.insert(firstPage, R"({"features":[
      {"id":"sample-image","collection":"sample-sequence","geometry":{"coordinates":[2,48]},
       "properties":{"datetime":"2024-07-18T05:48:24Z","pers:interior_orientation":{"field_of_view":360}},
       "providers":[{"id":"sample-account","roles":["producer"]}]}],
      "links":[{"rel":"next","href":"?page=2"}]})");
    server.sequenceBodies.insert("/api/collections/sample-sequence/items?page=2", R"({"features":[
      {"id":"sample-image","collection":"sample-sequence","geometry":{"coordinates":[2,48]},
       "properties":{"datetime":"2024-07-18T05:48:24Z"}},
      {"id":"offscreen","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z","pers:interior_orientation":{"field_of_view":360}},
       "providers":[{"id":"sample-account","roles":["producer"]}]}],"links":[]})");
    layer.loadSequence(QStringLiteral("sample-image"));
    QTRY_COMPARE(layer.sequenceNeighbor(QStringLiteral("sample-image"), 1).value(QStringLiteral("id")).toString(),
                 QStringLiteral("offscreen"));
    QVERIFY(layer.sequenceNeighbor(QStringLiteral("offscreen"), 1).isEmpty());
    {
        const auto previousTimezone = qgetenv("TZ");
        const auto restoreTimezone = qScopeGuard([&] {
            if (previousTimezone.isNull())
                qunsetenv("TZ");
            else
                qputenv("TZ", previousTimezone);
            tzset();
        });
        qputenv("TZ", "America/Los_Angeles");
        tzset();
        QVERIFY(layer.setFilters(QDate(2024, 7, 17), QDate(2024, 7, 17), false));
        QCOMPARE(layer.sequenceNeighbor(QStringLiteral("sample-image"), 1).value(QStringLiteral("id")).toString(),
                 QStringLiteral("offscreen"));
        QVERIFY(layer.setFilters(QDate(2024, 7, 18), QDate(2024, 7, 18), false));
        QVERIFY(layer.sequenceNeighbor(QStringLiteral("sample-image"), 1).isEmpty());
        QVERIFY(layer.setFilters({}, {}, false));
    }
    QVERIFY(layer.setContributor(QStringLiteral("other")));
    QVERIFY(layer.sequenceNeighbor(QStringLiteral("sample-image"), 1).isEmpty());
    QVERIFY(layer.setContributor({}));
    layer.clearCache();
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    server.sequenceBodies[firstPage] = QByteArrayLiteral("invalid");
    layer.loadSequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("Could not load")));
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[],"links":[]})");
    layer.loadSequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("No other")));
    layer.clearCache();
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[],"links":[{"rel":"next","href":"https://elsewhere.invalid/"}]})");
    layer.loadSequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
      {"id":"partial","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z"}}],
      "links":[{"rel":"next","href":42}]})");
    layer.retrySequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("partial")).isEmpty());
    QVERIFY(layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
      {"id":"recovered","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z"}}],"links":[]})");
    layer.retrySequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("recovered")).isEmpty());
    QVERIFY(!layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    QVERIFY(layer.pictureDetails(QStringLiteral("partial")).isEmpty());
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
      {"id":"bad-link-partial","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z"}}],
      "links":[{"rel":"next","href":"?page=%ZZ"}]})");
    const auto requestsBeforeBadLink = server.requests.size();
    layer.retrySequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("bad-link-partial")).isEmpty());
    QVERIFY(layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    QCOMPARE(server.requests.size() - requestsBeforeBadLink, 1);
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
      {"id":"bad-link-recovered","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z"}}],"links":[]})");
    layer.retrySequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("bad-link-recovered")).isEmpty());
    QVERIFY(!layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    QVERIFY(layer.pictureDetails(QStringLiteral("bad-link-partial")).isEmpty());
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
      {"id":"malformed-before-next","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z"}}],
      "links":[42,{"rel":"next","href":"?page=must-not-request"}]})");
    const auto beforeMalformed = server.requests.size();
    layer.retrySequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("malformed-before-next")).isEmpty());
    QVERIFY(layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    QCOMPARE(server.requests.size() - beforeMalformed, 1);
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
      {"id":"malformed-recovered","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z"}}],"links":[]})");
    layer.retrySequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("malformed-recovered")).isEmpty());
    QVERIFY(!layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    QVERIFY(layer.pictureDetails(QStringLiteral("malformed-before-next")).isEmpty());
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
      {"id":"malformed-after-next","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z"}}],
      "links":[{"rel":"next","href":"?page=must-not-request"},42]})");
    const auto beforeTrailingMalformed = server.requests.size();
    layer.retrySequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("malformed-after-next")).isEmpty());
    QVERIFY(layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    QCOMPARE(server.requests.size() - beforeTrailingMalformed, 1);
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
      {"id":"non-next-first","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z"}}],
      "links":[{"rel":"prev","href":42},{"rel":"next","href":"?page=non-next"}]})");
    server.sequenceBodies["/api/collections/sample-sequence/items?page=non-next"] =
        QByteArrayLiteral(R"({"features":[
          {"id":"non-next-second","collection":"sample-sequence","geometry":{"coordinates":[4,48]},
           "properties":{"datetime":"2024-07-18T05:50:24Z"}}],"links":[]})");
    const auto beforeNonNext = server.requests.size();
    layer.retrySequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("non-next-second")).isEmpty());
    QCOMPARE(server.requests.size() - beforeNonNext, 2);
    QVERIFY(!layer.pictureDetails(QStringLiteral("non-next-first")).isEmpty());
    QVERIFY(!layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
      {"id":"fragment-partial","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
       "properties":{"datetime":"2024-07-18T05:49:24Z"}}],
      "links":[{"rel":"next","href":"?page=fragment#first"}]})");
    server.sequenceBodies["/api/collections/sample-sequence/items?page=fragment"] =
        QByteArrayLiteral(R"({"features":[],"links":[{"rel":"next","href":"?page=fragment#second"}]})");
    const auto beforeFragment = server.requests.size();
    layer.retrySequence(QStringLiteral("sample-image"));
    QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("fragment-partial")).isEmpty());
    QTRY_VERIFY(layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    QCOMPARE(server.requests.size() - beforeFragment, 2);
    for (const auto &links : {QByteArrayLiteral("\"links\":42"),
                              QByteArrayLiteral("\"links\":[42]")}) {
        server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
          {"id":"partial-again","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
           "properties":{"datetime":"2024-07-18T05:49:24Z"}}],)")
            + links + '}';
        layer.retrySequence(QStringLiteral("sample-image"));
        QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("partial-again")).isEmpty());
        QVERIFY(layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
    }
    for (const auto &links : {QByteArrayLiteral("\"links\":null"),
                              QByteArrayLiteral("\"links\":[]")}) {
        server.sequenceBodies[firstPage] = QByteArrayLiteral(R"({"features":[
          {"id":"recovered-again","collection":"sample-sequence","geometry":{"coordinates":[3,48]},
           "properties":{"datetime":"2024-07-18T05:49:24Z"}}],)")
            + links + '}';
        layer.retrySequence(QStringLiteral("sample-image"));
        QTRY_VERIFY(!layer.pictureDetails(QStringLiteral("recovered-again")).isEmpty());
        QVERIFY(!layer.sequenceStatus(QStringLiteral("sample-image")).contains(QStringLiteral("completely")));
        QVERIFY(layer.pictureDetails(QStringLiteral("partial-again")).isEmpty());
    }
    layer.clearCache();
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    server.requests = {"/api/map/2/15/16384/16384.mvt", "/api/map/2/17/65536/65536.mvt"};
    QCOMPARE(server.requests.last(), QByteArray("/api/map/2/17/65536/65536.mvt"));
    QVERIFY(layer.setContributor(QStringLiteral("other")));
    QVERIFY(layer.features().pictures.isEmpty());
    QVERIFY(layer.features().sequences.isEmpty());
    QVERIFY(layer.setContributor(QStringLiteral("sample-account")));
    QCOMPARE(layer.features().pictures.size(), 1);
    QCOMPARE(layer.features().sequences.size(), 2);
    QVERIFY(layer.setFilters(QDate(2024, 7, 19), {}, false));
    QVERIFY(layer.features().pictures.isEmpty());
    QVERIFY(layer.features().sequences.isEmpty());
    QVERIFY(layer.setFilters({}, {}, true));
    QCOMPARE(layer.features().pictures.size(), 1);
    QVERIFY(layer.features().sequences.isEmpty());
    for (const auto &fixture : {std::pair<const char *, int>{"EQUIRECTANGULAR", 2},
                                {"perspective", 0}, {"", 0}}) {
        server.setTile(sampleTile("2024-07-18 07:48:24.248987+02", "2024-07-18", nullptr, fixture.first));
        layer.clearCache();
        QTRY_COMPARE(layer.features().pictures.size(), 1);
        QTRY_COMPARE(layer.features().sequences.size(), fixture.second);
    }
    server.requests = {"/api/map/2/15/16384/16384.mvt", "/api/map/2/17/65536/65536.mvt"};
    QVERIFY(layer.setFilters({}, {}, false));
    QVERIFY(layer.setContributor({}));
    QCOMPARE(server.requests.size(), 2);
    layer.setViewport(bounds, 22);
    QTest::qWait(250);
    QCOMPARE(server.requests.size(), 2);
    layer.setEnabled(false);
    QVERIFY(layer.features().pictures.isEmpty());
    QVERIFY(layer.showOnMap());
    layer.setEnabled(true);
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    QCOMPARE(server.requests.size(), 2);

    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.active(), QStringLiteral("car"));
    QVERIFY(!layer.showOnMap());
    QVERIFY(layer.features().sequences.isEmpty());
    layer.setShowOnMap(true);
    QTRY_COMPARE(layer.features().pictures.size(), 1);
    QCOMPARE(server.requests.size(), 2);

    server.malformed = true;
    layer.setViewport(QGeoRectangle({-0.003, 0.003}, {-0.004, 0.004}), 17);
    QTRY_VERIFY(!layer.error().isEmpty());
    QVERIFY(layer.features().pictures.isEmpty());
    QVERIFY(!layer.loading());
    layer.setShowOnMap(false);
    QVERIFY(layer.error().isEmpty());

    server.malformed = false;
    layer.setViewport(QGeoRectangle({-0.0005, 179.999}, {-0.001, -179.999}), 17);
    layer.setShowOnMap(true);
    QTRY_COMPARE(server.requests.size(), 5);
    QVERIFY(server.requests.contains("/api/map/2/17/131071/65536.mvt"));
    QVERIFY(server.requests.contains("/api/map/2/17/0/65536.mvt"));
    QTRY_VERIFY(!layer.loading());
    QCOMPARE(layer.features().pictures.size(), 1);

    // The image was captured at 05:48 UTC, still July 17 in Los Angeles.
    // Sequence dates have no time zone and remain July 18 calendar dates.
    const auto previousTimezone = qgetenv("TZ");
    const auto restoreTimezone = qScopeGuard([&] {
        if (previousTimezone.isNull())
            qunsetenv("TZ");
        else
            qputenv("TZ", previousTimezone);
        tzset();
    });
    qputenv("TZ", "America/Los_Angeles");
    tzset();
    const auto unfilteredSequenceCount = layer.features().sequences.size();
    QVERIFY(unfilteredSequenceCount > 0);
    QVERIFY(layer.setFilters(QDate(2024, 7, 17), QDate(2024, 7, 17), false));
    QCOMPARE(layer.features().pictures.size(), 1);
    QVERIFY(layer.features().sequences.isEmpty());
    QVERIFY(layer.setFilters(QDate(2024, 7, 18), QDate(2024, 7, 18), false));
    QVERIFY(layer.features().pictures.isEmpty());
    QCOMPARE(layer.features().sequences.size(), unfilteredSequenceCount);
    Mapillary::Filters mapillary;
    mapillary.from = QDate(2024, 7, 17);
    mapillary.through = mapillary.from;
    QVERIFY(mapillary.accepts(Panoramax::decodeTile(sampleTile(), 17, 65536, 65536)->pictures.first()));
    mapillary.from = mapillary.through = QDate(2024, 7, 18);
    QVERIFY(!mapillary.accepts(Panoramax::decodeTile(sampleTile(), 17, 65536, 65536)->pictures.first()));

    StreetImageryTileServer dateServer(sampleTile(nullptr));
    QVERIFY(dateServer.listen(QHostAddress::LocalHost));
    QSettings dateSettings(directory.filePath(QStringLiteral("date-only.ini")), QSettings::IniFormat);
    ApplicationProfiles dateProfiles(dateSettings);
    StreetImageryLayer dateLayer(dateSettings, &dateProfiles, dateServer.endpoint());
    dateLayer.setViewport(bounds, 17);
    dateLayer.setShowOnMap(true);
    dateLayer.setEnabled(true);
    QTRY_COMPARE(dateLayer.features().pictures.size(), 1);
    for (const QByteArray zone : {QByteArray("America/Los_Angeles"), QByteArray("Pacific/Kiritimati")}) {
        qputenv("TZ", zone);
        tzset();
        QVERIFY(dateLayer.setFilters(QDate(2024, 7, 18), QDate(2024, 7, 18), false));
        QCOMPARE(dateLayer.features().pictures.size(), 1);
        QVERIFY(dateLayer.setFilters(QDate(2024, 7, 17), QDate(2024, 7, 17), false));
        QVERIFY(dateLayer.features().pictures.isEmpty());
        QVERIFY(dateLayer.setFilters(QDate(2024, 7, 19), QDate(2024, 7, 19), false));
        QVERIFY(dateLayer.features().pictures.isEmpty());
    }
    qputenv("TZ", "America/Los_Angeles");
    tzset();

    for (const auto &fixture : QList<QPair<QByteArray, int>>{
             {"2024-07-18 05:00:00Z", 17}, {"invalid", 0}}) {
        StreetImageryTileServer sequenceServer(sampleTile(nullptr, "2024-07-19", fixture.first.constData()));
        QVERIFY(sequenceServer.listen(QHostAddress::LocalHost));
        QSettings sequenceSettings(directory.filePath(QStringLiteral("sequence-ts-%1.ini").arg(QString::fromLatin1(fixture.first.toHex()))),
                                   QSettings::IniFormat);
        ApplicationProfiles sequenceProfiles(sequenceSettings);
        StreetImageryLayer sequenceLayer(sequenceSettings, &sequenceProfiles, sequenceServer.endpoint());
        sequenceLayer.setViewport(bounds, 17);
        sequenceLayer.setShowOnMap(true);
        sequenceLayer.setEnabled(true);
        QTRY_COMPARE(sequenceLayer.features().sequences.size(), 2);
        for (const int day : {17, 18, 19}) {
            QVERIFY(sequenceLayer.setFilters(QDate(2024, 7, day), QDate(2024, 7, day), false));
            QCOMPARE(sequenceLayer.features().sequences.size(), fixture.second == day ? 2 : 0);
        }
        QVERIFY(sequenceLayer.setFilters({}, {}, false));
        QCOMPARE(sequenceLayer.features().sequences.size(), 2);
    }

    for (const auto &fixture : QList<QPair<QByteArray, int>>{
             {"2024-07-18+02:00", 18}, {"2024-07-18-0530", 18},
             {"2024-07-18 05:00:00Z", 17}, {"invalid", 0}}) {
        StreetImageryTileServer sequenceServer(sampleTile(nullptr, fixture.first.constData()));
        QVERIFY(sequenceServer.listen(QHostAddress::LocalHost));
        QSettings sequenceSettings(directory.filePath(QStringLiteral("sequence-%1.ini").arg(QString::fromLatin1(fixture.first.toHex()))),
                                   QSettings::IniFormat);
        ApplicationProfiles sequenceProfiles(sequenceSettings);
        StreetImageryLayer sequenceLayer(sequenceSettings, &sequenceProfiles, sequenceServer.endpoint());
        sequenceLayer.setViewport(bounds, 17);
        sequenceLayer.setShowOnMap(true);
        sequenceLayer.setEnabled(true);
        QTRY_COMPARE(sequenceLayer.features().sequences.size(), 2);
        for (const QByteArray zone : {QByteArray("America/Los_Angeles"), QByteArray("Pacific/Kiritimati")}) {
            qputenv("TZ", zone);
            tzset();
            const int expected = fixture.second == 17 && zone == "Pacific/Kiritimati" ? 18 : fixture.second;
            for (const int day : {17, 18, 19}) {
                QVERIFY(sequenceLayer.setFilters(QDate(2024, 7, day), QDate(2024, 7, day), false));
                QCOMPARE(sequenceLayer.features().sequences.size(), expected == day ? 2 : 0);
            }
        }
    }
    qputenv("TZ", "America/Los_Angeles");
    tzset();

    // The local date uses the daylight-saving offset at the capture instant,
    // not the current offset.
    StreetImageryTileServer winterServer(sampleTile("2024-01-18 07:30:00+00"));
    QVERIFY(winterServer.listen(QHostAddress::LocalHost));
    QSettings winterSettings(directory.filePath(QStringLiteral("winter.ini")), QSettings::IniFormat);
    ApplicationProfiles winterProfiles(winterSettings);
    StreetImageryLayer winter(winterSettings, &winterProfiles, winterServer.endpoint());
    winter.setViewport(bounds, 17);
    winter.setShowOnMap(true);
    winter.setEnabled(true);
    QTRY_COMPARE(winter.features().pictures.size(), 1);
    QVERIFY(winter.setFilters(QDate(2024, 1, 17), QDate(2024, 1, 17), false));
    QCOMPARE(winter.features().pictures.size(), 1);
    QVERIFY(winter.setFilters(QDate(2024, 1, 18), QDate(2024, 1, 18), false));
    QVERIFY(winter.features().pictures.isEmpty());

    StreetImageryTileServer invalidServer(sampleTile("not-a-date"));
    QVERIFY(invalidServer.listen(QHostAddress::LocalHost));
    QSettings invalidSettings(directory.filePath(QStringLiteral("invalid.ini")), QSettings::IniFormat);
    ApplicationProfiles invalidProfiles(invalidSettings);
    StreetImageryLayer invalid(invalidSettings, &invalidProfiles, invalidServer.endpoint());
    invalid.setViewport(bounds, 17);
    invalid.setShowOnMap(true);
    invalid.setEnabled(true);
    QTRY_COMPARE(invalid.features().pictures.size(), 1);
    QVERIFY(invalid.setFilters(QDate(2024, 1, 1), {}, false));
    QVERIFY(invalid.features().pictures.isEmpty());
    QVERIFY(invalid.setFilters({}, QDate(2024, 1, 1), false));
    QVERIFY(invalid.features().pictures.isEmpty());
    QVERIFY(invalid.setFilters({}, {}, false));
    QCOMPARE(invalid.features().pictures.size(), 1);

    QVERIFY(dateLayer.setFilters({}, {}, false));
    const auto datedDetails = dateLayer.pictureDetails(QStringLiteral("sample-image"));
    QVERIFY(datedDetails.value(QStringLiteral("hasCaptureDate")).toBool());
    QVERIFY(datedDetails.value(QStringLiteral("capturedAt")).toDateTime().isValid());
    dateServer.setTile(sampleTile(nullptr, "2024-07-18", nullptr, nullptr, true));
    dateLayer.clearCache();
    QVERIFY(dateLayer.features().pictures.isEmpty());
    QTRY_COMPARE(dateLayer.features().pictures.size(), 1);
    const auto details = dateLayer.pictureDetails(QStringLiteral("sample-image"));
    QVERIFY(details.contains(QStringLiteral("hasCaptureDate")));
    QVERIFY(!details.value(QStringLiteral("hasCaptureDate")).toBool());
    QVERIFY(!details.value(QStringLiteral("capturedAt")).toDateTime().isValid());
}
