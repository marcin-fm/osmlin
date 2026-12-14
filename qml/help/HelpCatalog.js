.pragma library

// The Android index is a pre-order list whose level-2 entries are roots.
function parse(document) {
    if (!document || !Array.isArray(document.articles))
        throw new Error("Missing articles")
    let roots = []
    let levels = []
    for (const item of document.articles) {
        if (!item)
            continue
        let level = item.level
        if (!Number.isInteger(level) || level < 2 || level > 32)
            continue
        // A rejected parent must not leave the previous sibling as a parent.
        levels.length = level
        if (item.android === false || typeof item.label !== "string")
            continue
        let url = typeof item.url === "string" ? item.url : ""
        if (url && !url.startsWith("/docs/user/"))
            continue
        let node = { title: item.label.trim(), url: url, children: [] }
        if (!node.title)
            continue
        if (level === 2)
            roots.push(node)
        else if (levels[level - 1])
            levels[level - 1].children.push(node)
        else
            continue
        levels[level] = node
    }
    if (!roots.length)
        throw new Error("No help topics")
    return roots
}

function search(nodes, query) {
    const needle = query.trim().toLocaleLowerCase()
    let results = []
    function visit(items) {
        for (const item of items) {
            if (item.title.toLocaleLowerCase().includes(needle))
                results.push(item)
            visit(item.children)
        }
    }
    visit(nodes)
    return results
}

// Search results can come from any depth, so recover their actual ancestry.
function pathTo(nodes, target) {
    for (const item of nodes) {
        if (item === target)
            return [item]
        const path = pathTo(item.children, target)
        if (path.length)
            return [item].concat(path)
    }
    return []
}

function articleUrl(path, languages, locale) {
    if (!path || !path.startsWith("/docs/user/"))
        return ""
    const language = locale.toLowerCase().split(/[-_]/)[0]
    return "https://osmand.net" + (language !== "en" && languages.includes(language) ? "/" + language : "") + path
}

function group(items, limit) {
    if (!items || typeof items !== "object")
        return []
    return Object.keys(items).slice(0, limit).filter(key => typeof items[key] === "string")
        .map(key => ({ title: key, url: items[key], children: [] }))
}
