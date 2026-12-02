#include "MarkdownDocument.h"
#include "MarkdownImport.h"
#include "MarkdownStyle.h"
#include "MarkdownWriter.h"
#include <QFont>
#include <QFontDatabase>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>
#include <QTimer>

using namespace Qt::StringLiterals;
using MarkdownSource::Segment;
using MarkdownSource::Split;

namespace
{
// Source text shows in the system's fixed-width font, as the reader shows code.
QTextCharFormat rawFormat(QTextCharFormat format)
{
    format.setProperty(MarkdownWriter::RawTextProperty, true);
    format.setFontFamilies(QFontDatabase::systemFont(QFontDatabase::FixedFont).families());
    format.setFontFixedPitch(true);
    return format;
}

void markSegment(QTextBlock block, int segment)
{
    QTextBlockFormat format;
    format.setProperty(MarkdownWriter::SegmentProperty, segment);
    for (; block.isValid(); block = block.next()) {
        QTextCursor cursor(block);
        cursor.mergeBlockFormat(format);
        if (QTextTable *table = cursor.currentTable(); table && !table->format().hasProperty(MarkdownWriter::SegmentProperty)) {
            QTextTableFormat tableFormat = table->format();
            tableFormat.setProperty(MarkdownWriter::SegmentProperty, segment);
            table->setFormat(tableFormat);
        }
    }
}

// Puts each protected source span back in place of its placeholder, as source text.
void restoreSpans(QTextDocument *document, QTextBlock block, const QStringList &spans)
{
    QList<std::pair<int, int>> found;
    for (; block.isValid(); block = block.next()) {
        const QString text = block.text();
        for (qsizetype index = 0; index < text.size(); ++index) {
            const int span = text[index].unicode() - MarkdownSource::firstPlaceholder;
            if (span >= 0 && span < spans.size())
                found.append({block.position() + int(index), span});
        }
    }
    static const QRegularExpression lineBreak(u"\r\n|\r|\n"_s);
    for (auto it = found.crbegin(); it != found.crend(); ++it) {
        QTextCursor cursor(document);
        cursor.setPosition(it->first);
        cursor.setPosition(it->first + 1, QTextCursor::KeepAnchor);
        const QTextCharFormat format = rawFormat(cursor.charFormat());
        cursor.insertText(QString(spans[it->second]).replace(lineBreak, QString(QChar::LineSeparator)), format);
    }
}

bool isCodeBlock(const QTextBlock &block)
{
    const QTextBlockFormat format = block.blockFormat();
    return format.hasProperty(QTextFormat::BlockCodeFence) || format.hasProperty(QTextFormat::BlockCodeLanguage);
}

bool isRawBlock(const QTextBlock &block)
{
    return block.blockFormat().boolProperty(MarkdownWriter::RawBlockProperty);
}

// Makes an empty block a new paragraph that belongs to no source segment.
void makeParagraph(QTextCursor &cursor)
{
    cursor.setBlockFormat(QTextBlockFormat());
    cursor.setBlockCharFormat(QTextCharFormat());
}

// Applies the editing rules for an empty block that a line break created:
// - after a heading or a rule, it is a paragraph;
// - after the last line of source, such as a video's HTML, it is a paragraph;
// - after an empty last line of a code block, it is a paragraph and the empty line goes.
void leaveBlockFormat(QTextCursor &cursor)
{
    const QTextBlock block = cursor.block();
    const QTextBlock previous = block.previous();
    const QTextBlock next = block.next();
    QTextBlockFormat format = block.blockFormat();
    if (format.headingLevel() > 0 || format.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth)) {
        format.setHeadingLevel(0);
        format.clearProperty(QTextFormat::BlockTrailingHorizontalRulerWidth);
        cursor.setBlockFormat(format);
        QTextCharFormat charFormat = cursor.blockCharFormat();
        charFormat.clearProperty(QTextFormat::FontSizeAdjustment);
        charFormat.clearProperty(QTextFormat::FontWeight);
        cursor.setBlockCharFormat(charFormat);
    } else if (isRawBlock(block)) {
        const bool lastLine = !next.isValid() || !isRawBlock(next)
            || next.blockFormat().property(MarkdownWriter::SegmentProperty) != format.property(MarkdownWriter::SegmentProperty);
        if (lastLine)
            makeParagraph(cursor);
    } else if (isCodeBlock(block) && (!next.isValid() || !isCodeBlock(next)) && previous.isValid() && isCodeBlock(previous) && previous.text().isEmpty()) {
        QTextCursor emptyLine(previous);
        if (previous.position() > 0) {
            emptyLine.setPosition(previous.position() - 1);
            emptyLine.setPosition(previous.position(), QTextCursor::KeepAnchor);
        } else {
            emptyLine.setPosition(previous.position() + 1, QTextCursor::KeepAnchor);
        }
        emptyLine.removeSelectedText();
        makeParagraph(cursor);
    }
}

