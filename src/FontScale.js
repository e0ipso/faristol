.pragma library

// Fonts at the text size that Configure Faristol sets (issue #71).

// Returns a new font: `base` at `factor` times its size.
//
// A font held in a JavaScript variable writes its changes back to the property that it came from,
// so the copy starts from Qt.font() and `base` is only read. The copy takes what a desktop font
// setting holds: family, style name, weight and slant. Qt.font() cuts a point size down to whole
// points, so the size is set after. QML gives the size of a pixel-sized font in points as well, so
// this also scales pixel-sized desktop fonts. At factor 1 the font is returned as it is, so Normal
// keeps every property of the desktop font, a pixel size included.
function scaled(base, factor) {
    if (factor === 1)
        return base
    const copy = Qt.font({family: base.family, styleName: base.styleName, weight: base.weight, italic: base.italic})
    copy.pointSize = base.pointSize * factor
    return copy
}
