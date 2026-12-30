#pragma once
#include <QColor>
#include <QFont>
#include <QQuickItem>
#include <QQuickTextDocument>
#include <QTextFormat>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <tuple>

class QTextTable;

class QTextDocument;

// The one stylesheet for note content (JOPL-0165). The reader, the search preview and the editor
// apply it to their text documents after they import Markdown, so every element shows the same
// in all of them. NoteStyle.qml sets its values from the KDE theme; the code block decorations
// that cannot be text formats (NoteCodeFrame.qml) read the same values.
//
// The style sets presentation properties only: margins, indents, fonts, colours and table
// borders. It never changes the text or the properties that the Markdown writer reads, so the
// Markdown that the editor saves stays the same.
//
// It is an item only so that the theme's attached properties follow the view it is in. It draws
// nothing.
class MarkdownStyle : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT

    // The colour of link text.
    Q_PROPERTY(QColor linkColor MEMBER m_linkColor NOTIFY styleChanged)
    // The fill, accent rule and language label colour of a code block.
    Q_PROPERTY(QColor codeBackground MEMBER m_codeBackground NOTIFY styleChanged)
    Q_PROPERTY(QColor codeAccentColor MEMBER m_codeAccentColor NOTIFY styleChanged)
    Q_PROPERTY(QColor codeLabelColor MEMBER m_codeLabelColor NOTIFY styleChanged)
    // The colour of rules and borders, as of attachment cards.
    Q_PROPERTY(QColor ruleColor MEMBER m_ruleColor NOTIFY styleChanged)
    // The font of code blocks, inline code and source text, and of a code block's language label.
    Q_PROPERTY(QFont fixedFont MEMBER m_fixedFont NOTIFY styleChanged)
    Q_PROPERTY(QFont codeLabelFont MEMBER m_codeLabelFont NOTIFY styleChanged)
    // The space after a paragraph, heading, quote or list, and around a table.
    Q_PROPERTY(qreal paragraphSpacing MEMBER m_paragraphSpacing NOTIFY styleChanged)
    // The space between the items of a list.
    Q_PROPERTY(qreal listItemSpacing MEMBER m_listItemSpacing NOTIFY styleChanged)
    // The space around a code block and before a heading. The reader also puts it between the
    // sections of a note.
    Q_PROPERTY(qreal sectionSpacing MEMBER m_sectionSpacing NOTIFY styleChanged)
    // The indent of each list level and each quote level.
    Q_PROPERTY(qreal listIndent MEMBER m_listIndent NOTIFY styleChanged)
    Q_PROPERTY(qreal quoteIndent MEMBER m_quoteIndent NOTIFY styleChanged)
    // The fill of a table's header row, and of every other body row.
    Q_PROPERTY(QColor tableHeaderBackground MEMBER m_tableHeaderBackground NOTIFY styleChanged)
    Q_PROPERTY(QColor tableStripeBackground MEMBER m_tableStripeBackground NOTIFY styleChanged)
    // The colour of a table's outline and of the rules between its body rows.
    Q_PROPERTY(QColor tableRuleColor MEMBER m_tableRuleColor NOTIFY styleChanged)
    // The colour of the rule under a table's header row.
    Q_PROPERTY(QColor tableHeaderRuleColor MEMBER m_tableHeaderRuleColor NOTIFY styleChanged)
    // The space between a table cell's border and its text: above and below, and at the sides.
    Q_PROPERTY(qreal tableCellPadding MEMBER m_tableCellPadding NOTIFY styleChanged)
    Q_PROPERTY(qreal tableCellSidePadding MEMBER m_tableCellSidePadding NOTIFY styleChanged)
    // The space between a code block's fill and its code: left, right, and above and below.
    Q_PROPERTY(qreal codeInsetLeft MEMBER m_codeInsetLeft NOTIFY styleChanged)
    Q_PROPERTY(qreal codeInsetRight MEMBER m_codeInsetRight NOTIFY styleChanged)
    Q_PROPERTY(qreal codeInsetY MEMBER m_codeInsetY NOTIFY styleChanged)
    // The height of a code block's label row, and the space between it and the code.
    Q_PROPERTY(qreal codeHeaderHeight MEMBER m_codeHeaderHeight NOTIFY styleChanged)
    Q_PROPERTY(qreal codeHeaderSpacing MEMBER m_codeHeaderSpacing NOTIFY styleChanged)
    // The width of a code block's accent rule.
    Q_PROPERTY(qreal codeAccentWidth MEMBER m_codeAccentWidth NOTIFY styleChanged)
    // The distance from the top of a code block's fill to its first line of code.
    Q_PROPERTY(qreal codeTop READ codeTop NOTIFY styleChanged)

