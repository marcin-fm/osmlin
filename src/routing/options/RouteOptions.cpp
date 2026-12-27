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
    const auto saved = optionsForProfile(m_profileTransaction.router());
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
                    m_profileTransaction.router() == QLatin1String("car") ? tr("Fuel-efficient way") : tr("Short way"));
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
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused())
        return;
    if (m_routingOptions.setSwitch(m_profileTransaction.router(), id, enabled, m_settings))
        routingOptionChanged();
}

void RoutePlanner::setRoutingChoice(const QString &group, const QString &id)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused())
        return;
    if (m_routingOptions.setChoice(m_profileTransaction.router(), group, id, m_settings))
        routingOptionChanged();
}

void RoutePlanner::setRoutingDimension(const QString &id, double value)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused())
        return;
    if (m_routingOptions.setDimension(m_profileTransaction.router(), id, value, m_settings))
        routingOptionChanged();
}

const QList<RouteProvider::Parameter> &RoutePlanner::availableParameters() const
{
    return m_routingOptions.parameters(m_profileTransaction.router());
}

RoutePlanner::CalculationMethod RoutePlanner::calculationMethod() const
{
    return static_cast<CalculationMethod>(optionsForProfile(m_profileTransaction.router()).calculationMethod);
}

void RoutePlanner::setCalculationMethod(CalculationMethod method)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused())
        return;
    if (m_routingOptions.setCalculationMethod(m_profileTransaction.router(), static_cast<RouteProvider::CalculationMethod>(method), m_settings))
        routingOptionChanged();
}

bool RoutePlanner::considerTemporaryLimitations() const
{
    return optionsForProfile(m_profileTransaction.router()).considerTemporaryLimitations;
}

void RoutePlanner::setConsiderTemporaryLimitations(bool enabled)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused())
        return;
    if (m_routingOptions.setTemporaryLimitations(m_profileTransaction.router(), enabled, m_settings))
        routingOptionChanged();
}

void RoutePlanner::routingOptionChanged()
{
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}
