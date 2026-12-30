#include "MarkdownStyle.h"
#include "MarkdownWriter.h"
#include <QAbstractTextDocumentLayout>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace
{
bool isCodeBlock(const QTextBlock &block)
{
    const QTextBlockFormat format = block.blockFormat();
    return format.hasProperty(QTextFormat::BlockCodeFence) || format.hasProperty(QTextFormat::BlockCodeLanguage);
}

bool isRawBlock(const QTextBlock &block)
{
    return block.blockFormat().boolProperty(MarkdownWriter::RawBlockProperty);
}

int quoteLevel(const QTextBlock &block)
{
    return block.blockFormat().intProperty(QTextFormat::BlockQuoteLevel);
}

QTextTable *tableOf(const QTextBlock &block)
{
    return QTextCursor(block).currentTable();
}

// A list item, or a paragraph that continues one.
bool isListBlock(const QTextBlock &block)
{
    return block.isValid() && !isCodeBlock(block) && !tableOf(block) && (block.textList() || block.blockFormat().indent() > 0);
}

int listLevel(const QTextBlock &block)
{
    const QTextList *list = block.textList();
    return list ? list->format().indent() : block.blockFormat().indent();
}

// Whether `next` belongs to the same top-level list as `block`: an item of the same list, a nested
// list or a paragraph that continues an item.
bool sameList(const QTextBlock &block, const QTextBlock &next)
{
    if (!isListBlock(block) || !isListBlock(next))
        return false;
    if (block.textList() && block.textList() == next.textList())
        return true;
    return !block.textList() || !next.textList() || listLevel(block) > 1 || listLevel(next) > 1;
}

// Whether `next` continues the same code block as `block`.
bool sameCodeBlock(const QTextBlock &block, const QTextBlock &next)
{
    return next.isValid() && isCodeBlock(next) && !tableOf(next) && quoteLevel(next) == quoteLevel(block);
}

// Whether `next` holds more source of the same segment as `block`.
bool sameSource(const QTextBlock &block, const QTextBlock &next)
{
    return next.isValid() && isRawBlock(next)
        && next.blockFormat().property(MarkdownWriter::SegmentProperty) == block.blockFormat().property(MarkdownWriter::SegmentProperty);
}

// Sets `property` in `format` to `value`. Returns whether it changed.
bool setIfDifferent(QTextFormat &format, int property, const QVariant &value)
{
    if (format.hasProperty(property) && format.property(property) == value)
        return false;
    format.setProperty(property, value);
    return true;
}

// Applies the format changes collected in one pass through one cursor, so they form one edit.
class Editor
{
public:
    Editor(QTextDocument *document, bool joinPrevious)
        : m_cursor(document)
    {
        if (joinPrevious)
            m_cursor.joinPreviousEditBlock();
        else
            m_cursor.beginEditBlock();
    }
    ~Editor()
    {
        m_cursor.endEditBlock();
    }

    void mergeBlock(const QTextBlock &block, const QTextBlockFormat &format)
    {
        m_cursor.setPosition(block.position());
        m_cursor.mergeBlockFormat(format);
        m_changed = true;
    }

    void mergeChars(int start, int end, const QTextCharFormat &format)
    {
        m_cursor.setPosition(start);
        m_cursor.setPosition(end, QTextCursor::KeepAnchor);
        m_cursor.mergeCharFormat(format);
        m_changed = true;
    }

    // Replaces the format, for a change that must remove a property, which merging cannot do.
    void setChars(int start, int end, const QTextCharFormat &format)
    {
        m_cursor.setPosition(start);
        m_cursor.setPosition(end, QTextCursor::KeepAnchor);
        m_cursor.setCharFormat(format);
        m_changed = true;
    }

    void setTable(QTextTable *table, const QTextTableFormat &format)
    {
        table->setFormat(format);
        m_changed = true;
    }

    void setCell(QTextTable *table, int row, int column, const QTextTableCellFormat &format)
    {
        table->cellAt(row, column).setFormat(format);
        m_changed = true;
    }

    bool changed() const
    {
        return m_changed;
    }

private:
    QTextCursor m_cursor;
    bool m_changed = false;
};
}

// The space above a table: the bottom margin of the block before it, which Qt does not draw above
// a table. None at the start of the document, where Qt keeps a hidden empty block before the table.
qreal MarkdownStyle::tableTopMargin(const QTextTable *table) const
{
    const QTextBlock previous = table->document()->findBlock(table->firstPosition() - 1);
    if (!previous.isValid() || (previous.length() == 1 && !previous.previous().isValid()))
        return 0;
    return isCodeBlock(previous) ? m_codeInsetY + m_sectionSpacing : m_paragraphSpacing;
}

