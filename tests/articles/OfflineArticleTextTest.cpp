#include "articles/OfflineArticleText.h"
#include "articles/WikiArticle.h"

#include <QtTest>

class OfflineArticleTextTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesArticleImageSourcesAndRejectsUnsafeImages()
    {
        const auto images = OfflineArticleText::images(QStringLiteral(
            "<p>Text</p><img src=\"data:image/png;base64,aGVsbG8=\" alt=\"Dock\">"
            "<img src=\"https://example.test/remote.png\" alt=\"Remote\">"
            "<img src=\"file:///etc/passwd\" alt=\"Local\">"));
        QCOMPARE(images.size(), 3);
        QCOMPARE(images.at(0).toMap().value(QStringLiteral("source")).toString(),
                 QStringLiteral("data:image/png;base64,aGVsbG8="));
        QCOMPARE(images.at(0).toMap().value(QStringLiteral("alt")).toString(), QStringLiteral("Dock"));
        QCOMPARE(images.at(1).toMap().value(QStringLiteral("source")).toString(),
                 QStringLiteral("https://example.test/remote.png"));
        QVERIFY(images.at(2).toMap().value(QStringLiteral("source")).toString().isEmpty());
        const auto unsafeImages = OfflineArticleText::images(QStringLiteral(
            "<img src=\"data:image/svg+xml;base64,PHN2Zy8+\" alt=\"SVG\">"
            "<img src=\"data:image/png;base64,***\" alt=\"Invalid\">"));
        QCOMPARE(unsafeImages.size(), 2);
        QVERIFY(unsafeImages.at(0).toMap().value(QStringLiteral("source")).toString().isEmpty());
        QVERIFY(unsafeImages.at(1).toMap().value(QStringLiteral("source")).toString().isEmpty());
    }

    void parsesArticleLinksAndResolvesStyledRelativeLinks()
    {
        const auto links = OfflineArticleText::links(
            QStringLiteral("<a href=\"https://example.test/visit\">Visit</a>"
                           "<a href=\"http://example.test/info\">More info</a>"
                           "<a href=\"geo:56.93,24.16?z=14\">Map</a>"
                           "<a href=\"geo:100,200\">Invalid map</a>"
                           "<a href=\"javascript:alert(1)\">unsafe</a>"
                           "<a href=\"intent://example.test\">privileged</a>"
                           "<a href=\"https://user:pass@example.test/private\">credentials</a>"));
        QCOMPARE(links.size(), 3);
        QCOMPARE(links.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("Visit"));
        QCOMPARE(links.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.test/visit"));
        QCOMPARE(links.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("http://example.test/info"));
        QCOMPARE(links.at(2).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("geo:56.93,24.16?z=14"));
        const auto styledLinks = OfflineArticleText::links(
            QStringLiteral("<a href=\"/wiki/Other_Docks\">Other <b>Docks</b></a>"
                           " and <a href=\"/wiki/Other_Docks\">again</a>"),
            QStringLiteral("https://en.wikivoyage.org"));
        QCOMPARE(styledLinks.size(), 2);
        QCOMPARE(styledLinks.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("Other Docks"));
        QCOMPARE(styledLinks.at(0).toMap().value(QStringLiteral("url")).toString(),
                 QStringLiteral("https://en.wikivoyage.org/wiki/Other_Docks"));
    }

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

    void parsesRichArticleOnceIntoOrderedSafeContent()
    {
        const auto parsed = OfflineArticleText::parse(QStringLiteral(
            "<h2>Harbour</h2><p>Before <img src=\"https://example.test/a.png\" alt=\"A\"> "
            "<a href=\"/wiki/Docks\">Old <b>Docks</b></a>"
            "<img src=\"file:///etc/passwd\" alt=\"Local\"></p>"
            "<p><a href=\"/wiki/Docks\">again</a></p>"),
            QStringLiteral("https://en.wikivoyage.org/"));

        QCOMPARE(parsed.plainText, QStringLiteral("Harbour\nBefore  Old Docks\nagain"));
        const QVariantList expectedSections{QVariantMap{
            {QStringLiteral("heading"), QStringLiteral("Harbour")},
            {QStringLiteral("level"), 2},
            {QStringLiteral("body"), QStringLiteral("Before  Old Docks\nagain")}}};
        const QVariantList expectedLinks{
            QVariantMap{{QStringLiteral("text"), QStringLiteral("Old Docks")},
                        {QStringLiteral("url"), QStringLiteral("https://en.wikivoyage.org/wiki/Docks")}},
            QVariantMap{{QStringLiteral("text"), QStringLiteral("again")},
                        {QStringLiteral("url"), QStringLiteral("https://en.wikivoyage.org/wiki/Docks")}}};
        QCOMPARE(parsed.sections, expectedSections);
        QCOMPARE(parsed.links, expectedLinks);
        QCOMPARE(parsed.imageCount, 2);
        const QVariantList expectedImages{
            QVariantMap{{QStringLiteral("source"), QStringLiteral("https://example.test/a.png")},
                        {QStringLiteral("alt"), QStringLiteral("A")}},
            QVariantMap{{QStringLiteral("source"), QString()},
                        {QStringLiteral("alt"), QStringLiteral("Local")}}};
        QCOMPARE(parsed.images, expectedImages);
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

    void enforcesImageSafetyAndSizeBoundaries()
    {
        constexpr qsizetype maximumImageSize = 2 * 1024 * 1024;
        const auto largestEmbedded = QStringLiteral("data:image/png;base64,")
            + QString(maximumImageSize - qsizetype(22), QLatin1Char('A'));
        const auto oversizedEmbedded = largestEmbedded + QLatin1Char('A');
        QVERIFY(OfflineArticleText::isEmbeddedImage(largestEmbedded));
        QVERIFY(!OfflineArticleText::isEmbeddedImage(oversizedEmbedded));
        QVERIFY(!OfflineArticleText::isEmbeddedImage(QStringLiteral("data:image/svg+xml;base64,PHN2Zy8+")));

        const auto remotePrefix = QStringLiteral("https://example.test/");
        const auto largestRemote = remotePrefix
            + QString(maximumImageSize - remotePrefix.size(), QLatin1Char('a'));
        const auto oversizedRemote = largestRemote + QLatin1Char('a');
        const auto unsafeHtml = QStringLiteral(
            "<img src=\"file:///etc/passwd\"><img src=\"data:image/png;base64,%%%\">");
        const auto images = OfflineArticleText::images(
            QStringLiteral("<img src=\"%1\"><img src=\"%2\">%3")
                .arg(largestRemote, oversizedRemote, unsafeHtml));
        QCOMPARE(images.size(), 4);
        QCOMPARE(images.first().toMap().value(QStringLiteral("source")).toString(), largestRemote);
        for (int i = 1; i < images.size(); ++i)
            QVERIFY(images.at(i).toMap().value(QStringLiteral("source")).toString().isEmpty());
        QCOMPARE(OfflineArticleText::imageCount(unsafeHtml), 2);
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

    void fromTagsUsesLanguageSpecificWikiBasesAndOmitsEmptyTranslations()
    {
        const auto article = WikiArticle::fromTags({
            {QStringLiteral("content:en"), QStringLiteral(
                "<h2>Port</h2><a href=\"/wiki/Docks\">Docks</a>")},
            {QStringLiteral("content:fr"), QStringLiteral(
                "<h2>Port</h2><a href=\"/wiki/Quai\">Quai</a>")},
            {QStringLiteral("content:de"), QStringLiteral("<p> \n </p>")},
            {QStringLiteral("content:es"), QStringLiteral("<p>unfinished &amp; readable")},
        }, {}, QStringLiteral("Harbour"), QStringLiteral("fr"));

        QCOMPARE(article.language, QStringLiteral("fr"));
        QCOMPARE(article.translations.size(), 3);
        QCOMPARE(article.translations.value(QStringLiteral("en")).body, QStringLiteral("Port\nDocks"));
        const QVariantList expectedEnglishLinks{
            QVariantMap{{QStringLiteral("text"), QStringLiteral("Docks")},
                        {QStringLiteral("url"), QStringLiteral("https://en.wikipedia.org/wiki/Docks")}}};
        const QVariantList expectedFrenchLinks{
            QVariantMap{{QStringLiteral("text"), QStringLiteral("Quai")},
                        {QStringLiteral("url"), QStringLiteral("https://fr.wikipedia.org/wiki/Quai")}}};
        QCOMPARE(article.translations.value(QStringLiteral("en")).links, expectedEnglishLinks);
        QCOMPARE(article.translations.value(QStringLiteral("fr")).links, expectedFrenchLinks);
        QVERIFY(!article.translations.contains(QStringLiteral("de")));
        QCOMPARE(article.translations.value(QStringLiteral("es")).body,
                 QStringLiteral("unfinished & readable"));
    }

    void extractsOfflineArticleHeadingsAndSafeLinks()
    {
        const auto structured = WikiArticle::fromTags({
            {QStringLiteral("content:en"),
             QStringLiteral("<p>Introduction</p><h2>History</h2><p>See "
                            "<a href=\"https://en.wikipedia.org/wiki/Port\">Port</a> and "
                            "<a href=\"javascript:alert(1)\">unsafe</a>.</p>")}
        }, {}, QStringLiteral("City"), QStringLiteral("en"));
        const auto text = structured.translations.value(QStringLiteral("en"));
        QCOMPARE(text.sections.size(), 2);
        QCOMPARE(text.sections.at(1).toMap().value(QStringLiteral("heading")).toString(), QStringLiteral("History"));
        QCOMPARE(text.links.size(), 1);
        QCOMPARE(text.links.first().toMap().value(QStringLiteral("url")).toString(),
                 QStringLiteral("https://en.wikipedia.org/wiki/Port"));
    }
};

QTEST_APPLESS_MAIN(OfflineArticleTextTest)
#include "OfflineArticleTextTest.moc"
