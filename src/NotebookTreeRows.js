.pragma library

// The input is in depth-first order. A filter keeps each match and its ancestors.
function visibleRows(rows, isExpanded, filter = "") {
    const shown = []
    const keep = []
    if (filter) {
        const trail = []
        rows.forEach((row, index) => {
            trail.length = Math.min(trail.length, row.depth)
            trail.push(index)
            if (row.label.toLocaleLowerCase().includes(filter))
                trail.forEach(ancestor => keep[ancestor] = true)
        })
    }

    let hiddenBelow = -1
    rows.forEach((row, index) => {
        if (filter ? !keep[index] : hiddenBelow >= 0 && row.depth > hiddenBelow)
            return
        const hasChildren = (rows[index + 1]?.depth ?? -1) > row.depth
        const expanded = hasChildren && (!!filter || isExpanded(row.id))
        hiddenBelow = hasChildren && !expanded ? row.depth : -1
        shown.push({id: row.id, label: row.label, depth: row.depth, hasChildren, expanded})
    })
    return shown
}
