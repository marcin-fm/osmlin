// Reveal a keyboard-focused control without disturbing touch or mouse scrolling.
function reveal(view, item) {
    if (!view || !item || !item.activeFocus
            || (item.focusReason !== Qt.TabFocusReason && item.focusReason !== Qt.BacktabFocusReason))
        return

    const top = item.mapToItem(view.contentItem, 0, 0).y
    const bottom = top + item.height
    const target = Math.max(bottom - view.height, Math.min(view.contentY, top))
    view.contentY = Math.max(view.originY, Math.min(
        view.originY + Math.max(0, view.contentHeight - view.height), target))
}
