#include "routing/RoutePlanner.h"

#include <QSet>
#include <QSettings>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

namespace {

QVariantMap choiceRow(const QString &id, const QString &name)
{
    return {{QStringLiteral("id"), id}, {QStringLiteral("name"), name}};
}

}

QVariantList RoutePlanner::routingOptions() const
{
    const auto saved = optionsForProfile(m_profile);
    const auto &parameters = availableParameters();
    QSet<QString> shownGroups;
    QVariantList result;
    for (const auto &parameter : parameters) {
        QVariantMap row{{QStringLiteral("id"), parameter.id}, {QStringLiteral("name"), parameter.name}};
        if (parameter.dimensionDefault) {
            row.insert(QStringLiteral("kind"), QStringLiteral("dimension"));
            row.insert(QStringLiteral("value"), saved.dimensions.value(parameter.id, *parameter.dimensionDefault));
            row.insert(QStringLiteral("unit"), parameter.id == QLatin1String("weight") ? tr("t") : tr("m"));
        } else if (!parameter.choices.isEmpty()) {
            row.insert(QStringLiteral("kind"), QStringLiteral("choice"));
            const auto selection = saved.numericChoices.value(parameter.id);
            int current = -1;
            int defaultIndex = -1;
            QVariantList choices;
            for (const auto &choice : parameter.choices) {
                if (choice.id == parameter.defaultChoice)
                    defaultIndex = choices.size();
                if (choice.id == selection)
                    current = choices.size();
                choices.append(choiceRow(choice.id, choice.name));
            }
            row.insert(QStringLiteral("choices"), choices);
            row.insert(QStringLiteral("current"), current < 0 ? defaultIndex : current);
        } else if (parameter.group.isEmpty()) {
            row.insert(QStringLiteral("kind"), QStringLiteral("switch"));
            row.insert(QStringLiteral("enabled"), saved.switches.value(parameter.id, parameter.enabledByDefault));
            if (parameter.id == QLatin1String("short_way"))
                row.insert(QStringLiteral("name"),
                    m_profile == QLatin1String("car") ? tr("Fuel-efficient way") : tr("Short way"));
        } else {
            if (shownGroups.contains(parameter.group))
                continue;
            shownGroups.insert(parameter.group);
            row.insert(QStringLiteral("id"), parameter.group);
            row.insert(QStringLiteral("kind"), QStringLiteral("choice"));
            row.insert(QStringLiteral("name"), parameter.group == QLatin1String("driving_style")
                ? tr("Riding style") : tr("Elevation fluctuation"));
            QVariantList choices;
            int current = -1;
            const auto selection = saved.groups.value(parameter.group);
            for (const auto &choice : parameters) {
                if (choice.group != parameter.group)
                    continue;
                const bool enabled = selection.isEmpty()
                    ? saved.switches.value(choice.id, choice.enabledByDefault) : selection == choice.id;
                if (current < 0 && enabled)
                    current = choices.size();
                choices.append(choiceRow(choice.id, choice.name));
            }
            row.insert(QStringLiteral("choices"), choices);
            row.insert(QStringLiteral("current"), current);
        }
        result.append(row);
    }
    return result;
}

void RoutePlanner::setRoutingSwitch(const QString &id, bool enabled)
{
    if (m_guiding || m_guidancePaused)
        return;
    const auto &options = availableParameters();
    const auto option = std::find_if(options.cbegin(), options.cend(),
        [&id](const auto &entry) {
            return entry.id == id && entry.group.isEmpty() && !entry.dimensionDefault && entry.choices.isEmpty();
        });
    if (option == options.cend())
        return;
    auto &overrides = m_routingOptions[m_profile].switches;
    if (enabled == overrides.value(id, option->enabledByDefault))
        return;

    if (enabled == option->enabledByDefault)
        overrides.remove(id);
    else
        overrides.insert(id, enabled);
    routingOptionChanged(QStringLiteral("switches"), id,
                         enabled == option->enabledByDefault ? QVariant() : QVariant(enabled));
}

