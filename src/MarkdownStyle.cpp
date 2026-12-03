#include "MarkdownStyle.h"
#include "MarkdownWriter.h"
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

    void setTable(QTextTable *table, const QTextTableFormat &format)
    {
        table->setFormat(format);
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
    QList<std::tuple<int, int, QTextCharFormat>> charChanges;
    QList<std::pair<QTextTable *, QTextTableFormat>> tableChanges;
    QSet<QTextTable *> tables;
    const QStringList fixedFamilies = m_fixedFont.families().isEmpty() ? QStringList{m_fixedFont.family()} : m_fixedFont.families();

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
                bool tableChanged = setIfDifferent(tableFormat, QTextFormat::FrameBorder, 1.0);
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::FrameBorderBrush, QBrush(m_ruleColor));
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::FrameBorderStyle, int(QTextFrameFormat::BorderStyle_Solid));
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::TableCellPadding, m_tableCellPadding);
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::TableCellSpacing, 0.0);
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::TableBorderCollapse, true);
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::FrameTopMargin, 0.0);
                tableChanged |= setIfDifferent(tableFormat, QTextFormat::FrameBottomMargin, m_paragraphSpacing);
                if (tableChanged)
                    tableChanges.append({table, tableFormat});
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
            const bool fixed = code || source || chars.fontFixedPitch() || chars.boolProperty(MarkdownWriter::RawTextProperty);
            if (fixed && chars.fontFamilies().toStringList() != fixedFamilies)
                wanted.setFontFamilies(fixedFamilies);
            // Code blocks show at the fixed font's size; inline code keeps the size of its text.
            if (code && !table) {
                if (m_fixedFont.pointSizeF() > 0 && chars.fontPointSize() != m_fixedFont.pointSizeF())
                    wanted.setFontPointSize(m_fixedFont.pointSizeF());
                else if (m_fixedFont.pointSizeF() <= 0 && m_fixedFont.pixelSize() > 0
                         && chars.intProperty(QTextFormat::FontPixelSize) != m_fixedFont.pixelSize())
                    wanted.setProperty(QTextFormat::FontPixelSize, m_fixedFont.pixelSize());
            }
            if (chars.isAnchor() && !chars.anchorHref().isEmpty() && chars.foreground() != QBrush(m_linkColor))
                wanted.setForeground(m_linkColor);
            if (!wanted.properties().isEmpty())
                charChanges.append({fragment.position(), fragment.position() + fragment.length(), wanted});
        }
    }

    if (blockChanges.isEmpty() && charChanges.isEmpty() && tableChanges.isEmpty())
        return false;
    Editor editor(document, joinPrevious);
    for (const auto &[block, format] : std::as_const(blockChanges))
        editor.mergeBlock(block, format);
    for (const auto &[start, end, format] : std::as_const(charChanges))
        editor.mergeChars(start, end, format);
    for (const auto &[table, format] : std::as_const(tableChanges))
        editor.setTable(table, format);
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
        {u"foreground"_s, chars.foreground().style() == Qt::NoBrush ? QString() : chars.foreground().color().name(QColor::HexArgb)},
        {u"codeBlock"_s, isCodeBlock(block)},
    };
    if (const QTextTable *table = cursor.currentTable()) {
        const QTextTableFormat tableFormat = table->format();
        out.insert(u"tableBorder"_s, tableFormat.border());
        out.insert(u"tableBorderColor"_s, tableFormat.borderBrush().color().name(QColor::HexArgb));
        out.insert(u"tableCellPadding"_s, tableFormat.cellPadding());
        out.insert(u"tableBottomMargin"_s, tableFormat.bottomMargin());
    }
    return out;
}