// Collects the cell formats that the table's cells need: padding, and text in the middle of the
// row, so a short cell lines up with a tall one. Qt Quick draws no cell borders or cell fills, so
// NoteTableFrames.qml draws the header fill, stripes and rules behind the text from tableFrames().
void MarkdownStyle::styleCells(QTextTable *table, QList<std::tuple<QTextTable *, int, int, QTextTableCellFormat>> &changes) const
{
    for (int row = 0; row < table->rows(); ++row) {
        for (int column = 0; column < table->columns(); ++column) {
            const QTextTableCell cell = table->cellAt(row, column);
            if (cell.row() != row || cell.column() != column)
                continue;
            QTextTableCellFormat format = cell.format().toTableCellFormat();
            bool changed = setIfDifferent(format, QTextFormat::TextVerticalAlignment, int(QTextCharFormat::AlignMiddle));
            changed |= setIfDifferent(format, QTextFormat::TableCellTopPadding, m_tableCellPadding);
            changed |= setIfDifferent(format, QTextFormat::TableCellBottomPadding, m_tableCellPadding);
            changed |= setIfDifferent(format, QTextFormat::TableCellLeftPadding, m_tableCellSidePadding);
            changed |= setIfDifferent(format, QTextFormat::TableCellRightPadding, m_tableCellSidePadding);
            if (changed)
                changes.append({table, row, column, format});
        }
    }
}

MarkdownStyle::MarkdownStyle(QQuickItem *parent)
    : QQuickItem(parent)
{
    connect(this, &MarkdownStyle::styleChanged, this, [this]() {
        if (m_restylePending)
            return;
        m_restylePending = true;
        QTimer::singleShot(0, this, [this]() {
            m_restylePending = false;
            Q_EMIT restyleRequested();
        });
    });
}

qreal MarkdownStyle::codeTop() const
{
    return m_codeInsetY + m_codeHeaderHeight + m_codeHeaderSpacing;
}

bool MarkdownStyle::apply(QTextDocument *document, bool joinPrevious) const
{
    return apply(document, joinPrevious, 0, -1);
}

