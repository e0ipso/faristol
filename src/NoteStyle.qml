import QtQuick
import org.kde.kirigami as K
import com.canpicasoft.faristol.markdown
import "ReadableColor.js" as ReadableColor

// The values of the one note-content stylesheet (JOPL-0165), from the KDE theme and units. The
// reader, the search preview and the editor each place one in their view, so the colours follow
// that view's colour set. Change note-content styling here, not in a view.
MarkdownStyle {
    id: style
    visible: false
    // The text size factor (issue #71). Each view binds it to the window's factor; a style with no
    // window, as in the editor test, keeps the desktop sizes.
    property real textScale: 1

    linkColor: K.Theme.linkColor
    codeBackground: K.Theme.alternateBackgroundColor
    codeAccentColor: K.Theme.highlightColor
    codeLabelColor: ReadableColor.secondary(K.Theme.textColor, K.Theme.alternateBackgroundColor)
    // The colour of K.Separator.
    ruleColor: K.ColorUtils.linearInterpolation(K.Theme.backgroundColor, K.Theme.textColor, K.Theme.frameContrast)
    fixedFont: TextScale.scaled(K.Theme.fixedWidthFont, textScale)
    // The label font lives on labelMetrics: every style property shares one change signal, so a
    // FontMetrics bound to style.codeLabelFont would loop through codeHeaderHeight (JOPL-0182).
    codeLabelFont: labelMetrics.font

    paragraphSpacing: K.Units.largeSpacing
    listItemSpacing: K.Units.smallSpacing
    sectionSpacing: K.Units.gridUnit
    listIndent: 2 * K.Units.gridUnit
    quoteIndent: K.Units.gridUnit
    // Tables: a filled header row over a stronger rule, faint stripes on every other body row, and
    // rules between rows only, as KDE list views draw rows. The rules between rows are fainter than a
    // K.Separator, so the header's rule stands out.
    tableHeaderBackground: K.Theme.alternateBackgroundColor
    tableStripeBackground: K.ColorUtils.linearInterpolation(K.Theme.backgroundColor, K.Theme.alternateBackgroundColor, 0.5)
    tableRuleColor: K.ColorUtils.linearInterpolation(K.Theme.backgroundColor, K.Theme.textColor, K.Theme.frameContrast * 2 / 3)
    tableHeaderRuleColor: K.ColorUtils.linearInterpolation(K.Theme.backgroundColor, K.Theme.textColor, 0.4)
    tableCellPadding: K.Units.largeSpacing
    tableCellSidePadding: K.Units.largeSpacing + K.Units.smallSpacing

    codeInsetLeft: 2 * K.Units.largeSpacing
    codeInsetRight: K.Units.largeSpacing
    codeInsetY: K.Units.largeSpacing + K.Units.smallSpacing
    codeHeaderHeight: Math.max(labelMetrics.height, copyProbe.implicitHeight)
    codeHeaderSpacing: K.Units.smallSpacing
    codeAccentWidth: Math.max(2, Math.round(K.Units.smallSpacing * .75))

    // Video players and attachment cards (JOPL-0129). QML properties, as only the reader draws them.
    readonly property color attachmentBackground: K.Theme.alternateBackgroundColor
    readonly property color attachmentBorder: ruleColor
    readonly property color attachmentSecondaryText: ReadableColor.secondary(K.Theme.textColor, attachmentBackground)
    readonly property real attachmentPadding: K.Units.largeSpacing
    readonly property real attachmentIconSize: K.Units.iconSizes.medium
    readonly property real attachmentRadius: K.Units.cornerRadius
    // A video is never taller than this, so the controls stay in view with the text around them.
    readonly property real videoMaxHeight: 20 * K.Units.gridUnit
    readonly property color videoBackground: K.Theme.alternateBackgroundColor

    FontMetrics {
        id: labelMetrics
        // The small font's size at the text size, in bold. Qt.font() cuts a point size down to whole
        // points, so the size is set after.
        font: {
            const label = Qt.font({bold: true})
            label.pointSize = K.Theme.smallFont.pointSize * style.textScale
            return label
        }
    }
    NoteCodeFrame.CopyButton {
        id: copyProbe
        visible: false
        icon.name: "edit-copy"
    }
}
