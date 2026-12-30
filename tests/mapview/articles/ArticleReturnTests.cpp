#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "articles/TravelGuide.h"
#include "ArticleImageServer.h"

#include <QBuffer>
#include <QImage>
#include <QNetworkReply>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>

using namespace MapViewTestSupport;

static auto articleItemLookup(QQuickWindow *window)
{
    return [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
}

namespace {
bool hasImageReply(const TravelGuide &guide, const QString &source)
{
    for (const auto *reply : guide.findChildren<QNetworkReply *>()) {
        if (reply->url() == QUrl(source))
            return true;
    }
    return false;
}
}

void MapViewTest::retainsLinkedArticlePosition()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("travel.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);
    QImage fixtureImage(320, 220, QImage::Format_RGB32);
    fixtureImage.fill(Qt::blue);
    QByteArray imageBytes;
    QBuffer imageBuffer(&imageBytes);
    QVERIFY(imageBuffer.open(QIODevice::WriteOnly));
    QVERIFY(fixtureImage.save(&imageBuffer, "PNG"));
    ArticleImageServer server(imageBytes, false, true);
    QVERIFY(server.listen(QHostAddress::LocalHost));
    guide.setImageCacheDirectory(directory.filePath(QStringLiteral("cache")));
    guide.setImageFixtureOrigin(server.origin());
    guide.setImageDownloadPolicy(1);
    QVariantList sections;
    for (int i = 0; i < 24; ++i)
        sections << QVariantMap{{"heading", QStringLiteral("Room %1").arg(i)}, {"level", 2},
                                {"body", QStringLiteral("A small glass sculpture stands among the paper flowers. ").repeated(4)}};
    const auto article = [](const QString &id, const QString &title, const QVariantList &parts,
                            const QVariantList &links, const QString &imageUrl) {
        const QVariantList images = imageUrl.isEmpty() ? QVariantList()
            : QVariantList{QVariantMap{{"source", imageUrl}, {"alt", "Fixture"}}};
        const QVariantMap translation{{"title", title}, {"parent", QString()}, {"sections", parts}, {"links", links},
                                      {"images", images}, {"imageCount", 1}};
        return QVariantMap{{"id", id}, {"title", title}, {"languages", QStringList{"en"}},
                           {"translations", QVariantMap{{"en", translation}}}, {"location", QPointF()}};
    };
    const QVariantMap link{{"text", QStringLiteral("Garden")},
                           {"url", QStringLiteral("https://en.wikivoyage.org/wiki/Glass_Garden")}};
    guide.setSaved(article(QStringLiteral("destination"), QStringLiteral("Glass Garden"), sections, {}, {}), true);
    guide.setSaved(article(QStringLiteral("source"), QStringLiteral("Pocket Guide"), sections, {link}, server.imageUrl()), true);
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
    QTRY_COMPARE(server.requestCount(), 1);
    QVERIFY(layersReady(window));
    auto *layers = window->property("pageStack").value<QObject *>()->property("layers").value<QObject *>();
    auto *source = layers->property("currentItem").value<QObject *>();
    auto *scroll = source->property("flickable").value<QObject *>();
    QVERIFY(scroll);
    for (int attempt = 0; attempt < 2; ++attempt) {
        revealControl(item("travelArticleLink0"));
        QVERIFY(!QTest::currentTestFailed());
        QTest::qWait(300);
        const qreal position = scroll->property("contentY").toReal();
        QVERIFY(position > 0);
        auto *lastSection = sceneItem(qobject_cast<QQuickItem *>(source), QStringLiteral("travelArticleSection23"));
        QVERIFY(lastSection);
        const qreal sectionOffset = lastSection->mapToScene(QPointF()).y()
            - qobject_cast<QQuickItem *>(scroll)->mapToScene(QPointF()).y();
        QVERIFY(CheckedTouch::tapControl(window, touch, item("travelArticleLink0")));
        QTRY_COMPARE(layers->property("depth").toInt(), 4);
        QVERIFY(layersReady(window));
        auto *destination = layers->property("currentItem").value<QObject *>();
        if (attempt == 1) {
            window->resize(390, 960);
            QTRY_COMPARE(window->height(), 960);
        }
        auto *back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
        QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
        QTRY_COMPARE(layers->property("depth").toInt(), 3);
        QVERIFY(layersReady(window));
        QCOMPARE(layers->property("currentItem").value<QObject *>(), source);
        if (attempt == 0) {
            QTRY_VERIFY(qAbs(scroll->property("contentY").toReal() - position) < 2);
        } else {
            QTRY_VERIFY(scroll->property("contentY").toReal() <=
                        scroll->property("originY").toReal() + scroll->property("contentHeight").toReal()
                        - scroll->property("height").toReal() + 1);
            const qreal maximum = scroll->property("originY").toReal()
                + scroll->property("contentHeight").toReal() - scroll->property("height").toReal();
            const qreal clampedOffset = sectionOffset + qMax(qreal(0), position - maximum);
            QTRY_VERIFY(qAbs(lastSection->mapToScene(QPointF()).y()
                            - qobject_cast<QQuickItem *>(scroll)->mapToScene(QPointF()).y()
                            - clampedOffset) < 4);
        }
    }
    window->resize(390, 580);
    QTRY_COMPARE(window->height(), 580);
    auto *mid = sceneItem(qobject_cast<QQuickItem *>(source), QStringLiteral("travelArticleSection10"));
    QVERIFY(mid);
    auto *viewport = qobject_cast<QQuickItem *>(scroll);
    QVERIFY(viewport);
    const qreal midPosition = mid->mapToItem(viewport->property("contentItem").value<QQuickItem *>(),
                                            QPointF()).y() + 10;
    QVERIFY(scroll->setProperty("contentY", midPosition));
    QTest::qWait(100);
    const qreal beforeOffset = mid->mapToScene(QPointF()).y() - viewport->mapToScene(QPointF()).y();
    const auto target = guide.saved().constFirst().toMap();
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target),
                                      Q_ARG(QString, QString()), Q_ARG(QString, QStringLiteral("en"))));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    window->resize(320, 580);
    QTRY_COMPARE(window->width(), 320);
    auto *destination = layers->property("currentItem").value<QObject *>();
    auto *back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(qAbs(mid->mapToScene(QPointF()).y() - viewport->mapToScene(QPointF()).y() - beforeOffset) < 4);
    QVERIFY(scroll->property("contentY").toReal() > 0);
    server.release();
    auto *image = item("travelArticleImage");
    QVERIFY(image);
    QTRY_COMPARE(image->property("status").toInt(), 1);
    QTest::qWait(300);
    QTRY_VERIFY(qAbs(mid->mapToScene(QPointF()).y() - viewport->mapToScene(QPointF()).y() - beforeOffset) < 4);

    // A real drag after returning must cancel the pending correction before a later image arrives.
    ArticleImageServer laterServer(imageBytes, false, true);
    QVERIFY(laterServer.listen(QHostAddress::LocalHost));
    guide.setImageFixtureOrigin(laterServer.origin());
    const auto later = article(QStringLiteral("later"), QStringLiteral("Later"), sections, {}, laterServer.imageUrl());
    QVERIFY(source->setProperty("article", later));
    QTRY_COMPARE(laterServer.requestCount(), 1);
    const qreal laterPosition = mid->mapToItem(viewport->property("contentItem").value<QQuickItem *>(),
                                               QPointF()).y() + 10;
    QVERIFY(scroll->setProperty("contentY", laterPosition));
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target),
                                      Q_ARG(QString, QString()), Q_ARG(QString, QStringLiteral("en"))));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    destination = layers->property("currentItem").value<QObject *>();
    back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(source->property("linkedPositionToRestore").isValid()
                && !source->property("linkedPositionToRestore").isNull());
    const QPoint start = viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() * .7)).toPoint();
    const QPoint end = viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() * .3)).toPoint();
    QTest::touchEvent(window, touch).press(0, start, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
    }
    QTest::touchEvent(window, touch).release(0, end, window);
    QTRY_VERIFY(!source->property("linkedPositionToRestore").isValid()
                || source->property("linkedPositionToRestore").isNull());
    QTRY_VERIFY(!scroll->property("moving").toBool());
    const qreal manuallyScrolled = scroll->property("contentY").toReal();
    QVERIFY(qAbs(manuallyScrolled - laterPosition) > 10);
    laterServer.release();
    QTRY_VERIFY(!hasImageReply(guide, laterServer.imageUrl()));
    QTest::qWait(500);
    QVERIFY(qAbs(scroll->property("contentY").toReal() - manuallyScrolled) < 4);

    // Failed media settles the one-shot correction without a later jump.
    ArticleImageServer errorServer(imageBytes, false, true);
    QVERIFY(errorServer.listen(QHostAddress::LocalHost));
    guide.setImageFixtureOrigin(errorServer.origin());
    const auto failing = article(QStringLiteral("failing"), QStringLiteral("Failing"), sections, {}, errorServer.imageUrl());
    QVERIFY(source->setProperty("article", failing));
    QTRY_COMPARE(errorServer.requestCount(), 1);
    QVERIFY(scroll->setProperty("contentY", mid->mapToItem(
        viewport->property("contentItem").value<QQuickItem *>(), QPointF()).y() + 10));
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target),
                                      Q_ARG(QString, QString()), Q_ARG(QString, QStringLiteral("en"))));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    destination = layers->property("currentItem").value<QObject *>();
    back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(source->property("linkedPositionToRestore").isValid()
                && !source->property("linkedPositionToRestore").isNull());
    const qreal beforeError = scroll->property("contentY").toReal();
    errorServer.release(true);
    QTRY_VERIFY(!hasImageReply(guide, errorServer.imageUrl()));
    QTRY_VERIFY(!source->property("linkedPositionToRestore").isValid()
                || source->property("linkedPositionToRestore").isNull());
    QTest::qWait(500);
    QVERIFY(qAbs(scroll->property("contentY").toReal() - beforeError) < 4);

    // Leaving again while an image is pending cancels the previous correction.
    ArticleImageServer awayServer(imageBytes, false, true);
    QVERIFY(awayServer.listen(QHostAddress::LocalHost));
    guide.setImageFixtureOrigin(awayServer.origin());
    const auto away = article(QStringLiteral("away"), QStringLiteral("Away"), sections, {}, awayServer.imageUrl());
    QVERIFY(source->setProperty("article", away));
    QTRY_COMPARE(awayServer.requestCount(), 1);
    QVERIFY(scroll->setProperty("contentY", mid->mapToItem(
        viewport->property("contentItem").value<QQuickItem *>(), QPointF()).y() + 10));
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target),
                                      Q_ARG(QString, QString()), Q_ARG(QString, QStringLiteral("en"))));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    destination = layers->property("currentItem").value<QObject *>();
    back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(source->property("linkedPositionToRestore").isValid()
                && !source->property("linkedPositionToRestore").isNull());
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target),
                                      Q_ARG(QString, QString()), Q_ARG(QString, QStringLiteral("en"))));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(!source->property("linkedPositionToRestore").isValid()
                || source->property("linkedPositionToRestore").isNull());
    awayServer.release();
    QTRY_VERIFY(!hasImageReply(guide, awayServer.imageUrl()));
    QCOMPARE(layers->property("depth").toInt(), 4);
    destination = layers->property("currentItem").value<QObject *>();
    back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QCOMPARE(layers->property("currentItem").value<QObject *>(), source);

    // Wheel input must also cancel the pending correction before media settles.
    ArticleImageServer wheelServer(imageBytes, false, true);
    QVERIFY(wheelServer.listen(QHostAddress::LocalHost));
    guide.setImageFixtureOrigin(wheelServer.origin());
    const auto wheelArticle = article(QStringLiteral("wheel"), QStringLiteral("Wheel"), sections, {}, wheelServer.imageUrl());
    QVERIFY(source->setProperty("article", wheelArticle));
    QTRY_COMPARE(wheelServer.requestCount(), 1);
    QVERIFY(scroll->setProperty("contentY", mid->mapToItem(
        viewport->property("contentItem").value<QQuickItem *>(), QPointF()).y() + 10));
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target),
                                      Q_ARG(QString, QString()), Q_ARG(QString, QStringLiteral("en"))));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    destination = layers->property("currentItem").value<QObject *>();
    back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(source->property("linkedPositionToRestore").isValid()
                && !source->property("linkedPositionToRestore").isNull());
    const qreal beforeWheel = scroll->property("contentY").toReal();
    const QPointF wheelPoint = viewport->mapToScene(QPointF(viewport->width() * .7, viewport->height() * .7));
    // The first synthetic event may only prime delivery in this test harness.
    for (int step = 0; step < 2; ++step) {
        QWheelEvent wheel(wheelPoint, window->mapToGlobal(wheelPoint.toPoint()), QPoint(), QPoint(0, -120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QTest::qWait(500);
    }
    QTRY_VERIFY(qAbs(scroll->property("contentY").toReal() - beforeWheel) > 1);
    QTRY_VERIFY(!source->property("linkedPositionToRestore").isValid()
                || source->property("linkedPositionToRestore").isNull());
    QTRY_VERIFY(!scroll->property("moving").toBool());
    const qreal wheelPosition = scroll->property("contentY").toReal();
    wheelServer.release();
    QTRY_VERIFY(!hasImageReply(guide, wheelServer.imageUrl()));
    QTest::qWait(500);
    QVERIFY(qAbs(scroll->property("contentY").toReal() - wheelPosition) < 4);

    // No image means restoration completes immediately and does not remain armed.
    const auto noImage = article(QStringLiteral("no-image"), QStringLiteral("No image"), sections, {}, {});
    QVERIFY(source->setProperty("article", noImage));
    QTRY_VERIFY(!item("travelArticleImage"));
    QTRY_VERIFY(mid->height() > 0);
    auto contentTop = [&] {
        return mid->mapToItem(viewport->property("contentItem").value<QQuickItem *>(), QPointF()).y();
    };
    qreal previousTop = contentTop();
    int stableSamples = 0;
    for (int attempt = 0; attempt < 40 && stableSamples < 3; ++attempt) {
        QTest::qWait(25);
        const qreal top = contentTop();
        stableSamples = qAbs(top - previousTop) < 0.1 ? stableSamples + 1 : 0;
        previousTop = top;
    }
    QCOMPARE(stableSamples, 3);
    QVERIFY(scroll->setProperty("contentY", mid->mapToItem(
        viewport->property("contentItem").value<QQuickItem *>(), QPointF()).y() + 10));
    const qreal noImagePosition = scroll->property("contentY").toReal();
    QVERIFY(noImagePosition > 0);
    QVERIFY(QMetaObject::invokeMethod(source, "linkedArticleRequested", Q_ARG(QVariant, target),
                                      Q_ARG(QString, QString()), Q_ARG(QString, QStringLiteral("en"))));
    QTRY_COMPARE(layers->property("depth").toInt(), 4);
    QVERIFY(layersReady(window));
    destination = layers->property("currentItem").value<QObject *>();
    back = destination->findChild<QObject *>(QStringLiteral("closeTravelArticle"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 3);
    QVERIFY(layersReady(window));
    QTRY_VERIFY(qAbs(scroll->property("contentY").toReal() - noImagePosition) < 4);
    QTRY_VERIFY(!source->property("linkedPositionToRestore").isValid()
                || source->property("linkedPositionToRestore").isNull());

}