public:
    explicit MarkdownStyle(QQuickItem *parent = nullptr);

    qreal codeTop() const;

    // Applies the style to every block, table and text fragment of `document`. Changes only the
    // formats that differ, as one edit block; with `joinPrevious` the edit joins the previous
    // edit block, so undoing an edit also undoes the restyle that followed it. Returns whether
    // anything changed.
    bool apply(QTextDocument *document, bool joinPrevious = false) const;
    // Applies the style as above, to the blocks from the one before `start` to the one after `end`
    // only, with their tables; to every block when `end` is -1 (JOPL-0212).
    bool apply(QTextDocument *document, bool joinPrevious, int start, int end) const;
    Q_INVOKABLE void apply(QQuickTextDocument *document) const;

    // The presentation of the first character of the first occurrence of `text`, for tests that
    // compare views: the block's margins, its list indent, the character's font family and colour,
    // and its table's border, and its table cell's padding and vertical alignment. Empty when the document does not contain `text`.
    Q_INVOKABLE QVariantMap presentationOf(QQuickTextDocument *document, const QString &text) const;
    // The tables of the document as laid out, in document coordinates, for the table chrome that
    // Qt Quick cannot draw: {x, y, width, height, rows: [{y, height}]} per table, in document order.
    Q_INVOKABLE QVariantList tableFrames(QQuickTextDocument *document) const;

Q_SIGNALS:
    void styleChanged();
    // Once after one or more values change, so documents restyle once per theme change.
    void restyleRequested();

private:
    qreal tableTopMargin(const QTextTable *table) const;
    void styleCells(QTextTable *table, QList<std::tuple<QTextTable *, int, int, QTextTableCellFormat>> &changes) const;

    QColor m_linkColor = QColor(0x29, 0x80, 0xb9);
    QColor m_codeBackground = QColor(0xf7, 0xf7, 0xf7);
    QColor m_codeAccentColor = QColor(0x3d, 0xae, 0xe9);
    QColor m_codeLabelColor = QColor(0x70, 0x7d, 0x8a);
    QColor m_ruleColor = QColor(0xbd, 0xc3, 0xc7);
    QColor m_tableHeaderBackground = QColor(0xef, 0xf0, 0xf1);
    QColor m_tableStripeBackground = QColor(0xf7, 0xf7, 0xf7);
    QColor m_tableRuleColor = QColor(0xde, 0xe1, 0xe3);
    QColor m_tableHeaderRuleColor = QColor(0x7f, 0x8c, 0x8d);
    QFont m_fixedFont;
    QFont m_codeLabelFont;
    qreal m_paragraphSpacing = 8;
    qreal m_listItemSpacing = 4;
    qreal m_sectionSpacing = 18;
    qreal m_listIndent = 36;
    qreal m_quoteIndent = 18;
    qreal m_tableCellPadding = 4;
    qreal m_tableCellSidePadding = 12;
    qreal m_codeInsetLeft = 16;
    qreal m_codeInsetRight = 8;
    qreal m_codeInsetY = 12;
    qreal m_codeHeaderHeight = 0;
    qreal m_codeHeaderSpacing = 4;
    qreal m_codeAccentWidth = 3;
    bool m_restylePending = false;
};
