#include <QGuiApplication>
#include <QLocale>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTranslator>
#include <cstdio>
#include "settings/InterfaceLocale.h"
#include "search/HistoryPoiCategoryTitle.h"

static bool checkMainMessages()
{
    for (const auto *message : {"Configure map", "My Places", "Plan a route", "Directions", "Dashboard",
                                "Offline maps", "Trip recording", "Weather", "Travel guides",
                                "Plugins", "Help", "Data storage", "AIS receiver", "Vehicle metrics",
                                "External sensors", "Navigation information", "Parking position",
                                "Sky map", "Backup and restore", "Audio/video notes",
                                "OpenStreetMap notes", "OpenStreetMap edits", "App profiles",
                                "Map markers", "Display language", "System default", "User profile", "OsmAnd profile",
                                "Manually rotated", "Movement direction", "Compass direction", "North is up",
                                "Translations are incomplete. Untranslated text appears in English.",
                                "Restart osmlin to apply the display language."}) {
        if (QCoreApplication::translate("Main", message) == QString::fromLatin1(message)) {
            std::fprintf(stderr, "Missing Main translation: %s\n", message);
            return false;
        }
    }
    return true;
}

static bool checkStartupMessages()
{
    for (const auto *message : {"Default profile", "Last used",
                                "Select the profile that will be used on application start.",
                                "Default profile: %1"}) {
        const auto translated = QCoreApplication::translate("ProfilesPage", message);
        if (translated == QString::fromLatin1(message)
            || (QString::fromLatin1(message).contains(QStringLiteral("%1"))
                && !translated.contains(QStringLiteral("%1"))))
            return false;
    }
    return true;
}

static bool checkOrientationMessages()
{
    for (const auto *message : {"Rotate map to:",
                                "Double tap the compass button to switch the map orientation mode."}) {
        if (QCoreApplication::translate("ProfilesPage", message) == QString::fromLatin1(message)) {
            std::fprintf(stderr, "Missing ProfilesPage translation: %s\n", message);
            return false;
        }
    }
    return true;
}

static bool checkShareMessages()
{
    for (const auto *message : {"Share location", "Copy message", "Copy name", "Copy address",
                                "Copy coordinates", "Copy opening hours", "Copy geo link", "Copy map link"}) {
        if (QCoreApplication::translate("PlacePanel", message) == QString::fromLatin1(message)) {
            std::fprintf(stderr, "Missing PlacePanel translation: %s\n", message);
            return false;
        }
    }
    return true;
}

static bool checkImageryMessages()
{
    for (const auto *message : {"Street-level imagery", "Find contributor", "From date",
                                "Through date", "Previous month", "Next month",
                                "Apply filters", "Clear tile cache"}) {
        if (QCoreApplication::translate("MapillarySettingsDialog", message) == QString::fromLatin1(message)) {
            std::fprintf(stderr, "Missing MapillarySettingsDialog translation: %s\n", message);
            return false;
        }
    }
    return true;
}

static bool checkRoutePanelMessages()
{
    for (const auto *message : {"Next maneuver: %1", "Next maneuver: %1, %2",
                                "Following maneuver: %1", "Following maneuver: %1, %2",
                                "Resume saved navigation?", "You have arrived."}) {
        const auto source = QString::fromLatin1(message);
        const auto translated = QCoreApplication::translate("RoutePanel", message);
        if (translated == source
            || (source.contains(QStringLiteral("%1")) && !translated.contains(QStringLiteral("%1")))
            || (source.contains(QStringLiteral("%2"))
                && !translated.contains(QStringLiteral("%2")))) {
            std::fprintf(stderr, "Missing or incomplete RoutePanel translation: %s\n", message);
            return false;
        }
    }
    return true;
}