bool hasBlankLine(const QString &separator)
{
    static const QRegularExpression blankLine(u"(?:\r\n|\r|\n)[ \t]*(?:\r\n|\r|\n)"_s);
    return separator.contains(blankLine);
}
}

MarkdownDocument::MarkdownDocument(QObject *parent)
    : QObject(parent)
{
}

QQuickTextDocument *MarkdownDocument::textDocument() const
{
    return m_textDocument;
}

void MarkdownDocument::setTextDocument(QQuickTextDocument *textDocument)
{
    if (m_textDocument == textDocument)
        return;
    if (QTextDocument *previous = document())
        previous->disconnect(this);
    m_textDocument = textDocument;
    if (QTextDocument *current = document()) {
        connect(current, &QTextDocument::contentsChanged, this, &MarkdownDocument::update);
        connect(current, &QTextDocument::contentsChange, this, [this](int position, int, int added) {
            endBlockFormatAfterBreak(position, added);
            scheduleRestyle();
        });
    }
    load();
    Q_EMIT textDocumentChanged();
}

QString MarkdownDocument::markdown() const
{
    return m_markdown;
}

void MarkdownDocument::setMarkdown(const QString &markdown)
{
    if (m_markdown == markdown)
        return;
    m_markdown = markdown;
    load();
    Q_EMIT markdownChanged();
}

MarkdownStyle *MarkdownDocument::style() const
{
    return m_style;
}

void MarkdownDocument::setStyle(MarkdownStyle *style)
{
    if (m_style == style)
        return;
    if (m_style)
        m_style->disconnect(this);
    m_style = style;
    if (m_style) {
        // A theme change while editing joins the last edit, so it adds no undo step.
        connect(m_style, &MarkdownStyle::restyleRequested, this, [this]() {
            restyle(true);
        });
    }
    restyle(true);
    Q_EMIT styleChanged();
}

QVariantList MarkdownDocument::codeBlocks() const
{
    return m_codeBlocks;
}

QVariantMap MarkdownDocument::formatAt(int position) const
{
    QTextDocument *source = document();
    if (!source)
        return {};
    QTextCursor cursor(source);
    cursor.setPosition(std::clamp(position, 0, source->characterCount() - 1));
    const QTextBlock block = cursor.block();
    // The character after the position, unless the position ends its block.
    if (cursor.position() < block.position() + block.length() - 1)
        cursor.movePosition(QTextCursor::NextCharacter);
    const QTextCharFormat format = cursor.charFormat();
    const QTextBlockFormat blockFormat = block.blockFormat();
    const bool shownAsSource = format.boolProperty(MarkdownWriter::RawTextProperty) || blockFormat.boolProperty(MarkdownWriter::RawBlockProperty);
    const bool codeBlock = blockFormat.hasProperty(QTextFormat::BlockCodeFence) || blockFormat.hasProperty(QTextFormat::BlockCodeLanguage);
    QString list;
    if (const QTextList *textList = block.textList()) {
        const auto style = textList->format().style();
        list = style == QTextListFormat::ListDisc || style == QTextListFormat::ListCircle || style == QTextListFormat::ListSquare ? u"bullet"_s : u"ordered"_s;
    }
    return {
        {u"bold"_s, !shownAsSource && blockFormat.headingLevel() == 0 && format.fontWeight() > QFont::Medium},
        {u"italic"_s, format.fontItalic()},
        {u"strikethrough"_s, format.fontStrikeOut()},
        {u"underline"_s, !format.isAnchor() && format.fontUnderline()},
        {u"code"_s, !shownAsSource && !codeBlock && format.fontFixedPitch()},
        {u"source"_s, shownAsSource},
        {u"link"_s, format.isAnchor() ? format.anchorHref() : QString()},
        {u"heading"_s, blockFormat.headingLevel()},
        {u"quote"_s, blockFormat.intProperty(QTextFormat::BlockQuoteLevel)},
        {u"list"_s, list},
        {u"codeBlock"_s, codeBlock},
        {u"table"_s, cursor.currentTable() != nullptr},
    };
}

QTextDocument *MarkdownDocument::document() const
{
    return m_textDocument ? m_textDocument->textDocument() : nullptr;
}

