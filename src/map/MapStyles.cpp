#include <OsmAndCore/QtExtensions.h>

#include "MapStyles.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QXmlStreamReader>

#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/UnresolvedMapStyle.h>

namespace {
constexpr int maxStyles = 64;
const auto suffix = QStringLiteral(".render.xml");
constexpr struct {
    const char *id;
    const char *label;
} builtInStyles[] = {
    {"default", QT_TRANSLATE_NOOP("MapView", "OsmAnd")},
    {"Touring-view_(more-contrast-and-details)", QT_TRANSLATE_NOOP("MapView", "Touring view (contrast and details)")},
    {"topo", QT_TRANSLATE_NOOP("MapView", "Topo")},
    {"osm-carto", QT_TRANSLATE_NOOP("MapView", "OSM-carto")},
    {"LightRS", QT_TRANSLATE_NOOP("MapView", "LightRS")},
    {"UniRS", QT_TRANSLATE_NOOP("MapView", "UniRS")},
    {"nautical", QT_TRANSLATE_NOOP("MapView", "Nautical")},
    {"marine", QT_TRANSLATE_NOOP("MapView", "Marine")},
    {"skimap", QT_TRANSLATE_NOOP("MapView", "Winter and ski")},
    {"offroad", QT_TRANSLATE_NOOP("MapView", "Offroad")},
    {"desert", QT_TRANSLATE_NOOP("MapView", "Desert")},
    {"snowmobile", QT_TRANSLATE_NOOP("MapView", "Snowmobile")},
};

QString styleError(const char *message)
{
    return QCoreApplication::translate("MapStyles", message);
}

QString styleId(QString name)
{
    name = name.toLower();
    if (name.endsWith(suffix))
        name.chop(suffix.size());
    return name;
}

bool builtIn(const QString &id)
{
    for (const auto &style : builtInStyles) {
        if (styleId(QLatin1String(style.id)) == id)
            return true;
    }
    return false;
}

bool validateXml(const QByteArray &data, QString &parent, QString &error)
{
    struct Element {
        bool rule;
        int repetitions;
    };
    QList<Element> stack;
    QXmlStreamReader xml(data);
    int ruleDepth = 0;
    int expandedElements = 0;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD) {
            xml.raiseError(styleError(QT_TRANSLATE_NOOP("MapStyles", "Document type declarations are unsupported.")));
            break;
        }
        if (token == QXmlStreamReader::EndElement) {
            ruleDepth -= stack.takeLast().rule;
            continue;
        }
        if (token != QXmlStreamReader::StartElement)
            continue;
        const auto name = xml.name();
        const auto attributes = xml.attributes();
        if (stack.isEmpty()) {
            if (name != u"renderingStyle" || attributes.hasAttribute(QStringLiteral("seq"))) {
                xml.raiseError(styleError(QT_TRANSLATE_NOOP("MapStyles", "Expected a renderingStyle document.")));
                break;
            }
            if (attributes.value(u"addon").compare(u"yes", Qt::CaseInsensitive) == 0) {
                error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Rendering add-ons cannot be imported as map styles."));
                return false;
            }
            const auto dependency = attributes.value(u"depends").toString();
            parent = styleId(dependency);
            if (!dependency.isEmpty() && parent.isEmpty()) {
                xml.raiseError(styleError(QT_TRANSLATE_NOOP("MapStyles", "Invalid rendering style dependency.")));
                break;
            }
        } else if (name == u"renderingStyle") {
            xml.raiseError(styleError(QT_TRANSLATE_NOOP("MapStyles", "A rendering style cannot contain another style.")));
            break;
        }

