#include "NavigationSpeech.h"

#include "desktop/ScreenWake.h"
#include "map/MapView.h"
#include "routing/NavigationInfo.h"
#include "routing/RoutePlanner.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QLocale>
#include <QTextToSpeech>

namespace {

std::unique_ptr<QTextToSpeech> navigationSpeech(const QString &provider)
{
    const auto engines = QTextToSpeech::availableEngines();
    if (provider != QStringLiteral("auto")) {
        if (!engines.contains(provider))
            return {};
        auto engine = std::make_unique<QTextToSpeech>(provider);
        return engine->state() == QTextToSpeech::Error ? nullptr : std::move(engine);
    }
    for (const auto &name : {QStringLiteral("speechd"), QStringLiteral("flite")}) {
        if (!engines.contains(name))
            continue;
        auto engine = std::make_unique<QTextToSpeech>(name);
        if (engine->state() != QTextToSpeech::Error)
            return engine;
    }
    return {};
}

}

NavigationSpeech::NavigationSpeech(const QString &mapsDirectory, QObject *parent)
    : QObject(parent), m_recordedVoice(mapsDirectory)
{
}

NavigationSpeech::~NavigationSpeech() = default;

void NavigationSpeech::attach(RoutePlanner *planner, NavigationInfo *navigationInfo,
                              ApplicationProfiles *profiles, ScreenWake *screenWake, MapView *map)
{
    m_planner = planner;
    m_navigationInfo = navigationInfo;
    m_profiles = profiles;
    m_screenWake = screenWake;
    m_map = map;
}

void NavigationSpeech::refreshProviders()
{
    auto providers = QTextToSpeech::availableEngines();
    for (const auto &name : m_recordedVoice.providers())
        providers.append(QStringLiteral("recorded:") + name);
    m_planner->setAvailableVoiceEngines(providers);
}

void NavigationSpeech::connectSignals(QObject *context)
{
    const auto speakSignal = [this](const QString &text) { speak(text); };
    QObject::connect(m_planner, &RoutePlanner::speak, context, [this](const QString &text) {
        if (!text.isEmpty() && m_planner->guiding())
            m_screenWake->instruction();
        const auto render = m_planner->maneuverRenderer();
        if (!render) {
            speak(text);
            return;
        }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if (QAccessible::isActive()) {
            speak(render(QLocale().name()));
            return;
        }
#endif
        if (!m_speechInitialized) {
            m_speech = navigationSpeech(m_planner->voiceProvider());
            m_speechInitialized = true;
        }
        speak(render(m_speech && m_speech->state() != QTextToSpeech::Error
                         ? m_speech->locale().name() : QLocale().name()));
    });
    QObject::connect(m_planner, &RoutePlanner::speakCommands, context,
                     [this, speakSignal](const QString &text, const QVariantList &commands) {
        if (!text.isEmpty() && m_planner->guiding())
            m_screenWake->instruction();
        bool accessible = false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        accessible = QAccessible::isActive();
#endif
        const auto render = m_planner->maneuverRenderer();
        if (!render) {
            m_recordedVoice.dispatchCommandsOrSpeak(m_planner->voiceProvider(), m_planner->voiceMuted(), accessible,
                                                    m_profiles->distanceUnit(), commands, text, speakSignal);
            return;
        }
        const auto renderForOutput = [this, render] {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
            if (QAccessible::isActive())
                return render(QLocale().name());
#endif
            if (!m_speechInitialized) {
                const auto provider = m_planner->voiceProvider();
                m_speech = navigationSpeech(provider.startsWith(QLatin1String("recorded:"))
                                                ? QStringLiteral("auto") : provider);
                m_speechInitialized = true;
            }
            return render(m_speech && m_speech->state() != QTextToSpeech::Error
                              ? m_speech->locale().name() : QLocale().name());
        };
        m_recordedVoice.dispatchCommandsOrSpeak(m_planner->voiceProvider(), m_planner->voiceMuted(), accessible,
                                                m_profiles->distanceUnit(), commands, renderForOutput, speakSignal);
    });
    QObject::connect(m_planner, &RoutePlanner::guidanceChanged, context, [this] {
        if (!m_planner->guiding())
            m_screenWake->clearInstruction();
    });
    QObject::connect(m_navigationInfo, &NavigationInfo::announce, context, speakSignal);
    QObject::connect(m_planner, &RoutePlanner::stopSpeaking, context, [this] { stop(); });
    QObject::connect(m_planner, &RoutePlanner::voiceProviderChanged, context, [this] { providerChanged(); });
}

void NavigationSpeech::speak(const QString &text)
{
    if (text.isEmpty())
        return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // Let the active screen reader announce text regardless of voice settings.
    if (QAccessible::isActive()) {
        QAccessibleAnnouncementEvent event(m_map, text);
        QAccessible::updateAccessibility(&event);
        return;
    }
#endif
    if (m_planner->voiceMuted() || m_planner->voiceProvider() == QStringLiteral("disabled"))
        return;
    if (!m_speechInitialized) {
        const auto provider = m_planner->voiceProvider();
        initializeSpeech(provider.startsWith(QLatin1String("recorded:")) ? QStringLiteral("auto") : provider);
    }
    if (m_speech) {
        m_speech->setRate(m_navigationInfo->enabled()
                              ? ApplicationProfiles::qtSpeechRate(m_profiles->accessibilitySpeechRate()) : 0.0);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        m_speech->enqueue(text);
#else
        m_speech->say(text);
#endif
    }
}

void NavigationSpeech::initializeSpeech(const QString &provider)
{
    m_speech = navigationSpeech(provider);
    m_speechInitialized = true;
}

void NavigationSpeech::stop()
{
    m_recordedVoice.stop();
    if (m_speech)
        m_speech->stop(QTextToSpeech::BoundaryHint::Immediate);
}

void NavigationSpeech::providerChanged()
{
    stop();
    m_speech.reset();
    m_speechInitialized = false;
}
