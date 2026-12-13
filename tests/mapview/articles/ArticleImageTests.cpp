#include "ArticleImageTest.h"
#include "ArticleImageServer.h"
#include "articles/TravelGuide.h"

#include <QAccessible>
#include <QBuffer>
#include <QImage>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

void ArticleImageTest::displaysArticleImages_data()
{
    QTest::addColumn<QString>("pageName");
    QTest::newRow("travel") << QStringLiteral("travel");
    QTest::newRow("wiki") << QStringLiteral("wiki");
}

void ArticleImageTest::displaysArticleImages()
{
    QFETCH(QString, pageName);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QImage image(120, 80, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray png;
    QBuffer buffer(&png);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&buffer, "PNG"));
    const auto source = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
    ArticleImageServer server(png);
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto uncached = server.imageUrl();
    const QVariantList images{
        QVariantMap{{"source", source}, {"alt", "Loaded article image"}},
        QVariantMap{{"source", uncached}, {"alt", "Fallback alt"}},
        QVariantMap{{"source", QString()}}
    };
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    TravelGuide guide(settings);
    guide.setImageCacheDirectory(directory.filePath(QStringLiteral("cache")));
    guide.setImageFixtureOrigin(server.origin());
    guide.setImageDownloadPolicy(0);
    QVERIFY(guide.cachedArticleImage(uncached).isEmpty());
    QVERIFY(guide.cachedArticleImage(QStringLiteral("https://upload.wikimedia.org/wikipedia/commons/a/a0/Article-test.png")).isEmpty());
    const QVariantMap translation{
        {"title", "Fixture article"}, {"body", "Fixture body"}, {"parent", QString()},
        {"sections", QVariantList{}}, {"links", QVariantList{}},
        {"images", images}, {"imageCount", 3}
    };
    const QVariantMap translations{{"en", translation}};
    const QVariantMap article{
        {"id", "fixture"}, {"languages", QStringList{"en"}}, {"translations", translations},
        {"location", QPointF(7.4, 43.7)}, {"savedTracks", QVariantMap{}}
    };
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("testGuide"), &guide);
    engine.rootContext()->setContextProperty(QStringLiteral("testArticle"), article);
    engine.rootContext()->setContextProperty(QStringLiteral("testTranslations"), translations);
    const QByteArray page = pageName == QStringLiteral("travel")
        ? "TravelArticlePage { anchors.fill: parent; guide: testGuide; article: testArticle }"
        : "WikiArticlePage { anchors.fill: parent; placeName: 'Fixture article'; downloadsAvailable: false; "
          "location: Qt.point(7.4, 43.7); guide: testGuide; Component.onCompleted: showArticle('en', testTranslations) }";
    engine.loadData("import QtQuick\nimport QtQuick.Controls\nimport Osmlin\n"
                    "ApplicationWindow { width: 390; height: 1700; visible: true; " + page + " }",
                    QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/ArticleImageTest.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const auto items = [window](const QString &name) {
        QList<QQuickItem *> matches;
        const auto visit = [&](const auto &self, QQuickItem *parent) -> void {
            for (auto *child : parent->childItems()) {
                if (child->objectName() == name)
                    matches.append(child);
                self(self, child);
            }
        };
        visit(visit, window->contentItem());
        return matches;
    };
    const auto imageName = pageName + QStringLiteral("ArticleImage");
    const auto fallbackName = pageName + QStringLiteral("ImageUnavailable");
    QTRY_COMPARE(items(imageName).size(), 3);
    const auto imageItems = items(imageName);
    const auto labels = items(fallbackName);
    QCOMPARE(labels.size(), 3);
    QTRY_COMPARE(imageItems.at(0)->property("status").toInt(), 1);
    QVERIFY(imageItems.at(0)->height() > 0);
    QVERIFY(!labels.at(0)->isVisible());
    auto *loadedAccessible = QAccessible::queryAccessibleInterface(imageItems.at(0));
    QVERIFY(loadedAccessible);
    QCOMPARE(loadedAccessible->text(QAccessible::Name), QStringLiteral("Loaded article image"));
    for (int i = 1; i < 3; ++i) {
        QTRY_VERIFY(labels.at(i)->isVisible());
        QVERIFY(labels.at(i)->width() > 0);
        QVERIFY(labels.at(i)->height() > 0);
        QCOMPARE(imageItems.at(i)->height(), 0);
        auto *accessible = QAccessible::queryAccessibleInterface(labels.at(i));
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), i == 1
                 ? QStringLiteral("Image unavailable: Fallback alt") : QStringLiteral("Image unavailable"));
    }
    QCOMPARE(server.requestCount(), 0);
    QPointer<QQuickItem> refreshedImage = imageItems.at(1);
    QPointer<QQuickItem> refreshedLabel = labels.at(1);
    QSignalSpy changed(&guide, &TravelGuide::articleImageChanged);
    guide.setImageDownloadPolicy(1);
    QTRY_COMPARE(changed.size(), 1);
    QCOMPARE(changed.constFirst().constFirst().toString(), uncached);
    QCOMPARE(server.requestCount(), 1);
    const auto cached = guide.cachedArticleImage(uncached);
    QVERIFY(cached.isLocalFile());
    QTRY_VERIFY(refreshedImage && refreshedImage->property("status").toInt() == 1);
    QTRY_VERIFY(refreshedImage && refreshedImage->height() > 0);
    QCOMPARE(refreshedImage->property("source").toUrl(), cached);
    QTRY_VERIFY(refreshedLabel && !refreshedLabel->isVisible());
}