bool MarkdownStyle::apply(QTextDocument *document, bool joinPrevious, int start, int end) const
{
    if (!document)
        return false;
    if (document->indentWidth() != m_listIndent)
        document->setIndentWidth(m_listIndent);

    // Collect the changes first: a new format can merge or split the fragments being read.
    QList<std::pair<QTextBlock, QTextBlockFormat>> blockChanges;
    // Each character change has a fragment's range, its new format and whether that format
    // replaces the fragment's format instead of merging into it.
    QList<std::tuple<int, int, QTextCharFormat, bool>> charChanges;
    QList<std::pair<QTextTable *, QTextTableFormat>> tableChanges;
    QList<std::tuple<QTextTable *, int, int, QTextTableCellFormat>> cellChanges;
    QSet<QTextTable *> tables;
    const QStringList fixedFamilies = m_fixedFont.families().isEmpty() ? QStringList{m_fixedFont.family()} : m_fixedFont.families();
    // The generic family that note titles use (Main.qml), so H1 and H2 share their voice.
    const QStringList displayFamilies{QStringLiteral("serif")};

    QTextBlock first = document->begin();
    QTextBlock stop;
    if (end >= 0) {
        first = document->findBlock(start);
        if (!first.isValid())
            first = document->lastBlock();
        if (first.previous().isValid())
            first = first.previous();
        QTextBlock last = document->findBlock(end);
        if (!last.isValid())
            last = document->lastBlock();
        stop = last.next().isValid() ? last.next().next() : QTextBlock();
    }
    for (QTextBlock block = first; block.isValid() && block != stop; block = block.next()) {
        const QTextBlock previous = block.previous();
        const QTextBlock next = block.next();
        const QTextBlockFormat current = block.blockFormat();
        QTextBlockFormat format;
        bool changed = false;
        const bool code = isCodeBlock(block);
        const int quote = quoteLevel(block);
        QTextTable *table = tableOf(block);
        qreal top = 0;
        qreal bottom = m_paragraphSpacing;
        qreal left = quote * m_quoteIndent;
        qreal right = 0;
        if (table) {
            bottom = 0;
            left = 0;
            if (!tables.contains(table)) {
                tables.insert(table);
                QTextTableFormat tableFormat = table->format();
                // Qt Quick draws a table's border as a full grid in one colour. The table has none;
                // NoteTableFrames.qml draws the outline, fills and row rules instead.
                bool tableChanged = setIfDifferent(tableFormat, QTextFormat::FrameBorder, 0.0);
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::FrameBorderStyle, int(QTextFrameFormat::BorderStyle_None));
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::TableCellPadding, m_tableCellPadding);
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::TableCellSpacing, 0.0);
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::TableBorderCollapse, true);
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::FrameTopMargin, tableTopMargin(table));
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::FrameBottomMargin, 0.0);
                if (tableChanged)
                    tableChanges.append({table, tableFormat});
                styleCells(table, cellChanges);
            }
        } else if (code) {
            // The code block's fill, label and accent come from NoteCodeFrame, drawn in the space
            // that these margins leave around the code.
            const bool first = !sameCodeBlock(previous, block) || !isCodeBlock(previous);
            const bool last = !sameCodeBlock(block, next);
            top = first ? (previous.isValid() ? m_sectionSpacing : 0) + codeTop() : 0;
            bottom = last ? m_codeInsetY + m_sectionSpacing : 0;
            left += m_codeInsetLeft;
            right = m_codeInsetRight;
            // Code wraps, as in the reader.
            if (current.nonBreakableLines()) {
                format.setNonBreakableLines(false);
                changed = true;
            }
        } else if (current.headingLevel() > 0) {
            top = previous.isValid() ? m_sectionSpacing : 0;
        } else if (isRawBlock(block) && sameSource(block, next)) {
            bottom = 0;
        } else if (sameList(block, next)) {
            bottom = m_listItemSpacing;
        }
        // Qt draws the bottom margin of the block before a table below the table instead, so that
        // block gives the gap below, the table's own bottom margin is 0 and tableTopMargin() gives
        // the gap above.
        if (!table && next.isValid() && tableOf(next))
            bottom = m_paragraphSpacing;
        changed |= current.topMargin() != top;
        changed |= current.bottomMargin() != bottom;
        changed |= current.leftMargin() != left;
        changed |= current.rightMargin() != right;
        if (changed) {
            format.setTopMargin(top);
            format.setBottomMargin(bottom);
            format.setLeftMargin(left);
            format.setRightMargin(right);
            blockChanges.append({block, format});
        }

        const bool source = isRawBlock(block);
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const QTextCharFormat chars = fragment.charFormat();
            if (chars.isImageFormat())
                continue;
            QTextCharFormat wanted;
            bool dropPixelSize = false;
            const bool fixed = code || source || chars.fontFixedPitch() || chars.boolProperty(MarkdownWriter::RawTextProperty);
            const QStringList families = chars.fontFamilies().toStringList();
            if (fixed && families != fixedFamilies)
                wanted.setFontFamilies(fixedFamilies);
            // Headings 1 and 2 use the serif display face of note titles and covers; smaller
            // headings and body text keep the desktop font. A block that stops being one of
            // those headings drops the serif face.
            const int level = current.headingLevel();
            const bool display = !fixed && !table && (level == 1 || level == 2);
            if (display && families != displayFamilies)
                wanted.setFontFamilies(displayFamilies);
            const bool dropFamilies = !display && !fixed && families == displayFamilies;
            // Code blocks show at the fixed font's size; inline code keeps the size of its text.
            if (code && !table) {
                if (m_fixedFont.pointSizeF() > 0) {
                    if (chars.fontPointSize() != m_fixedFont.pointSizeF())
                        wanted.setFontPointSize(m_fixedFont.pointSizeF());
                    // A pixel size wins over a point size. The text size setting (issue #71) can
                    // follow a pixel-sized fixed-width font with a point-sized one.
                    dropPixelSize = chars.hasProperty(QTextFormat::FontPixelSize);
                } else if (m_fixedFont.pixelSize() > 0 && chars.intProperty(QTextFormat::FontPixelSize) != m_fixedFont.pixelSize()) {
                    wanted.setProperty(QTextFormat::FontPixelSize, m_fixedFont.pixelSize());
                }
            }
            if (chars.isAnchor() && !chars.anchorHref().isEmpty() && chars.foreground() != QBrush(m_linkColor))
                wanted.setForeground(m_linkColor);
            if (dropPixelSize || dropFamilies) {
                QTextCharFormat replaced = chars;
                if (dropPixelSize)
                    replaced.clearProperty(QTextFormat::FontPixelSize);
                if (dropFamilies)
                    replaced.clearProperty(QTextFormat::FontFamilies);
                replaced.merge(wanted);
                charChanges.append({fragment.position(), fragment.position() + fragment.length(), replaced, true});
            } else if (!wanted.properties().isEmpty()) {
                charChanges.append({fragment.position(), fragment.position() + fragment.length(), wanted, false});
            }
        }
    }

    if (blockChanges.isEmpty() && charChanges.isEmpty() && tableChanges.isEmpty() && cellChanges.isEmpty())
        return false;
    Editor editor(document, joinPrevious);
    for (const auto &[block, format] : std::as_const(blockChanges))
        editor.mergeBlock(block, format);
    for (const auto &[start, end, format, replace] : std::as_const(charChanges)) {
        if (replace)
            editor.setChars(start, end, format);
        else
            editor.mergeChars(start, end, format);
    }
    for (const auto &[table, format] : std::as_const(tableChanges))
        editor.setTable(table, format);
    for (const auto &[table, row, column, format] : std::as_const(cellChanges))
        editor.setCell(table, row, column, format);
    return editor.changed();
}

