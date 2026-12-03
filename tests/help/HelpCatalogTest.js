// The catalog is also imported by QML.
const assert = require("node:assert/strict")
const fs = require("node:fs")
const path = require("node:path")
const vm = require("node:vm")
const catalog = {}
vm.createContext(catalog)
const source = fs.readFileSync(path.join(__dirname, "../../qml/help/HelpCatalog.js"), "utf8")
vm.runInContext(source.replace(/^\.pragma library\s*/, ""), catalog)

const roots = catalog.parse({ articles: [
    { level: 2, label: "Map", url: "/docs/user/map" },
    { level: 3, label: "Tracks", url: "/docs/user/map/tracks" },
    { level: 4, label: "Appearance", url: "/docs/user/map/tracks/appearance" },
    { level: 3, label: "Hidden", url: "/docs/user/map/hidden", android: false },
    { level: 3, label: "External", url: "https://example.org/" },
    { level: 2, label: "Navigation", url: "/docs/user/navigation" },
    { level: 4, label: "Orphan", url: "/docs/user/navigation/orphan" }
] })
assert.equal(roots.length, 2)
assert.equal(roots[0].children.length, 1)
assert.equal(roots[0].children[0].children[0].title, "Appearance")
assert.equal(roots[1].children.length, 0)
assert.equal(catalog.search(roots, "  APPEAR ").length, 1)
assert.equal(catalog.pathTo(roots, roots[0].children[0]).map(x => x.title).join("/"), "Map/Tracks")
assert.equal(catalog.pathTo(roots, {}).length, 0)
const filtered = catalog.parse({ articles: [
    { level: 2, label: "Root" },
    { level: 3, label: "Visible" },
    { level: 3, label: "Hidden", android: false },
    { level: 4, label: "Hidden child" }
] })
assert.equal(filtered[0].children.length, 1)
assert.equal(filtered[0].children[0].children.length, 0)
assert.equal(catalog.search(roots, "not found").length, 0)
assert.throws(() => catalog.parse({ articles: [] }))
assert.throws(() => catalog.parse({}))
assert.equal(catalog.articleUrl("/docs/user/map", ["en", "pl"], "pl_PL"),
    "https://osmand.net/pl/docs/user/map")
assert.equal(catalog.articleUrl("/docs/user/map", ["en"], "pl_PL"),
    "https://osmand.net/docs/user/map")
assert.equal(catalog.articleUrl("https://example.org", [], "en"), "")
console.log("Help catalog tests passed")
