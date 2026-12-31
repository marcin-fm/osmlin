const assert = require("node:assert/strict")
const fs = require("node:fs")
const path = require("node:path")
const vm = require("node:vm")

const context = { Qt: { TabFocusReason: 1, BacktabFocusReason: 2 } }
vm.createContext(context)
vm.runInContext(fs.readFileSync(path.join(__dirname, "../../qml/FocusVisibility.js"), "utf8"), context)

const view = { contentItem: {}, originY: 20, contentY: 20, contentHeight: 500, height: 100 }
const item = (y, height, reason = 1) => ({
    activeFocus: true, focusReason: reason, height,
    mapToItem: () => ({ y })
})
const reveal = (focused, target) => context.reveal(view, focused, target)

// Existing callers: keyboard navigation reveals the control in either direction.
reveal(item(180, 30))
assert.equal(view.contentY, 110)
reveal(item(45, 20, 2))
assert.equal(view.contentY, 45)
// Associated labels and rows should be visible together when they fit.
reveal(item(220, 30), item(190, 25))
assert.equal(view.contentY, 150)
reveal(item(170, 20, 2), item(150, 60))
assert.equal(view.contentY, 150)
// A row too tall to fit gives priority to the focused control, without oscillation.
reveal(item(350, 20), item(200, 190))
assert.equal(view.contentY, 270)
reveal(item(350, 20), item(200, 190))
assert.equal(view.contentY, 270)
// Respect the Flickable origin and its maximum scroll range.
reveal(item(0, 10, 2))
assert.equal(view.contentY, 20)
reveal(item(600, 20))
assert.equal(view.contentY, 420)
// Pointer focus, or loss of focus, must not undo manual scrolling.
view.contentY = 100
reveal(item(350, 20, 3))
assert.equal(view.contentY, 100)
const inactive = item(350, 20)
inactive.activeFocus = false
reveal(inactive)
assert.equal(view.contentY, 100)
