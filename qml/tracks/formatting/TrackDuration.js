// The caller translates the three patterns in its own QML context.
function format(patterns, seconds) {
    const total = Math.round(seconds)
    const hours = Math.floor(total / 3600)
    const minutes = Math.floor(total % 3600 / 60)
    return hours > 0 ? patterns[0].arg(hours).arg(minutes)
        : minutes > 0 ? patterns[1].arg(minutes).arg(total % 60)
        : patterns[2].arg(total)
}