void RoutePlanner::setRoutingChoice(const QString &group, const QString &id)
{
    if (m_guiding || m_guidancePaused || group.isEmpty())
        return;
    const auto &parameters = availableParameters();
    const auto numeric = std::find_if(parameters.cbegin(), parameters.cend(), [&group](const auto &entry) {
        return entry.id == group && !entry.choices.isEmpty();
    });
    if (numeric != parameters.cend()) {
        const auto valid = std::any_of(numeric->choices.cbegin(), numeric->choices.cend(),
                                      [&id](const auto &choice) { return choice.id == id; });
        if (!valid)
            return;
        auto &values = m_routingOptions[m_profile].numericChoices;
        const bool useDefault = id == numeric->defaultChoice;
        if (useDefault) {
            if (!values.remove(group))
                return;
        } else {
            if (values.value(group) == id)
                return;
            values.insert(group, id);
        }
        routingOptionChanged(QStringLiteral("numericChoices"), group, useDefault ? QVariant() : QVariant(id));
        return;
    }
    const auto option = std::find_if(parameters.cbegin(), parameters.cend(),
        [&group, &id](const auto &entry) { return entry.group == group && entry.id == id; });
    if (option == parameters.cend())
        return;
    auto &options = m_routingOptions[m_profile];
    auto &groups = options.groups;
    const auto saved = groups.value(group);
    bool clearedSwitches = false;
    for (const auto &parameter : parameters) {
        if (parameter.group == group && options.switches.remove(parameter.id)) {
            clearedSwitches = true;
            if (m_settings)
                m_settings->remove(QStringLiteral("routing/switches/%1/%2").arg(m_profile, parameter.id));
        }
    }
    if (!clearedSwitches && (saved == id || (saved.isEmpty() && option->enabledByDefault)))
        return;
    if (option->enabledByDefault)
        groups.remove(group);
    else
        groups.insert(group, id);
    routingOptionChanged(QStringLiteral("groups"), group, groups.value(group).isEmpty() ? QVariant() : QVariant(id));
}

void RoutePlanner::setRoutingDimension(const QString &id, double value)
{
    if (m_guiding || m_guidancePaused || !std::isfinite(value) || value < 0)
        return;
    const auto &parameters = availableParameters();
    const auto option = std::find_if(parameters.cbegin(), parameters.cend(),
        [&id](const auto &entry) { return entry.id == id && entry.dimensionDefault.has_value(); });
    if (option == parameters.cend())
        return;
    const auto defaultValue = *option->dimensionDefault;
    auto &dimensions = m_routingOptions[m_profile].dimensions;
    if (dimensions.value(id, defaultValue) == value)
        return;
    if (value == defaultValue)
        dimensions.remove(id);
    else
        dimensions.insert(id, value);
    routingOptionChanged(QStringLiteral("dimensions"), id, value == defaultValue ? QVariant() : QVariant(value));
}

const QList<RouteProvider::Parameter> &RoutePlanner::availableParameters() const
{
    auto options = m_availableParameters.constFind(m_profile);
    if (options == m_availableParameters.cend())
        options = m_availableParameters.insert(m_profile, RouteProvider::availableParameters(m_profile));
    return options.value();
}

RoutePlanner::CalculationMethod RoutePlanner::calculationMethod() const
{
    return static_cast<CalculationMethod>(optionsForProfile(m_profile).calculationMethod);
}

void RoutePlanner::setCalculationMethod(CalculationMethod method)
{
    if (m_guiding || m_guidancePaused || !supportsFastRouting() || method < Automatic || method > FastOnly
        || method == calculationMethod())
        return;
    m_routingOptions[m_profile].calculationMethod = static_cast<RouteProvider::CalculationMethod>(method);
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/calculationMethod/") + m_profile, int(method));
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

bool RoutePlanner::considerTemporaryLimitations() const
{
    return optionsForProfile(m_profile).considerTemporaryLimitations;
}

void RoutePlanner::setConsiderTemporaryLimitations(bool enabled)
{
    if (m_guiding || m_guidancePaused || !usesOfflineRouter() || enabled == considerTemporaryLimitations())
        return;
    m_routingOptions[m_profile].considerTemporaryLimitations = enabled;
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/considerTemporaryLimitations/") + m_profile, enabled);
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::routingOptionChanged(const QString &category, const QString &id, const QVariant &override)
{
    if (m_settings) {
        const auto key = QStringLiteral("routing/") + category + QLatin1Char('/') + m_profile + QLatin1Char('/') + id;
        if (override.isValid())
            m_settings->setValue(key, override);
        else
            m_settings->remove(key);
    }
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}