        const bool attribute = name == u"renderingAttribute";
        const bool apply = name == u"apply" || name == u"apply_if" || name == u"groupFilter";
        const bool ruleCase = name == u"case" || name == u"filter";
        const bool group = name == u"switch" || name == u"group";
        if ((attribute && ruleDepth) || (apply && !ruleDepth)
            || (ruleCase && !ruleDepth && (!attributes.hasAttribute(QStringLiteral("tag"))
                                        || !attributes.hasAttribute(QStringLiteral("value"))))) {
            xml.raiseError(styleError(QT_TRANSLATE_NOOP("MapStyles", "Invalid rendering rule nesting or missing tag and value.")));
            break;
        }
        int repetitions = stack.isEmpty() ? 1 : stack.constLast().repetitions;
        if (attributes.hasAttribute(QStringLiteral("seq"))) {
            const auto parts = attributes.value(u"seq").toString().split(u':');
            bool validEnd = false;
            const int end = parts.size() == 2 ? parts.constLast().toInt(&validEnd) : 0;
            if (!validEnd || parts.constFirst() != QStringLiteral("1") || end < 2 || end > 256
                || repetitions > 1) {
                xml.raiseError(styleError(QT_TRANSLATE_NOOP("MapStyles", "Invalid rendering rule sequence.")));
                break;
            }
            repetitions = end - 1;
        }
        expandedElements += repetitions;
        if (stack.size() >= 64 || expandedElements > 100000) {
            xml.raiseError(styleError(QT_TRANSLATE_NOOP("MapStyles", "Rendering rules are too deeply nested or too numerous.")));
            break;
        }
        const bool rule = attribute || apply || ruleCase || group;
        stack.append({rule, repetitions});
        ruleDepth += rule;
    }
    if (xml.hasError()) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Line %1: %2")).arg(xml.lineNumber()).arg(xml.errorString());
        return false;
    }
    return true;
}

void collectReferences(const OsmAnd::UnresolvedMapStyle::RuleNode &node, QSet<QString> &references)
{
    for (const auto &value : node.values) {
        if (value.startsWith(u'$'))
            references.insert(value.mid(1));
    }
    for (const auto &child : node.oneOfConditionalSubnodes)
        collectReferences(*child, references);
    for (const auto &child : node.applySubnodes)
        collectReferences(*child, references);
}

bool hasInvalidReferenceChain(const QHash<QString, QSet<QString>> &references)
{
    // Drop leaves repeatedly, including references handled as literals or class names.
    auto pending = references;
    QHash<QString, QStringList> dependents;
    QHash<QString, int> depths;
    QStringList leaves;
    for (auto it = pending.begin(); it != pending.end(); ++it) {
        for (auto reference = it->begin(); reference != it->end();) {
            if (!references.contains(*reference)) {
                reference = it->erase(reference);
            } else {
                dependents[*reference].append(it.key());
                ++reference;
            }
        }
        if (it->isEmpty())
            leaves.append(it.key());
    }
    while (!leaves.isEmpty()) {
        const auto leaf = leaves.takeLast();
        pending.remove(leaf);
        for (const auto &dependent : dependents.value(leaf)) {
            const auto depth = depths.value(leaf) + 1;
            if (depth > 64)
                return true;
            depths[dependent] = qMax(depths.value(dependent), depth);
            auto &remaining = pending[dependent];
            remaining.remove(leaf);
            if (remaining.isEmpty())
                leaves.append(dependent);
        }
    }
    return !pending.isEmpty();
}

bool validateReferences(const OsmAnd::MapStylesCollection &collection, const QString &id, QString &error)
{
    QList<std::shared_ptr<const OsmAnd::UnresolvedMapStyle>> chain;
    for (auto style = collection.getStyleByName(id); style; style = collection.getStyleByName(style->parentName)) {
        chain.append(style);
        if (style->isStandalone())
            break;
    }
    for (const auto &style : collection.getCollection()) {
        if (style->isAddon())
            chain.append(style);
    }

    QHash<QString, QString> constants;
    QHash<QString, QSet<QString>> attributes;
    for (auto it = chain.crbegin(); it != chain.crend(); ++it) {
        // Core only exposes load() on its mutable object. The snapshot owns these styles
        // and has not been shared with the renderer yet.
        if (!std::const_pointer_cast<OsmAnd::UnresolvedMapStyle>(*it)->load()) {
            error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Could not read the rendering rules for %1.")).arg((*it)->name);
            return false;
        }
        for (auto entry = (*it)->constants.cbegin(); entry != (*it)->constants.cend(); ++entry)
            constants.insert(entry.key(), entry.value());
        for (const auto &attribute : (*it)->attributes)
            collectReferences(*attribute->rootNode, attributes[attribute->name]);
    }
    QHash<QString, QSet<QString>> aliases;
    for (auto it = constants.cbegin(); it != constants.cend(); ++it) {
        if (it.value().startsWith(u'$'))
            aliases[it.key()].insert(it.value().mid(1));
    }
    if (hasInvalidReferenceChain(aliases) || hasInvalidReferenceChain(attributes)) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Cyclic or too deeply nested rendering constants or attributes in %1.")).arg(id);
        return false;
    }
    return true;
}
}

