.pragma library

// Colors for secondary information, such as dates, paths and help, that stay readable in every
// color scheme. The theme's disabled text color is for controls that cannot be used, and it is
// below the WCAG AA contrast for small text in Breeze Light (4.2:1 on white), so information text
// uses a mix of the text and background colors that reaches `minimumContrast` instead.

// The WCAG AA contrast for normal-size text.
const minimumContrast = 4.5

// The relative luminance of a QML color (WCAG 2.x).
function luminance(color) {
    const channel = value => value <= 0.03928 ? value / 12.92 : Math.pow((value + 0.055) / 1.055, 2.4)
    return 0.2126 * channel(color.r) + 0.7152 * channel(color.g) + 0.0722 * channel(color.b)
}

function contrast(first, second) {
    const a = luminance(first)
    const b = luminance(second)
    return (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05)
}

// A muted text color on `background`: the lightest mix toward `text`, from 60%, that reaches the
// minimum contrast, or `text` when no lighter mix does.
function secondary(text, background) {
    for (let weight = 0.6; weight < 1; weight += 0.05) {
        const mixed = Qt.rgba(background.r + (text.r - background.r) * weight,
                              background.g + (text.g - background.g) * weight,
                              background.b + (text.b - background.b) * weight, 1)
        if (contrast(mixed, background) >= minimumContrast)
            return mixed
    }
    return text
}
