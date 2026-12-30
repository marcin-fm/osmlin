#include "PreferencesTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void PreferencesTest::displayLanguageFocusAndResize()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 530}});
    QVERIFY(window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("displayLanguageDialog"));
    QVERIFY(dialog);
    QVERIFY(dialog->setProperty("preferredLocale", QStringLiteral("ar")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->resize(580, 258);
    auto *options = sceneItem(window->contentItem(), QStringLiteral("displayLanguageOptions"));
    auto *arabic = sceneItem(window->contentItem(), QStringLiteral("displayLanguageRadio-ar"));
    QVERIFY(options && arabic);
    const auto fullyVisible = [options](QQuickItem *row) {
        const auto bounds = row->mapRectToItem(options, row->boundingRect());
        return bounds.top() >= -0.5 && bounds.bottom() <= options->height() + 0.5;
    };
    QTRY_VERIFY(options->height() < options->property("contentHeight").toReal());
    QTRY_VERIFY(fullyVisible(arabic));
    QCOMPARE(dialog->property("selectedLocale").toString(), QStringLiteral("ar"));
    const auto isFooter = [](QQuickItem *item) {
        return item && (item->property("text").toString().contains(QStringLiteral("Cancel"))
                        || item->property("text").toString().contains(QStringLiteral("Apply")));
    };
    for (int i = 0; i < 10 && !isFooter(window->activeFocusItem()); ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY(isFooter(window->activeFocusItem()));
    const auto traverse = [&](Qt::Key key, Qt::KeyboardModifiers modifiers) {
        QSet<QString> seen;
        bool footerSeen = false;
        for (int i = 0; i < 10; ++i) {
            QTest::keyClick(window, key, modifiers);
            QCoreApplication::processEvents();
            auto *focused = window->activeFocusItem();
            QVERIFY(focused);
            const auto name = focused->objectName();
            if (name.startsWith(QStringLiteral("displayLanguageRadio-"))) {
                QTRY_VERIFY(fullyVisible(focused));
                seen.insert(name);
            } else if (isFooter(focused)) {
                footerSeen = true;
            }
            QCOMPARE(dialog->property("selectedLocale").toString(), QStringLiteral("ar"));
        }
        QCOMPARE(seen.size(), 5);
        QVERIFY(footerSeen);
    };
    traverse(Qt::Key_Tab, Qt::NoModifier);
    QVERIFY(!QTest::currentTestFailed());
    for (int i = 0; i < 10 && !isFooter(window->activeFocusItem()); ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY(isFooter(window->activeFocusItem()));
    traverse(Qt::Key_Backtab, Qt::ShiftModifier);
    QVERIFY(!QTest::currentTestFailed());
    auto *english = sceneItem(window->contentItem(), QStringLiteral("displayLanguageRadio-en"));
    QVERIFY(english);
    english->forceActiveFocus(Qt::TabFocusReason);
    QTRY_VERIFY(english->hasActiveFocus());
    QTRY_VERIFY(fullyVisible(english));
    QCOMPARE(dialog->property("selectedLocale").toString(), QStringLiteral("ar"));
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(dialog->property("selectedLocale").toString(), QStringLiteral("en"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_COMPARE(dialog->property("selectedLocale").toString(), QStringLiteral("ar"));
    QTRY_VERIFY(fullyVisible(arabic));
}

void PreferencesTest::displayLanguageSwipeLeavesMapStill()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *dialog = window->findChild<QObject *>(QStringLiteral("displayLanguageDialog"));
    auto *drag = window->findChild<QObject *>(QStringLiteral("testMapDragHandler"));
    QVERIFY(map && dialog && drag);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *choice = sceneItem(window->contentItem(), QStringLiteral("displayLanguageRadio-de"));
    QVERIFY(choice && choice->isVisible());
    const auto start = sceneCenter(choice);
    const QPoint end(start.x(), 160);
    auto *touch = QTest::createTouchDevice();
    QSignalSpy dragChanges(drag, SIGNAL(activeChanged()));
    QVERIFY(dragChanges.isValid());
    const auto before = map->center();
    const auto swipe = [&](bool insideDialog) {
        QTest::touchEvent(window, touch).press(0, start, window);
        if (insideDialog)
            QTRY_VERIFY(choice->property("pressed").toBool());
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(20);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
    };
    swipe(true);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(!choice->property("pressed").toBool());
    QVERIFY(dialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(dragChanges.size(), 0);
    QCOMPARE(map->center(), before);
    swipe(false);
    QTRY_VERIFY(!dragChanges.isEmpty());
    QTRY_VERIFY(map->center() != before);
}

static void revealLanguageRow(QQuickWindow *window, QPointingDevice *touch, QQuickItem *scroll,
                              QQuickItem *row, qreal x)
{
    QVERIFY(scroll && row);
    const auto rowInView = [&] {
        return scroll->contains(row->mapToItem(scroll, row->boundingRect().center()));
    };
    const auto start = scroll->mapToScene({x, scroll->height() * 0.8}).toPoint();
    const auto end = scroll->mapToScene({x, scroll->height() * 0.2}).toPoint();
    auto gesture = QTest::touchEvent(window, touch, false);
    for (int attempt = 0; attempt < 8 && !rowInView(); ++attempt) {
        gesture.press(0, start, window).commit();
        for (int step = 1; step <= 6; ++step) {
            QTest::qWait(16);
            gesture.move(0, start + (end - start) * step / 6, window).commit();
        }
        gesture.release(0, end, window).commit();
        QTRY_VERIFY(!scroll->property("moving").toBool());
    }
    QVERIFY2(rowInView(), qPrintable(QStringLiteral("%1: contentY %2, contentHeight %3, height %4, interactive %5")
                                         .arg(scroll->objectName())
                                         .arg(scroll->property("contentY").toReal())
                                         .arg(scroll->property("contentHeight").toReal())
                                         .arg(scroll->height())
                                         .arg(scroll->property("interactive").toBool())));
}

template<class Find, class Tap>
static void openLanguageDialog(QQuickWindow *window, QPointingDevice *touch, QObject *drawer,
                               QObject *dialog, const Find &item, const Tap &tap)
{
    tap(item(QStringLiteral("compactMapMenu")));
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *row = item(QStringLiteral("compactDrawerAction-displayLanguageAction"));
    QVERIFY(row);
    auto *scroll = row->parentItem();
    while (scroll && !scroll->property("contentY").isValid())
        scroll = scroll->parentItem();
    QVERIFY(scroll);
    revealLanguageRow(window, touch, scroll, row, scroll->width() * 0.6);
    QVERIFY(!QTest::currentTestFailed());
    tap(row);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(!drawer->property("visible").toBool());
}

void PreferencesTest::selectsDisplayLanguageWithTouch()
{
    QSettings settings;
    const auto localeKey = QStringLiteral("localization/preferredLocale");
    const auto originalLocale = settings.value(localeKey).toString();
    settings.setFallbacksEnabled(false);
    const auto savedLocale = settings.value(localeKey);
    const auto restoreLocale = qScopeGuard([&] {
        if (savedLocale.isValid())
            settings.setValue(localeKey, savedLocale);
        else
            settings.remove(localeKey);
        settings.sync();
    });
    const auto nextLocale = originalLocale == QStringLiteral("ar") ? QStringLiteral("de") : QStringLiteral("ar");
    QQmlApplicationEngine engine;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings profileSettings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(profileSettings);
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 310},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("displayLanguageDialog"));
    QVERIFY(drawer && dialog);
    QVERIFY(dialog->property("compactLayout").toBool());
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    const auto tap = [&](QQuickItem *control) {
        QVERIFY(control && control->isVisible() && control->isEnabled());
        const auto point = sceneCenter(control);
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto footerButton = [dialog](const QString &label) -> QQuickItem * {
        auto *footer = dialog->property("footer").value<QQuickItem *>();
        if (!footer)
            return nullptr;
        for (auto *button : footer->findChildren<QQuickItem *>()) {
            if (button->property("text").toString().remove(QLatin1Char('&')) == label)
                return button;
        }
        return nullptr;
    };
    QSignalSpy confirmed(dialog, SIGNAL(localeConfirmed(QString)));
    QVERIFY(confirmed.isValid());
    const auto choiceName = QStringLiteral("displayLanguageRadio-") + nextLocale;
    const auto selectChoice = [&](bool firstOpening, bool capture) {
        openLanguageDialog(window, touch, drawer, dialog, item, tap);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_COMPARE(dialog->property("selectedLocale").toString(), originalLocale);
        QTRY_VERIFY(item(choiceName) && item(choiceName)->isVisible());
        auto *options = item(QStringLiteral("displayLanguageOptions"));
        QVERIFY(options);
        auto *content = dialog->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        QTRY_VERIFY(options->height() > 0 && options->property("contentHeight").toReal() > options->height()
                    && content->boundingRect().contains(options->mapRectToItem(content, options->boundingRect())));
        if (capture)
            saveScreenshot(window, QStringLiteral("phone-display-language-initial.png"));
        const auto initialScroll = options->property("contentY").toReal();
        auto *choice = item(choiceName);
        QVERIFY(choice);
        const bool needsScroll = !options->contains(choice->mapToItem(options, choice->boundingRect().center()));
        revealLanguageRow(window, touch, options, choice, 4);
        QVERIFY(!QTest::currentTestFailed());
        if (capture)
            saveScreenshot(window, QStringLiteral("phone-display-language-scrolled.png"));
        if (firstOpening || needsScroll)
            QVERIFY(options->property("contentY").toReal() > initialScroll);
        choice = item(choiceName);
        QVERIFY(choice);
        QSignalSpy clicked(choice, SIGNAL(clicked()));
        QVERIFY(clicked.isValid());
        tap(choice);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_COMPARE(clicked.size(), 1);
        QTRY_COMPARE(dialog->property("selectedLocale").toString(), nextLocale);
    };
    selectChoice(true, true);
    QVERIFY(!QTest::currentTestFailed());
    QCOMPARE(dialog->property("preferredLocale").toString(), originalLocale);
    saveScreenshot(window, QStringLiteral("phone-display-language-staged.png"));
    tap(footerButton(QStringLiteral("Cancel")));
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(confirmed.size(), 0);

    selectChoice(false, false);
    QVERIFY(!QTest::currentTestFailed());
    tap(footerButton(QStringLiteral("Apply")));
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(confirmed.size(), 1);
    QCOMPARE(confirmed.first().first().toString(), nextLocale);
    QTRY_COMPARE(settings.value(localeKey).toString(), nextLocale);
}
