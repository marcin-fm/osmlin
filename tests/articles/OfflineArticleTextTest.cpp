#include "articles/OfflineArticleText.h"
#include "articles/WikiArticle.h"

#include <QtTest>

class OfflineArticleTextTest : public QObject
{
    Q_OBJECT

private slots:
    void trimsPlainTextWithoutInterpretingMarkupLikeText()
    {
        QCOMPARE(OfflineArticleText::plainText(QStringLiteral("  A < 5 & note  ")),
                 QStringLiteral("A < 5 & note"));
    }

    void extractsTextAcrossHtmlBlocksAndDecodesEntities()
    {
        const auto html = QStringLiteral(
            "<h2>Harbour &amp; town</h2>"
            "<p>First&nbsp;paragraph with <em>emphasis</em>.</p>"
            "<p>Second paragraph &#x2014; already readable.</p>");
        const auto text = OfflineArticleText::plainText(html);

        QVERIFY(text.contains(QStringLiteral("Harbour & town")));
        QVERIFY(text.contains(QStringLiteral("First paragraph with emphasis.")));
        QVERIFY(text.contains(QStringLiteral("Second paragraph — already readable.")));
        QVERIFY(text.indexOf(QStringLiteral("Harbour & town")) < text.indexOf(QStringLiteral("First paragraph")));
        QVERIFY(text.indexOf(QStringLiteral("First paragraph")) < text.indexOf(QStringLiteral("Second paragraph")));
    }

    void dropsNonTextObjectsButKeepsAdjacentArticleText()
    {
        const auto html = QStringLiteral(
            "<p>Before <img src=\"https://example.test/image.jpg\" alt=\"not article text\">"
            " after</p><p>Final sentence.</p>");

        QCOMPARE(OfflineArticleText::plainText(html),
                 QStringLiteral("Before  after\nFinal sentence."));
        QCOMPARE(OfflineArticleText::imageCount(html), 1);
        QCOMPARE(OfflineArticleText::imageCount(QStringLiteral("No image")), 0);
    }

    void trimsEmptyAndMalformedRichTextSafely()
    {
        QCOMPARE(OfflineArticleText::plainText(QStringLiteral(" \n\t ")), QString());
        QCOMPARE(OfflineArticleText::plainText(QStringLiteral("<p>unfinished &amp; readable")),
                 QStringLiteral("unfinished & readable"));
    }

    void resolvesOnlyRelativeArticlePaths()
    {
        const auto html = QStringLiteral(
            "<a href=\"/wiki/Old_Town#History\">Town</a>"
            "<a href=\"//evil.test/wiki/Target\">Other host</a>"
            "<a href=\"/other\">Other path</a>"
            "<a href=\"#section\">Section</a>"
            "<a href=\"javascript:alert(1)\">Unsafe</a>");
        const auto links = OfflineArticleText::links(html, QStringLiteral("https://fr.wikivoyage.org/"));
        QCOMPARE(links.size(), 1);
        QCOMPARE(links.first().toMap().value(QStringLiteral("url")).toString(),
                 QStringLiteral("https://fr.wikivoyage.org/wiki/Old_Town#History"));
        QVERIFY(OfflineArticleText::links(html).isEmpty());
    }

    void preservesStyledLinksAndRejectsUnavailableMedia()
    {
        const auto links = OfflineArticleText::links(QStringLiteral(
            "<a href=\"/wiki/Docks\">Old <b>Docks</b></a> and "
            "<a href=\"/wiki/Docks\">again</a>"), QStringLiteral("https://en.wikivoyage.org/"));
        QCOMPARE(links.size(), 2);
        QCOMPARE(links.first().toMap().value(QStringLiteral("text")).toString(), QStringLiteral("Old Docks"));
        const auto images = OfflineArticleText::images(QStringLiteral(
            "<img src=\"data:image/png;base64,aGVsbG8=\" alt=\"Embedded\">"
            "<img src=\"https://example.test/a.png\" alt=\"Remote\">"
            "<img src=\"file:///etc/passwd\" alt=\"Local\">"
            "<img src=\"data:image/svg+xml;base64,PHN2Zy8+\" alt=\"SVG\">"));
        QCOMPARE(images.size(), 4);
        QVERIFY(!images.first().toMap().value(QStringLiteral("source")).toString().isEmpty());
        QVERIFY(!images.at(1).toMap().value(QStringLiteral("source")).toString().isEmpty());
        for (int i = 2; i < images.size(); ++i)
            QVERIFY(images.at(i).toMap().value(QStringLiteral("source")).toString().isEmpty());
    }

    void selectsOfflineArticleLanguage()
    {
        const QHash<QString, QString> tags{
            {QStringLiteral("content"), QStringLiteral("<p>City &amp; port</p><img src=\"https://example.test/port.png\">")},
            {QStringLiteral("content:fr"), QStringLiteral("Ville et port")},
            {QStringLiteral("content:de"), QStringLiteral("Eine Stadt und ein großer Hafen")},
        };
        const QHash<QString, QString> names{{QStringLiteral("fr"), QStringLiteral("Le Port")}};
        const auto french = WikiArticle::fromTags(tags, names, QStringLiteral("The Port"), QStringLiteral("fr"));
        QCOMPARE(french.language, QStringLiteral("fr"));
        QCOMPARE(french.translations.value(french.language).title, QStringLiteral("Le Port"));
        QCOMPARE(french.translations.value(QStringLiteral("en")).body, QStringLiteral("City & port"));
        const auto fallback = WikiArticle::fromTags(tags, names, {}, QStringLiteral("pt"));
        QCOMPARE(fallback.language, QStringLiteral("en"));
        auto withoutEnglish = tags;
        withoutEnglish.remove(QStringLiteral("content"));
        QCOMPARE(WikiArticle::fromTags(withoutEnglish, names, {}, QStringLiteral("pt")).language, QStringLiteral("de"));
        const QHash<QString, QString> withoutEnglishByLength{
            {QStringLiteral("content:de"), QStringLiteral("Kurz")},
            {QStringLiteral("content:fr"), QStringLiteral("Une description française plus longue")},
        };
        QCOMPARE(WikiArticle::fromTags(withoutEnglishByLength, {}, {}, QStringLiteral("pt")).language,
                 QStringLiteral("fr"));
        QVERIFY(WikiArticle::fromTags({{QStringLiteral("wikipedia"), QStringLiteral("en:City")}}, {}, {}, {})
                    .translations.isEmpty());
    }
};

QTEST_APPLESS_MAIN(OfflineArticleTextTest)
#include "OfflineArticleTextTest.moc"