QVariantList MapStyles::builtInChoices()
{
    QVariantList choices;
    for (const auto &style : builtInStyles) {
        choices.append(QVariantMap{
            {QStringLiteral("id"), QString::fromLatin1(style.id)},
            {QStringLiteral("name"), QCoreApplication::translate("MapView", style.label)}
        });
    }
    return choices;
}

std::shared_ptr<OsmAnd::MapStylesCollection> MapStyles::bundled()
{
    auto collection = std::make_shared<OsmAnd::MapStylesCollection>();
    const QDir resources(QStringLiteral(":/styles"));
    for (const auto &name : resources.entryList({QStringLiteral("*.render.xml")}, QDir::Files))
        collection->addStyleFromFile(resources.filePath(name));
    return collection;
}

QVariantList MapStyles::choices() const
{
    auto choices = builtInChoices();
    for (auto it = m_styles.cbegin(); it != m_styles.cend(); ++it) {
        QString title = it->fileName.chopped(suffix.size()).replace(u'_', u' ').replace(u'-', u' ');
        title[0] = title.at(0).toUpper();
        choices.append(QVariantMap{{QStringLiteral("id"), it.key()}, {QStringLiteral("name"), title}});
    }
    return choices;
}

bool MapStyles::contains(const QString &id) const
{
    if (m_styles.contains(id))
        return true;
    for (const auto &style : builtInStyles) {
        if (id == QLatin1String(style.id))
            return true;
    }
    return false;
}

bool MapStyles::isExternal(const QString &id) const
{
    const auto it = m_styles.constFind(id);
    return it != m_styles.cend() && it->owner.isEmpty();
}

bool MapStyles::validFileName(const QString &name)
{
    const auto id = styleId(name);
    return name.endsWith(suffix, Qt::CaseInsensitive) && !id.trimmed().isEmpty()
        && !id.endsWith(QStringLiteral(".addon")) && !builtIn(id)
        && name == QFileInfo(name).fileName() && !name.contains(u'\\');
}

bool MapStyles::readStyle(const QString &path, Style &style, QString &error)
{
    const QFileInfo info(path);
    style.fileName = info.fileName();
    if (!validFileName(style.fileName)) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Choose a custom .render.xml file with a unique style name."));
        return false;
    }
    QFile file(path);
    if (!info.isFile() || !file.open(QIODevice::ReadOnly)) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Could not open %1.")).arg(style.fileName);
        return false;
    }
    style.data = file.read(maxStyleBytes + 1);
    if (file.error() != QFileDevice::NoError || style.data.size() > maxStyleBytes) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Could not read %1 or the style is too large.")).arg(style.fileName);
        return false;
    }
    return validateXml(style.data, style.parent, error);
}

std::shared_ptr<OsmAnd::MapStylesCollection> MapStyles::resolve(const Styles &styles, QString &error)
{
    auto collection = bundled();
    for (auto it = styles.cbegin(); it != styles.cend(); ++it) {
        const auto dependency = styles.constFind(it->parent);
        if (dependency != styles.cend() && !dependency->owner.isEmpty() && dependency->owner != it->owner) {
            error = styleError(QT_TRANSLATE_NOOP("MapStyles", "%1 needs a style owned by another plugin."))
                        .arg(it->fileName);
            return {};
        }
        QSet<QString> visited{it.key()};
        for (auto parent = it->parent; !parent.isEmpty() && !builtIn(parent); parent = styles.value(parent).parent) {
            if (visited.contains(parent)) {
                error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Cyclic map style inheritance in %1.")).arg(it->fileName);
                return {};
            }
            if (!styles.contains(parent)) {
                error = styleError(QT_TRANSLATE_NOOP("MapStyles", "%1 needs the map style %2.")).arg(it->fileName, parent);
                return {};
            }
            visited.insert(parent);
        }
        if (!collection->addStyleFromByteArray(it->data, it->fileName, true)) {
            error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Could not load %1.")).arg(it->fileName);
            return {};
        }
    }
    for (auto it = styles.cbegin(); it != styles.cend(); ++it) {
        if (!validateReferences(*collection, it.key(), error))
            return {};
        if (!collection->getResolvedStyleByName(it.key())) {
            error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Could not resolve %1.")).arg(it->fileName);
            return {};
        }
    }
    return collection;
}