static bool checkMeasurementSummary(const QLocale &locale)
{
    const auto one = QCoreApplication::translate("MeasureRoutePanel", "%1 · 1 point");
    const auto plural = [](int count) {
        return QCoreApplication::translate("MeasureRoutePanel", "%1 · %Ln points", nullptr, count);
    };
    switch (locale.language()) {
    case QLocale::French:
        return one == QStringLiteral("%1 · 1 point") && plural(0) == QStringLiteral("%1 · 0 point")
            && plural(2) == QStringLiteral("%1 · 2 points");
    case QLocale::German:
        return one == QStringLiteral("%1 · 1 Punkt") && plural(0) == QStringLiteral("%1 · 0 Punkte")
            && plural(2) == QStringLiteral("%1 · 2 Punkte");
    case QLocale::Arabic:
        return one == QStringLiteral("%1 · نقطة واحدة") && plural(0) == QStringLiteral("%1 · ٠ نقطة")
            && plural(2) == QStringLiteral("%1 · نقطتان") && plural(3) == QStringLiteral("%1 · ٣ نقاط")
            && plural(11) == QStringLiteral("%1 · ١١ نقطة") && plural(100) == QStringLiteral("%1 · ١٠٠ نقطة");
    default:
        return false;
    }
}

static bool checkBatchMessages(const QLocale &locale)
{
    const auto oneProcessed = QCoreApplication::translate("OfflineMapsPage", "1 map processed.");
    const auto processed = [](int count) {
        return QCoreApplication::translate("OfflineMapsPage", "%Ln maps processed.", nullptr, count);
    };
    const auto oneDeleted = QCoreApplication::translate("OfflineMapsPage", "Permanently delete 1 selected map?");
    const auto deleted = [](int count) {
        return QCoreApplication::translate("OfflineMapsPage", "Permanently delete %Ln selected maps?", nullptr, count);
    };
    switch (locale.language()) {
    case QLocale::French:
        return oneProcessed == QStringLiteral("1 carte traitée.") && processed(2) == QStringLiteral("2 cartes traitées.")
            && oneDeleted == QStringLiteral("Supprimer définitivement 1 carte sélectionnée ?")
            && deleted(2) == QStringLiteral("Supprimer définitivement 2 cartes sélectionnées ?");
    case QLocale::German:
        return oneProcessed == QStringLiteral("1 Karte verarbeitet.") && processed(2) == QStringLiteral("2 Karten verarbeitet.")
            && oneDeleted == QStringLiteral("1 ausgewählte Karte dauerhaft löschen?")
            && deleted(2) == QStringLiteral("2 ausgewählte Karten dauerhaft löschen?");
    case QLocale::Arabic:
        return oneProcessed == QStringLiteral("عُولجت خريطة واحدة.") && processed(2) == QStringLiteral("عُولجت خريطتان.")
            && processed(3) == QStringLiteral("عُولجت ٣ خرائط.")
            && oneDeleted == QStringLiteral("هل تريد حذف الخريطة المحددة نهائيًا؟")
            && deleted(2) == QStringLiteral("هل تريد حذف الخريطتين المحددتين نهائيًا؟")
            && deleted(3) == QStringLiteral("هل تريد حذف ٣ خرائط محددة نهائيًا؟");
    default:
        return false;
    }
}

static bool checkMarkerMessages(const QLocale &locale, const QObject *object)
{
    const char *sources[] = {"Restore marker %1", "Mark %1 as passed", "Actions for marker %1"};
    const QStringList expected = locale.language() == QLocale::French
        ? QStringList{QStringLiteral("Rétablir le marqueur %1"), QStringLiteral("Marquer %1 comme atteint"),
                      QStringLiteral("Actions pour le marqueur %1")}
        : locale.language() == QLocale::German
        ? QStringList{QStringLiteral("Markierung %1 wiederherstellen"), QStringLiteral("%1 als erreicht markieren"),
                      QStringLiteral("Aktionen für Markierung %1")}
        : locale.language() == QLocale::Arabic
        ? QStringList{QStringLiteral("استعادة العلامة %1"), QStringLiteral("تحديد %1 كمُجتازة"),
                      QStringLiteral("إجراءات العلامة %1")} : QStringList{};
    if (expected.size() != 3)
        return false;
    for (int i = 0; i < 3; ++i) {
        const auto translated = QCoreApplication::translate("MapMarkersPage", sources[i]);
        if (translated != expected[i] || translated.count(QStringLiteral("%1")) != 1
            || translated.arg(QStringLiteral("Same (1)")) == translated.arg(QStringLiteral("Same (2)"))) {
            std::fprintf(stderr, "Missing or incomplete MapMarkersPage translation: %s\n", sources[i]);
            return false;
        }
    }
    return object->property("marker").toString() == expected[0].arg(QStringLiteral("Same (1)"));
}