void MarkdownStyle::apply(QQuickTextDocument *document) const
{
    if (document)
        apply(document->textDocument());
}

QVariantMap MarkdownStyle::presentationOf(QQuickTextDocument *quickDocument, const QString &text) const
{
    QTextDocument *document = quickDocument ? quickDocument->textDocument() : nullptr;
    if (!document || text.isEmpty())
        return {};
    QTextCursor cursor = document->find(text);
    if (cursor.isNull())
        return {};
    // The format of the match's first character.
    cursor.setPosition(cursor.selectionStart() + 1);
    const QTextBlock block = cursor.block();
    const QTextBlockFormat format = block.blockFormat();
    const QTextCharFormat chars = cursor.charFormat();
    const QTextList *list = block.textList();
    QVariantMap out{
        {u"topMargin"_s, format.topMargin()},
        {u"bottomMargin"_s, format.bottomMargin()},
        {u"leftMargin"_s, format.leftMargin()},
        {u"rightMargin"_s, format.rightMargin()},
        {u"listIndent"_s, list ? list->format().indent() * document->indentWidth() : 0.0},
        {u"fontFamilies"_s, chars.fontFamilies().toStringList().join(u',')},
        {u"fontPointSize"_s, chars.fontPointSize()},
        {u"fontPixelSize"_s, chars.intProperty(QTextFormat::FontPixelSize)},
        {u"foreground"_s, chars.foreground().style() == Qt::NoBrush ? QString() : chars.foreground().color().name(QColor::HexArgb)},
        {u"codeBlock"_s, isCodeBlock(block)},
    };
    if (const QTextTable *table = cursor.currentTable()) {
        const QTextTableFormat tableFormat = table->format();
        out.insert(u"tableBorder"_s, tableFormat.border());
        out.insert(u"tableCellPadding"_s, tableFormat.cellPadding());
        out.insert(u"tableTopMargin"_s, tableFormat.topMargin());
        out.insert(u"tableBottomMargin"_s, tableFormat.bottomMargin());
        const QTextTableCell cell = table->cellAt(cursor.position());
        const QTextTableCellFormat cellFormat = cell.format().toTableCellFormat();
        out.insert(u"tableRow"_s, cell.row());
        out.insert(u"cellTopPadding"_s, cellFormat.topPadding());
        out.insert(u"cellLeftPadding"_s, cellFormat.leftPadding());
        out.insert(u"cellVerticalAlignment"_s, int(cellFormat.verticalAlignment()));
    }
    return out;
}

QVariantList MarkdownStyle::tableFrames(QQuickTextDocument *quickDocument) const
{
    QTextDocument *document = quickDocument ? quickDocument->textDocument() : nullptr;
    QAbstractTextDocumentLayout *layout = document ? document->documentLayout() : nullptr;
    QVariantList out;
    if (!layout)
        return out;
    QSet<QTextTable *> seen;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        QTextTable *table = QTextCursor(block).currentTable();
        if (!table || seen.contains(table))
            continue;
        seen.insert(table);
        // A cell's blocks are as wide as its column, inside the cell's padding. A row reaches from
        // the top of its highest cell text to the bottom of its lowest, with the padding around them.
        const auto cellRect = [&](int row, int column) {
            const QTextTableCell cell = table->cellAt(row, column);
            const QTextTableCellFormat format = cell.format().toTableCellFormat();
            const QRectF first = layout->blockBoundingRect(cell.firstCursorPosition().block());
            const QRectF last = layout->blockBoundingRect(cell.lastCursorPosition().block());
            return QRectF(QPointF(first.left() - format.leftPadding(), first.top() - format.topPadding()),
                          QPointF(first.right() + format.rightPadding(), last.bottom() + format.bottomPadding()));
        };
        QVariantList rows;
        QRectF bounds;
        for (int row = 0; row < table->rows(); ++row) {
            QRectF rowRect;
            for (int column = 0; column < table->columns(); ++column)
                rowRect |= cellRect(row, column);
            bounds |= rowRect;
            rows.append(QVariantMap{{u"y"_s, rowRect.top()}, {u"height"_s, rowRect.height()}});
        }
        out.append(QVariantMap{
            {u"x"_s, bounds.x()},
            {u"y"_s, bounds.y()},
            {u"width"_s, bounds.width()},
            {u"height"_s, bounds.height()},
            {u"rows"_s, rows},
        });
    }
    return out;
}