void MarkdownDocument::load()
{
    QTextDocument *target = document();
    if (!target)
        return;
    const QScopedValueRollback loading(m_loading, true);
    target->setUndoRedoEnabled(false);
    Split split = MarkdownSource::split(m_markdown);
    if (!build(split)) {
        // A segment that shows nothing, such as an unusual construct the importer drops, shows its
        // source instead. If the body still does not save unchanged, all of it shows as source.
        for (qsizetype index = 0; index < split.segments.size(); ++index) {
            if (index >= m_written.size() || m_written[index].isEmpty())
                split.segments[index].kind = Segment::Raw;
        }
        if (!build(split))
            build({{}, {{Segment::Raw, m_markdown, {}}}});
    }
    restyle(false);
    target->setUndoRedoEnabled(true);
    target->setModified(false);
}

// Loads the segments into the document. Returns whether the document writes the body unchanged.
bool MarkdownDocument::build(const Split &split)
{
    QTextDocument *target = document();
    m_split = split;
    m_written.clear();
    target->clear();
    if (m_markdown.isEmpty())
        return true;
    const QString definitions = MarkdownSource::referenceDefinitions(m_markdown);
    QTextCursor cursor(target);
    for (qsizetype index = 0; index < m_split.segments.size(); ++index) {
        const QTextBlock previous = target->lastBlock();
        const Segment &segment = m_split.segments[index];
        if (segment.kind == Segment::Raw || !insertRich(cursor, segment, definitions))
            insertRaw(cursor, segment.text, int(index));
        // Remove the empty block that a cleared document starts with, unless a table follows it.
        const QTextBlock first = target->firstBlock();
        if (index == 0 && first.text().isEmpty() && first.next().isValid() && !QTextCursor(first.next()).currentTable()) {
            QTextCursor leading(target);
            leading.setPosition(first.length(), QTextCursor::KeepAnchor);
            leading.removeSelectedText();
            markSegment(target->firstBlock(), 0);
        } else {
            markSegment(previous.next(), int(index));
        }
    }

    const QList<MarkdownWriter::Item> items = MarkdownWriter::items(*target);
    m_written = QStringList(m_split.segments.size());
    for (qsizetype start = 0; start < items.size();) {
        const int segment = MarkdownWriter::segment(items[start]);
        qsizetype end = start;
        while (end < items.size() && MarkdownWriter::segment(items[end]) == segment)
            ++end;
        if (segment >= 0 && segment < m_written.size() && m_written[segment].isEmpty())
            m_written[segment] = MarkdownWriter::write(items.mid(start, end - start));
        start = end;
    }
    return std::none_of(m_written.cbegin(),
                        m_written.cend(),
                        [](const QString &written) {
                            return written.isEmpty();
                        })
        && serialize() == m_markdown;
}

void MarkdownDocument::insertRaw(QTextCursor &cursor, const QString &text, int segment)
{
    static const QRegularExpression lineBreak(u"\r\n|\r|\n"_s);
    QTextBlockFormat blockFormat;
    blockFormat.setProperty(MarkdownWriter::RawBlockProperty, true);
    blockFormat.setProperty(MarkdownWriter::SegmentProperty, segment);
    blockFormat.setNonBreakableLines(false);
    const QTextCharFormat charFormat = rawFormat({});
    cursor.movePosition(QTextCursor::End);
    for (const QString &line : text.split(lineBreak)) {
        cursor.insertBlock(blockFormat, charFormat);
        cursor.insertText(line, charFormat);
    }
}

// Imports a segment after the last block. Returns false when its text cannot be protected.
bool MarkdownDocument::insertRich(QTextCursor &cursor, const Segment &segment, const QString &definitions)
{
    QString source = segment.text;
    QStringList spans;
    if (segment.kind == Segment::Rich && !MarkdownSource::protect(segment.text, &source, &spans))
        return false;
    QTextDocument *target = document();
    const QTextBlock previous = target->lastBlock();
    cursor.movePosition(QTextCursor::End);
    cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
    const int start = cursor.position();
    // The importer merges the first imported block into the current one and drops its block
    // format, so a placeholder paragraph goes first and is removed with its line break.
    if (segment.kind == Segment::Rich && !definitions.isEmpty())
        source += u"\n\n"_s + definitions;
    cursor.insertMarkdown(u"x\n\n"_s + source, MarkdownImport::features);
    QTextCursor placeholder(target);
    placeholder.setPosition(start - 1);
    placeholder.setPosition(start + 1, QTextCursor::KeepAnchor);
    placeholder.removeSelectedText();
    if (!spans.isEmpty())
        restoreSpans(target, previous.next(), spans);
    return true;
}