static bool checkPlaceMarkerMessages(const QLocale &locale)
{
    const char *sources[] = {"Passed", "Restore", "Mark as passed", "Restore marker"};
    const QStringList expected = locale.language() == QLocale::French
        ? QStringList{QStringLiteral("Atteint"), QStringLiteral("Rétablir"),
                      QStringLiteral("Marquer comme atteint"), QStringLiteral("Rétablir le marqueur")}
        : locale.language() == QLocale::German
        ? QStringList{QStringLiteral("Erreicht"), QStringLiteral("Wiederherstellen"),
                      QStringLiteral("Als erreicht markieren"), QStringLiteral("Markierung wiederherstellen")}
        : locale.language() == QLocale::Arabic
        ? QStringList{QStringLiteral("مُجتازة"), QStringLiteral("استعادة"),
                      QStringLiteral("تحديد العلامة كمُجتازة"), QStringLiteral("استعادة العلامة")}
        : QStringList{};
    if (expected.size() != 4)
        return false;
    for (int i = 0; i < 4; ++i) {
        if (QCoreApplication::translate("PlacePanel", sources[i]) != expected[i]) {
            std::fprintf(stderr, "Incorrect PlacePanel translation: %s\n", sources[i]);
            return false;
        }
    }
    return true;
}

static bool checkTrackResultCounts(const QLocale &locale)
{
    const auto count = [](int n) {
        return QCoreApplication::translate("TracksPage", "%Ln results", nullptr, n);
    };
    switch (locale.language()) {
    case QLocale::French:
        return count(0) == QStringLiteral("0 résultat") && count(1) == QStringLiteral("1 résultat")
            && count(2) == QStringLiteral("2 résultats") && count(1234).contains(locale.toString(1234));
    case QLocale::German:
        return count(0) == QStringLiteral("0 Ergebnisse") && count(1) == QStringLiteral("1 Ergebnis")
            && count(2) == QStringLiteral("2 Ergebnisse") && count(1234).contains(locale.toString(1234));
    case QLocale::Arabic:
        return count(0) == QStringLiteral("لا توجد نتائج") && count(1) == QStringLiteral("نتيجة واحدة")
            && count(2) == QStringLiteral("نتيجتان") && count(3) == QStringLiteral("٣ نتائج")
            && count(11) == QStringLiteral("١١ نتيجة") && count(100) == QStringLiteral("١٠٠ نتيجة")
            && count(1234).contains(locale.toString(1234));
    default:
        return false;
    }
}

static bool checkRegionMessages(const QTranslator &translator)
{
    for (const auto *message : {"Download data to browse maps by region.", "Download region data",
                                "Region data file", "Downloading region data…"}) {
        if (translator.translate("RegionDataPrompt", message).isEmpty()) {
            std::fprintf(stderr, "Missing RegionDataPrompt translation: %s\n", message);
            return false;
        }
    }
    return translator.translate("RegionDataPrompt", "Region data download failed: %1").count(QStringLiteral("%1")) == 1;
}

static bool checkFavoriteCounts(const QLocale &locale)
{
    const auto one = QCoreApplication::translate("FavoritesPage", "1 favorite");
    const auto two = QCoreApplication::translate("FavoritesPage", "%Ln favorites", nullptr, 2);
    const auto prompt = QCoreApplication::translate("FavoritesPage", "Remove 1 favorite from “%1”?");
    const auto many = QCoreApplication::translate("FavoritesPage", "Remove %Ln favorites from “%1”?", nullptr, 3);
    switch (locale.language()) {
    case QLocale::French:
        return one == QStringLiteral("1 favori") && two == QStringLiteral("2 favoris")
            && prompt == QStringLiteral("Supprimer 1 favori de « %1 » ?")
            && many == QStringLiteral("Supprimer 3 favoris de « %1 » ?");
    case QLocale::German:
        return one == QStringLiteral("1 Favorit") && two == QStringLiteral("2 Favoriten")
            && prompt == QStringLiteral("1 Favoriten aus „%1“ entfernen?")
            && many == QStringLiteral("3 Favoriten aus „%1“ entfernen?");
    case QLocale::Arabic:
        return one == QStringLiteral("مكان مفضل واحد") && two == QStringLiteral("مكانان مفضلان")
            && prompt == QStringLiteral("هل تريد إزالة مكان مفضل واحد من «%1»؟")
            && many == QStringLiteral("هل تريد إزالة ٣ أماكن مفضلة من «%1»؟");
    default:
        return false;
    }
}

