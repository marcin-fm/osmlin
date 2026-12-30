#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "articles/TravelGuide.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

static auto articleItemLookup(QQuickWindow *window)
{
    return [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
}

void MapViewTest::followsTravelSectionLinksWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("travel.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);
    QVariantList sections;
    for (int i = 0; i < 16; ++i)
        sections << QVariantMap{{"heading", i == 8 ? QStringLiteral("Café and food") : QStringLiteral("Room %1").arg(i)},
                                {"level", 2}, {"body", QStringLiteral("A small glass sculpture stands among the paper flowers. ").repeated(4)}};
    const auto article = [&](const QString &id, const QString &title, const QVariantList &parts,
                             const QVariantList &links) {
        const QVariantMap translation{{"title", title}, {"parent", QString()},
                                      {"sections", parts}, {"links", links}};
        return QVariantMap{{"id", id}, {"title", title}, {"languages", QStringList{"en"}},
                           {"translations", QVariantMap{{"en", translation}}},
                           {"location", QPointF()}};
    };
    const auto link = [](const QString &title, const QString &url) {
        return QVariantMap{{"text", title}, {"url", url}};
    };
    auto destinationArticle = article(QStringLiteral("destination"), QStringLiteral("Glass Garden"), sections,
        {link(QStringLiteral("Same article"), QStringLiteral("https://en.wikivoyage.org/wiki/Glass_Garden#Room_12")),
         link(QStringLiteral("French section"), QStringLiteral("https://fr.wikivoyage.org/wiki/Jardin_de_verre#Salle_10")),
         link(QStringLiteral("Short article"), QStringLiteral("https://en.wikivoyage.org/wiki/Short_Garden#Room_12"))});
    guide.setSaved(article(QStringLiteral("short"), QStringLiteral("Short Garden"), sections, {}), true);
    for (int i = 16; i < 24; ++i)
        sections << QVariantMap{{"heading", QStringLiteral("Room %1").arg(i)},
                                {"level", 2}, {"body", QStringLiteral("A small glass sculpture stands among the paper flowers. ").repeated(4)}};
    auto extendedTranslations = destinationArticle.value(QStringLiteral("translations")).toMap();
    auto extendedEnglish = extendedTranslations.value(QStringLiteral("en")).toMap();
    extendedEnglish.insert(QStringLiteral("sections"), sections);
    extendedTranslations.insert(QStringLiteral("en"), extendedEnglish);
    destinationArticle.insert(QStringLiteral("translations"), extendedTranslations);
    auto frenchSections = sections;
    auto frenchSection = frenchSections.at(10).toMap();
    frenchSection.insert(QStringLiteral("heading"), QStringLiteral("Salle 10"));
    frenchSections[10] = frenchSection;
    auto translations = destinationArticle.value(QStringLiteral("translations")).toMap();
    auto french = translations.value(QStringLiteral("en")).toMap();
    french.insert(QStringLiteral("title"), QStringLiteral("Jardin de verre"));
    french.insert(QStringLiteral("sections"), frenchSections);
    translations.insert(QStringLiteral("fr"), french);
    destinationArticle.insert(QStringLiteral("languages"), QStringList{"en", "fr"});
    destinationArticle.insert(QStringLiteral("translations"), translations);
    guide.setSaved(destinationArticle, true);
    guide.setSaved(article(QStringLiteral("source"), QStringLiteral("Pocket Guide"), {},
        {link(QStringLiteral("Section"), QStringLiteral("https://en.wikivoyage.org/wiki/Glass_Garden#Caf%C3%A9_and_food")),
         link(QStringLiteral("Missing"), QStringLiteral("https://en.wikivoyage.org/wiki/Glass_Garden#Missing"))}), true);

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 580},
                                           {QStringLiteral("travelGuide"), QVariant::fromValue(&guide)}});
    QVERIFY(window);
    auto *open = window->findChild<QObject *>(QStringLiteral("travelGuideAction"));
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    const auto item = articleItemLookup(window);
    auto *touch = QTest::createTouchDevice();
    QTRY_VERIFY(item("travelSavedTab") && item("travelSavedTab")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("travelSavedTab")));
    QTRY_VERIFY(item("travelResult0") && item("travelResult0")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("travelResult0")));
    QTRY_VERIFY(item("travelArticleLink0") && item("travelArticleLink0")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("travelArticleLink0")));
    auto *layers = window->property("pageStack").value<QObject *>()->property("layers").value<QObject *>();
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    auto *destination = layers->property("currentItem").value<QObject *>();
    QCOMPARE(destination->property("title").toString(), QStringLiteral("Glass Garden"));
    auto *scroll = destination->property("flickable").value<QObject *>();
    QVERIFY(scroll);
    QTRY_VERIFY(scroll->property("contentY").toReal() > 0);
    auto *heading = sceneItem(qobject_cast<QQuickItem *>(destination), QStringLiteral("travelArticleSection8"));
    QVERIFY(heading);
    QTRY_VERIFY(qAbs(heading->mapToScene(QPointF()).y() -
                      qobject_cast<QQuickItem *>(scroll)->mapToScene(QPointF()).y()) < 4);
    QTest::qWait(500);
    QVERIFY(qAbs(heading->mapToScene(QPointF()).y() -
                 qobject_cast<QQuickItem *>(scroll)->mapToScene(QPointF()).y()) < 4);
    auto *sameLink = sceneItem(qobject_cast<QQuickItem *>(destination), QStringLiteral("travelArticleLink0"));
    QVERIFY(sameLink);
    revealControl(sameLink);
    QVERIFY(!QTest::currentTestFailed());
    QVERIFY(CheckedTouch::tapControl(window, touch, sameLink));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    auto *sameHeading = sceneItem(qobject_cast<QQuickItem *>(destination), QStringLiteral("travelArticleSection12"));
    QVERIFY(sameHeading);
    QTRY_VERIFY(qAbs(sameHeading->mapToScene(QPointF()).y() -
                       qobject_cast<QQuickItem *>(scroll)->mapToScene(QPointF()).y()) < 4);
    auto *frenchLink = sceneItem(qobject_cast<QQuickItem *>(destination), QStringLiteral("travelArticleLink1"));
    QVERIFY(frenchLink);
    revealControl(frenchLink);
    QVERIFY(!QTest::currentTestFailed());
    QVERIFY(CheckedTouch::tapControl(window, touch, frenchLink));
    QTRY_COMPARE(destination->property("language").toString(), QStringLiteral("fr"));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    auto *frenchHeading = sceneItem(qobject_cast<QQuickItem *>(destination), QStringLiteral("travelArticleSection10"));
    QVERIFY(frenchHeading);
    QTRY_VERIFY(qAbs(frenchHeading->mapToScene(QPointF()).y() -
                      qobject_cast<QQuickItem *>(scroll)->mapToScene(QPointF()).y()) < 4);
    QTest::qWait(500);
    QVERIFY(qAbs(frenchHeading->mapToScene(QPointF()).y() -
                 qobject_cast<QQuickItem *>(scroll)->mapToScene(QPointF()).y()) < 4);
    // A real swipe must cancel a scheduled section before it can pull the
    // reader back after the gesture has finished.
    QVERIFY(QMetaObject::invokeMethod(destination, "scheduleSection",
                                      Q_ARG(QVariant, QStringLiteral("Room_20"))));
    auto *viewport = qobject_cast<QQuickItem *>(scroll);
    QVERIFY(viewport);
    const QPoint swipeStart = viewport->mapToScene(QPointF(viewport->width() * 0.6,
                                                           viewport->height() * 0.75)).toPoint();
    const QPoint swipeEnd = swipeStart - QPoint(0, 120);
    QTest::touchEvent(window, touch).press(0, swipeStart, window);
    QTest::touchEvent(window, touch).move(0, swipeStart - QPoint(0, 50), window);
    QTest::qWait(20);
    QTest::touchEvent(window, touch).move(0, swipeEnd, window);
    QTest::touchEvent(window, touch).release(0, swipeEnd, window);
    QTRY_VERIFY(!scroll->property("moving").toBool());
    QTest::qWait(200);
    QVERIFY(destination->property("pendingSection").toString().isEmpty());
    auto *room20 = sceneItem(qobject_cast<QQuickItem *>(destination), QStringLiteral("travelArticleSection20"));
    QVERIFY(room20);
    QVERIFY(qAbs(room20->mapToScene(QPointF()).y() - viewport->mapToScene(QPointF()).y()) > 10);
    // A newer request supersedes the older one.
    QVERIFY(QMetaObject::invokeMethod(destination, "scheduleSection",
                                      Q_ARG(QVariant, QStringLiteral("Room_20"))));
    QVERIFY(QMetaObject::invokeMethod(destination, "scheduleSection",
                                      Q_ARG(QVariant, QStringLiteral("Room_5"))));
    auto *room5 = sceneItem(qobject_cast<QQuickItem *>(destination), QStringLiteral("travelArticleSection5"));
    QVERIFY(room5);
    QTRY_VERIFY(qAbs(room5->mapToScene(QPointF()).y() - viewport->mapToScene(QPointF()).y()) < 4);
    QTest::qWait(300);
    QVERIFY(qAbs(room5->mapToScene(QPointF()).y() - viewport->mapToScene(QPointF()).y()) < 4);
    // Explicit restoration has priority over a pending section.
    QVERIFY(QMetaObject::invokeMethod(destination, "scheduleSection",
                                      Q_ARG(QVariant, QStringLiteral("Room_20"))));
    QVERIFY(destination->setProperty("restoredScrollY", 200.0));
    QVERIFY(scroll->setProperty("contentY", 200.0));
    QTest::qWait(300);
    QVERIFY(destination->property("pendingSection").toString().isEmpty());
    QVERIFY(qAbs(scroll->property("contentY").toReal() - 200.0) < 2);
    const qreal frenchPosition = scroll->property("contentY").toReal();
    QVERIFY(QMetaObject::invokeMethod(destination, "showSection", Q_ARG(QVariant, QStringLiteral("%"))));
    QTest::qWait(200);
    QCOMPARE(scroll->property("contentY").toReal(), frenchPosition);
    QVERIFY(QMetaObject::invokeMethod(destination, "showSection", Q_ARG(QVariant, QStringLiteral("Missing_section"))));
    QTest::qWait(200);
    QCOMPARE(scroll->property("contentY").toReal(), frenchPosition);
    auto *shortLink = sceneItem(qobject_cast<QQuickItem *>(destination), QStringLiteral("travelArticleLink2"));
    QVERIFY(shortLink);
    revealControl(shortLink);
    QVERIFY(!QTest::currentTestFailed());
    QVERIFY(CheckedTouch::tapControl(window, touch, shortLink));
    QTRY_COMPARE(layers->property("depth").toInt(), 5);
    QVERIFY(layersReady(window));
    auto *shortPage = layers->property("currentItem").value<QObject *>();
    auto *shortScroll = shortPage->property("flickable").value<QObject *>();
    auto *shortHeading = sceneItem(qobject_cast<QQuickItem *>(shortPage), QStringLiteral("travelArticleSection12"));
    QVERIFY(shortScroll && shortHeading);
    QTRY_VERIFY(qAbs(shortScroll->property("contentY").toReal()
                     - (shortScroll->property("originY").toReal()
                        + shortScroll->property("contentHeight").toReal()
                        - shortScroll->property("height").toReal())) < 2);
    auto *shortViewport = qobject_cast<QQuickItem *>(shortScroll);
    QVERIFY(shortViewport);
    QTRY_VERIFY(shortHeading->mapToScene(QPointF()).y() >= shortViewport->mapToScene(QPointF()).y());
    QVERIFY(shortHeading->mapToScene(QPointF()).y()
            < shortViewport->mapToScene(QPointF(0, shortViewport->height())).y());
    QVERIFY(QMetaObject::invokeMethod(shortPage, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(destination, "scheduleSection",
                                      Q_ARG(QVariant, QStringLiteral("Room_20"))));
    QVERIFY(QMetaObject::invokeMethod(destination, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTest::qWait(300);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("travelArticleLink1")));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    destination = layers->property("currentItem").value<QObject *>();
    scroll = destination->property("flickable").value<QObject *>();
    QVERIFY(scroll);
    QTRY_VERIFY(qAbs(scroll->property("contentY").toReal() - scroll->property("originY").toReal()) < 2);
}
