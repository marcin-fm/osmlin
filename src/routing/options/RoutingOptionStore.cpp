#include "RoutingOptionStore.h"

#include <QSettings>
#include <algorithm>
#include <cmath>
#include <type_traits>

RouteProvider::Options RoutingOptionStore::options(const QString &profile) const
{
    return m_options.value(profile);
}

const QList<RouteProvider::Parameter> &RoutingOptionStore::parameters(const QString &profile) const
{
    auto found = m_parameters.constFind(profile);
    if (found == m_parameters.cend())
        found = m_parameters.insert(profile, RouteProvider::availableParameters(profile));
    return found.value();
}

void RoutingOptionStore::write(const QString &profile, const QString &category, const QString &id,
                               const QVariant &value, QSettings *settings)
{
    if (!settings)
        return;
    const auto key = QStringLiteral("routing/") + category + QLatin1Char('/') + profile + QLatin1Char('/') + id;
    if (value.isValid())
        settings->setValue(key, value);
    else
        settings->remove(key);
}

void RoutingOptionStore::load(QSettings &settings)
{
    m_options.clear();
    const auto readOptions = [&](const QString &category, auto member) {
        settings.beginGroup(QStringLiteral("routing/") + category);
        for (const auto &profile : settings.childGroups()) {
            settings.beginGroup(profile);
            auto &values = m_options[profile].*member;
            using Value = typename std::decay_t<decltype(values)>::mapped_type;
            for (const auto &id : settings.childKeys()) {
                const auto value = settings.value(id);
                if (value.canConvert<Value>())
                    values.insert(id, value.value<Value>());
            }
            settings.endGroup();
        }
        settings.endGroup();
    };
    readOptions(QStringLiteral("switches"), &RouteProvider::Options::switches);
    readOptions(QStringLiteral("groups"), &RouteProvider::Options::groups);
    readOptions(QStringLiteral("dimensions"), &RouteProvider::Options::dimensions);
    readOptions(QStringLiteral("numericChoices"), &RouteProvider::Options::numericChoices);
    settings.beginGroup(QStringLiteral("routing/calculationMethod"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const int method = settings.value(profile).toInt(&valid);
        if (valid && method >= int(RouteProvider::CalculationMethod::Automatic)
            && method <= int(RouteProvider::CalculationMethod::FastOnly)
            && RouteProvider::supportsFastRouting(profile))
            m_options[profile].calculationMethod = static_cast<RouteProvider::CalculationMethod>(method);
    }
    settings.endGroup();
    settings.beginGroup(QStringLiteral("routing/considerTemporaryLimitations"));
    for (const auto &profile : settings.childKeys()) {
        if (RouteProvider::usesOfflineRouter(profile))
            m_options[profile].considerTemporaryLimitations = settings.value(profile).toBool();
    }
    settings.endGroup();
}

bool RoutingOptionStore::setSwitch(const QString &profile, const QString &id, bool enabled, QSettings *settings)
{
    const auto &catalog = parameters(profile);
    const auto option = std::find_if(catalog.cbegin(), catalog.cend(), [&id](const auto &entry) {
        return entry.id == id && entry.group.isEmpty() && !entry.dimensionDefault && entry.choices.isEmpty();
    });
    if (option == catalog.cend())
        return false;
    auto &overrides = m_options[profile].switches;
    if (enabled == overrides.value(id, option->enabledByDefault))
        return false;
    if (enabled == option->enabledByDefault)
        overrides.remove(id);
    else
        overrides.insert(id, enabled);
    write(profile, QStringLiteral("switches"), id,
          enabled == option->enabledByDefault ? QVariant() : QVariant(enabled), settings);
    return true;
}

bool RoutingOptionStore::setChoice(const QString &profile, const QString &group, const QString &id, QSettings *settings)
{
    if (group.isEmpty())
        return false;
    const auto &catalog = parameters(profile);
    const auto numeric = std::find_if(catalog.cbegin(), catalog.cend(), [&group](const auto &entry) {
        return entry.id == group && !entry.choices.isEmpty();
    });
    if (numeric != catalog.cend()) {
        if (!std::any_of(numeric->choices.cbegin(), numeric->choices.cend(),
                         [&id](const auto &choice) { return choice.id == id; }))
            return false;
        auto &values = m_options[profile].numericChoices;
        const bool useDefault = id == numeric->defaultChoice;
        if (useDefault) {
            if (!values.remove(group))
                return false;
        } else {
            if (values.value(group) == id)
                return false;
            values.insert(group, id);
        }
        write(profile, QStringLiteral("numericChoices"), group, useDefault ? QVariant() : QVariant(id), settings);
        return true;
    }
    const auto option = std::find_if(catalog.cbegin(), catalog.cend(),
        [&group, &id](const auto &entry) { return entry.group == group && entry.id == id; });
    if (option == catalog.cend())
        return false;
    auto &options = m_options[profile];
    auto &groups = options.groups;
    const auto saved = groups.value(group);
    bool clearedSwitches = false;
    for (const auto &parameter : catalog) {
        if (parameter.group == group && options.switches.remove(parameter.id)) {
            clearedSwitches = true;
            write(profile, QStringLiteral("switches"), parameter.id, {}, settings);
        }
    }
    if (!clearedSwitches && (saved == id || (saved.isEmpty() && option->enabledByDefault)))
        return false;
    if (option->enabledByDefault)
        groups.remove(group);
    else
        groups.insert(group, id);
    write(profile, QStringLiteral("groups"), group, groups.value(group).isEmpty() ? QVariant() : QVariant(id), settings);
    return true;
}

bool RoutingOptionStore::setDimension(const QString &profile, const QString &id, double value, QSettings *settings)
{
    if (!std::isfinite(value) || value < 0)
        return false;
    const auto &catalog = parameters(profile);
    const auto option = std::find_if(catalog.cbegin(), catalog.cend(),
        [&id](const auto &entry) { return entry.id == id && entry.dimensionDefault.has_value(); });
    if (option == catalog.cend())
        return false;
    const auto defaultValue = *option->dimensionDefault;
    auto &dimensions = m_options[profile].dimensions;
    if (dimensions.value(id, defaultValue) == value)
        return false;
    if (value == defaultValue)
        dimensions.remove(id);
    else
        dimensions.insert(id, value);
    write(profile, QStringLiteral("dimensions"), id, value == defaultValue ? QVariant() : QVariant(value), settings);
    return true;
}

bool RoutingOptionStore::setCalculationMethod(const QString &profile, RouteProvider::CalculationMethod method, QSettings *settings)
{
    if (!RouteProvider::supportsFastRouting(profile) || method < RouteProvider::CalculationMethod::Automatic
        || method > RouteProvider::CalculationMethod::FastOnly || method == options(profile).calculationMethod)
        return false;
    m_options[profile].calculationMethod = method;
    if (settings)
        settings->setValue(QStringLiteral("routing/calculationMethod/") + profile, int(method));
    return true;
}

bool RoutingOptionStore::setTemporaryLimitations(const QString &profile, bool enabled, QSettings *settings)
{
    if (!RouteProvider::usesOfflineRouter(profile) || enabled == options(profile).considerTemporaryLimitations)
        return false;
    m_options[profile].considerTemporaryLimitations = enabled;
    if (settings)
        settings->setValue(QStringLiteral("routing/considerTemporaryLimitations/") + profile, enabled);
    return true;
}

void RoutingOptionStore::clearLinkedOverrides(const QString &profile, QSettings *settings)
{
    auto &options = m_options[profile];
    options.switches.clear();
    options.groups.clear();
    options.dimensions.clear();
    options.numericChoices.clear();
    if (settings) {
        for (const auto &category : {QStringLiteral("switches"), QStringLiteral("groups"),
                                    QStringLiteral("dimensions"), QStringLiteral("numericChoices")})
            settings->remove(QStringLiteral("routing/%1/%2").arg(category, profile));
    }
}

void RoutingOptionStore::setLinkedSwitch(const QString &profile, const RouteProvider::Parameter &parameter,
                                          bool enabled, QSettings *settings)
{
    auto &switches = m_options[profile].switches;
    if (enabled == parameter.enabledByDefault)
        switches.remove(parameter.id);
    else
        switches.insert(parameter.id, enabled);
    write(profile, QStringLiteral("switches"), parameter.id,
          switches.contains(parameter.id) ? QVariant(enabled) : QVariant(), settings);
}