QString MarkdownDocument::serialize() const
{
    QTextDocument *source = document();
    if (!source)
        return m_markdown;
    struct Part {
        int segment;
        bool first;
        QString text;
    };
    QList<Part> parts;
    QSet<int> seen;
    const QList<MarkdownWriter::Item> items = MarkdownWriter::items(*source);
    for (qsizetype start = 0; start < items.size();) {
        int segment = MarkdownWriter::segment(items[start]);
        qsizetype end = start;
        while (end < items.size() && MarkdownWriter::segment(items[end]) == segment)
            ++end;
        const QString written = MarkdownWriter::write(items.mid(start, end - start));
        start = end;
        if (segment >= m_split.segments.size())
            segment = -1;
        const bool first = segment >= 0 && !seen.contains(segment);
        seen.insert(segment);
        const QString text = first && segment < m_written.size() && written == m_written[segment] ? m_split.segments[segment].text : written;
        if (!text.isEmpty())
            parts.append({segment, first, text});
    }
    if (parts.isEmpty())
        return m_split.segments.isEmpty() ? m_split.prefix : QString();

    QString out = m_split.prefix;
    const QString trailing = m_split.segments.isEmpty() ? QString() : m_split.segments.last().separator;
    for (qsizetype index = 0; index < parts.size(); ++index) {
        const Part &part = parts[index];
        out += part.text;
        if (index + 1 == parts.size()) {
            out += trailing;
            continue;
        }
        const Part &next = parts[index + 1];
        const QString separator = part.segment >= 0 ? m_split.segments[part.segment].separator : QString();
        // Neighbours from the source keep the text between them; other parts get a blank line.
        if (part.first && next.first && part.segment >= 0 && next.segment == part.segment + 1)
            out += separator;
        else
            out += hasBlankLine(separator) ? separator : u"\n\n"_s;
    }
    return out;
}

void MarkdownDocument::update()
{
    if (m_loading)
        return;
    const QString next = serialize();
    if (next == m_markdown)
        return;
    m_markdown = next;
    Q_EMIT markdownChanged();
}

// After a line break, an empty new block leaves formatting that should not continue, as in other
// editors. The change waits for the edit to finish, because the document is still changing.
void MarkdownDocument::endBlockFormatAfterBreak(int position, int added)
{
    QTextDocument *target = document();
    if (m_loading || !target || added <= 0)
        return;
    QList<QTextCursor> blocks;
    for (QTextBlock block = target->findBlock(position).next(); block.isValid() && block.position() <= position + added; block = block.next()) {
        if (block.text().isEmpty())
            blocks.append(QTextCursor(block));
    }
    if (blocks.isEmpty())
        return;
    QTimer::singleShot(0, this, [blocks]() mutable {
        for (QTextCursor &cursor : blocks) {
            if (cursor.block().isValid() && cursor.block().text().isEmpty())
                leaveBlockFormat(cursor);
        }
    });
}

// Applies the style after an edit, when the document has stopped changing. The restyle joins the
// edit, so undo and redo restore styled text and need no restyle of their own; a restyle after
// them would clear the redo history.
void MarkdownDocument::scheduleRestyle()
{
    if (m_loading || m_styling || m_restylePending)
        return;
    m_restylePending = true;
    QTimer::singleShot(0, this, [this]() {
        m_restylePending = false;
        restyle(true);
    });
}

void MarkdownDocument::restyle(bool joinPrevious)
{
    QTextDocument *target = document();
    if (!target)
        return;
    if (m_style) {
        const QScopedValueRollback styling(m_styling, true);
        const bool modified = target->isModified();
        m_style->apply(target, joinPrevious);
        target->setModified(modified);
    }
    updateCodeBlocks();
}

void MarkdownDocument::updateCodeBlocks()
{
    QVariantList found;
    QTextDocument *target = document();
    for (QTextBlock block = target ? target->begin() : QTextBlock(); block.isValid(); block = block.next()) {
        if (!isCodeBlock(block) || QTextCursor(block).currentTable())
            continue;
        const QTextBlockFormat format = block.blockFormat();
        const int quote = format.intProperty(QTextFormat::BlockQuoteLevel);
        QTextBlock last = block;
        while (last.next().isValid() && isCodeBlock(last.next()) && last.next().blockFormat().intProperty(QTextFormat::BlockQuoteLevel) == quote)
            last = last.next();
        found.append(QVariantMap{
            {u"start"_s, block.position()},
            {u"end"_s, last.position() + last.length() - 1},
            {u"language"_s, format.stringProperty(QTextFormat::BlockCodeLanguage)},
            {u"quoteLevel"_s, quote},
        });
        block = last;
    }
    if (found == m_codeBlocks)
        return;
    m_codeBlocks = found;
    Q_EMIT codeBlocksChanged();
}