static bool checkProfileUnitMessages(const QTranslator &translator, const QLocale &locale)
{
    for (const auto *message : {"Length", "Altitude", "Speed", "Units of length:",
             "Units of altitude:", "Speed units:", "Kilometers and meters", "Miles and feet",
             "Miles and meters", "Miles and yards", "Nautical miles and meters",
             "Nautical miles and feet", "Kilometers per hour", "Miles per hour",
             "Meters per second", "Minutes per mile", "Minutes per kilometer", "Knots",
             "Meters", "Feet", "Cancel", "Apply"}) {
        if (translator.translate("ProfilesPage", message).isEmpty()) {
            std::fprintf(stderr, "Missing ProfilesPage translation: %s\n", message);
            return false;
        }
    }
    const auto mixedUnit = QCoreApplication::translate("ProfilesPage", "Miles and meters");
    const auto language = locale.language();
    return (language == QLocale::French && mixedUnit == QStringLiteral("Milles/mètres"))
        || (language == QLocale::German && mixedUnit == QStringLiteral("Meilen/Meter"))
        || (language == QLocale::Arabic && mixedUnit == QStringLiteral("ميل ، م"));
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc != 3)
        return 2;
    const QLocale locale(QString::fromLocal8Bit(argv[1]));
    if (interfaceLocale(QString(), locale).name() != locale.name()
        || interfaceLocale(QStringLiteral("not-a-locale"), locale).name() != locale.name()
        || interfaceLocale(QStringLiteral("fr"), locale).language() != QLocale::French
        || interfaceLocale(QStringLiteral("ar"), locale).textDirection() != Qt::RightToLeft
        || interfaceLocale(QStringLiteral("en"), locale).textDirection() != Qt::LeftToRight
        || !interfaceLocale(QStringLiteral("de"), locale).toString(1.5, 'f', 1).contains(QLatin1Char(',')))
        return 5;
    QLocale::setDefault(locale);
    app.setLayoutDirection(locale.textDirection());
    const bool categoryFallback = historyPoiCategoryTitle(QStringLiteral("sustenance")) == QStringLiteral("Food")
        && historyPoiCategoryTitle(QStringLiteral("osmand_amenity_UNKNOWN_NAME")) == QStringLiteral("Unknown name")
        && historyPoiCategoryTitle(QStringLiteral("x")) == QStringLiteral("x")
        && historyPoiCategoryTitle(QString()).isEmpty();
    QTranslator translator;
    if (!translator.load(locale, QStringLiteral("osmlin"), QStringLiteral("_"), QString::fromLocal8Bit(argv[2])))
        return 3;
    app.installTranslator(&translator);
    if (!checkTrackResultCounts(locale)) {
        std::fprintf(stderr, "Incorrect TracksPage result counts for %s\n", argv[1]);
        return 1;
    }
    if (!checkRegionMessages(translator))
        return 1;
    if (!checkMeasurementSummary(locale)) {
        std::fprintf(stderr, "Incorrect MeasureRoutePanel point count for %s\n", argv[1]);
        return 1;
    }
    const QString food = historyPoiCategoryTitle(QStringLiteral("sustenance"));
    const QString store = historyPoiCategoryTitle(QStringLiteral("shop"));
    const bool categoryTranslated = locale.language() == QLocale::French
        ? food == QStringLiteral("Restauration") && store == QStringLiteral("Commerce")
        : locale.language() == QLocale::German
        ? food == QStringLiteral("Gastronomie") && store == QStringLiteral("Geschäft")
        : locale.language() == QLocale::Arabic
        ? food == QStringLiteral("المواد الغذائية") && store == QStringLiteral("متجر") : false;
    app.removeTranslator(&translator);
    const bool categoryRestored = historyPoiCategoryTitle(QStringLiteral("sustenance")) == QStringLiteral("Food")
        && historyPoiCategoryTitle(QStringLiteral("shop")) == QStringLiteral("Store");
    app.installTranslator(&translator);
    if (!checkFavoriteCounts(locale)) {
        std::fprintf(stderr, "Incorrect FavoritesPage counts for %s\n", argv[1]);
        return 1;
    }
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nQtObject { property string text: qsTranslate(\"Main\", \"Search\");"
                      " property string count: qsTranslate(\"RecordingDialog\", \"%Ln points recorded\", \"\", 2);"
                      " property string marker: qsTranslate(\"MapMarkersPage\", \"Restore marker %1\").arg(\"Same (1)\") }", QUrl());
    QObject *object = component.create();
    if (!object) {
        std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
        return 4;
    }
    const auto text = object->property("text").toString();
    const auto count = object->property("count").toString();
    const auto zero = QCoreApplication::translate("RecordingDialog", "%Ln points recorded", nullptr, 0);
    const auto one = QCoreApplication::translate("RecordingDialog", "1 point recorded");
    const auto three = QCoreApplication::translate("RecordingDialog", "%Ln points recorded", nullptr, 3);
    const bool recordingMessages = locale.language() == QLocale::French
        ? zero == QStringLiteral("0 point enregistré") && one == QStringLiteral("1 point enregistré")
            && count == QStringLiteral("2 points enregistrés") && three == QStringLiteral("3 points enregistrés")
        : locale.language() == QLocale::German
        ? zero == QStringLiteral("0 Punkte aufgezeichnet") && one == QStringLiteral("1 Punkt aufgezeichnet")
            && count == QStringLiteral("2 Punkte aufgezeichnet") && three == QStringLiteral("3 Punkte aufgezeichnet")
        : locale.language() == QLocale::Arabic
        && zero == QStringLiteral("لم تُسجّل أي نقطة") && one == QStringLiteral("سُجّلت نقطة واحدة")
        && count == QStringLiteral("سُجّلت نقطتان") && three == QStringLiteral("سُجّلت ٣ نقاط");
    const bool fallback = QCoreApplication::translate("Main", "Not translated") == QStringLiteral("Not translated");
    const bool batchMessages = checkBatchMessages(locale);
    const bool mainMessages = checkMainMessages();
    const bool startupMessages = checkStartupMessages();
    const bool orientationMessages = checkOrientationMessages();
    const bool shareMessages = checkShareMessages();
    const bool imageryMessages = checkImageryMessages();
    const bool routePanelMessages = checkRoutePanelMessages();
    const bool markerMessages = checkMarkerMessages(locale, object);
    const auto trackFilters = QCoreApplication::translate(
        "TracksPage", "Track files (*.gpx *.GPX *.kml *.KML *.kmz *.KMZ)");
    const auto openNow = QCoreApplication::translate("PluginPoiTokens", "Open now");
    const auto openAlways = QCoreApplication::translate("PluginPoiTokens", "Open 24/7");
    const bool pluginTokens = locale.language() == QLocale::French
        ? openNow == QStringLiteral("Ouvert") && openAlways == QStringLiteral("Ouvert 24/7")
        : locale.language() == QLocale::German
        ? openNow == QStringLiteral("Jetzt offen") && openAlways == QStringLiteral("24/7 geöffnet")
        : locale.language() == QLocale::Arabic
        ? openNow == QStringLiteral("مفتوح الآن") && openAlways == QStringLiteral("مفتوح 7/24") : false;
    const bool trackFilterTranslated = !trackFilters.startsWith(QStringLiteral("Track files"))
        && trackFilters.endsWith(QStringLiteral("(*.gpx *.GPX *.kml *.KML *.kmz *.KMZ)"));
    const bool profileUnitMessages = checkProfileUnitMessages(translator, locale);
    const bool ok = categoryFallback && categoryTranslated && categoryRestored && fallback && text != QStringLiteral("Search") && recordingMessages
        && batchMessages && mainMessages && startupMessages && shareMessages && imageryMessages && routePanelMessages
        && markerMessages && checkPlaceMarkerMessages(locale) && orientationMessages && trackFilterTranslated && pluginTokens && profileUnitMessages
        && (locale.textDirection() != Qt::RightToLeft || QGuiApplication::layoutDirection() == Qt::RightToLeft);
    std::printf("%s: %s / %s / %s\n", argv[1], qPrintable(text), qPrintable(count),
                QGuiApplication::layoutDirection() == Qt::RightToLeft ? "RTL" : "LTR");
    delete object;
    return ok ? 0 : 1;
}