void MapStyles::load(const QString &directory)
{
    m_configured = !directory.isEmpty();
    m_directory = QDir(directory);
    m_styles.clear();
    m_collection.reset();
    if (!m_configured)
        return;

    Styles pending;
    QString error;
    for (const auto &name : m_directory.entryList(QDir::Files | QDir::NoSymLinks)) {
        if (pending.size() >= maxStyles)
            break;
        Style style;
        const auto id = styleId(name);
        if (!pending.contains(id) && readStyle(m_directory.filePath(name), style, error))
            pending.insert(id, std::move(style));
    }
    if (pending.isEmpty())
        return;
    // Most startups can resolve the entire directory once. If a file is edited
    // externally and breaks, keep the unaffected styles available.
    if (auto collection = resolve(pending, error)) {
        m_collection = std::move(collection);
        m_styles = std::move(pending);
        return;
    }
    bool progressed;
    do {
        progressed = false;
        for (auto it = pending.begin(); it != pending.end();) {
            if (!it->parent.isEmpty() && !builtIn(it->parent) && !m_styles.contains(it->parent)) {
                ++it;
                continue;
            }
            auto candidate = m_styles;
            candidate.insert(it.key(), it.value());
            if (auto collection = resolve(candidate, error)) {
                m_styles = std::move(candidate);
                m_collection = std::move(collection);
                progressed = true;
            }
            it = pending.erase(it);
        }
    } while (progressed && !pending.isEmpty());
}

QString MapStyles::importFile(const QUrl &file, QString &error)
{
    error.clear();
    Style style;
    if (!m_configured || !file.isLocalFile()) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Choose a local rendering style file."));
        return {};
    }
    if (!readStyle(file.toLocalFile(), style, error))
        return {};
    const auto id = styleId(style.fileName);
    const auto existing = m_styles.constFind(id);
    if (existing != m_styles.cend() && !existing->owner.isEmpty()) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "%1 belongs to an enabled plugin.")).arg(style.fileName);
        return {};
    }
    if (existing != m_styles.cend())
        style.fileName = existing->fileName;
    else if (m_styles.size() >= maxStyles) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Remove an imported style before adding more."));
        return {};
    }
    auto candidate = m_styles;
    candidate.insert(id, style);
    auto collection = resolve(candidate, error);
    if (!collection)
        return {};

    QSaveFile destination(m_directory.filePath(style.fileName));
    if (!m_directory.mkpath(QStringLiteral(".")) || !destination.open(QIODevice::WriteOnly)
        || destination.write(style.data) != style.data.size() || !destination.commit()) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Could not save %1.")).arg(style.fileName);
        return {};
    }
    m_styles = std::move(candidate);
    m_collection = std::move(collection);
    return id;
}

bool MapStyles::remove(const QString &id, QString &error)
{
    error.clear();
    const auto it = m_styles.constFind(id);
    if (it == m_styles.cend() || !it->owner.isEmpty()) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "This style cannot be removed."));
        return false;
    }
    auto candidate = m_styles;
    candidate.remove(id);
    auto collection = resolve(candidate, error);
    if (!collection)
        return false;
    if (!QFile::remove(m_directory.filePath(it->fileName))) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Could not remove %1.")).arg(it->fileName);
        return false;
    }
    m_styles = std::move(candidate);
    m_collection = std::move(collection);
    return true;
}

bool MapStyles::setPluginStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error)
{
    error.clear();
    if (!m_configured || owner.isEmpty()) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Plugin style storage is not ready."));
        return false;
    }
    auto candidate = m_styles;
    candidate.removeIf([&](auto it) { return it.value().owner == owner; });
    if (candidate.size() + files.size() > maxStyles) {
        error = styleError(QT_TRANSLATE_NOOP("MapStyles", "There are too many installed rendering styles."));
        return false;
    }
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        const auto id = styleId(it.key());
        if (!validFileName(it.key()) || candidate.contains(id) || it->size() > maxStyleBytes) {
            error = styleError(QT_TRANSLATE_NOOP("MapStyles", "Cannot register plugin style %1.")).arg(it.key());
            return false;
        }
        Style style{it.value(), it.key(), {}, owner};
        if (!validateXml(style.data, style.parent, error))
            return false;
        candidate.insert(id, std::move(style));
    }
    auto collection = resolve(candidate, error);
    if (!collection)
        return false;
    m_styles = std::move(candidate);
    m_collection = std::move(collection);
    return true;
}
