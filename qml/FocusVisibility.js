// Reveal a keyboard-focused control without disturbing touch or mouse scrolling.
function reveal(view, item, targetItem = item) {
    if (!view || !item || !item.activeFocus
            || (item.focusReason !== Qt.TabFocusReason && item.focusReason !== Qt.BacktabFocusReason))
        return

    const itemTop = item.mapToItem(view.contentItem, 0, 0).y
    const targetTop = targetItem.mapToItem(view.contentItem, 0, 0).y
    let top = Math.min(itemTop, targetTop)
    let bottom = Math.max(itemTop + item.height, targetTop + targetItem.height)
    // A row taller than the viewport cannot fit: keep the actual focus visible.
    if (bottom - top > view.height) {
        top = itemTop
        bottom = itemTop + item.height
    }
    const target = Math.max(bottom - view.height, Math.min(view.contentY, top))
    view.contentY = Math.max(view.originY, Math.min(
        view.originY + Math.max(0, view.contentHeight - view.height), target))
}
