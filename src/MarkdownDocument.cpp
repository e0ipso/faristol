#include "MarkdownDocument.h"
#include "MarkdownImport.h"
#include "MarkdownStyle.h"
#include "MarkdownWriter.h"
#include <QFont>
#include <QFontDatabase>
#include <QImage>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>
#include <QTimer>
#include <algorithm>
#include <functional>
#include <optional>

using namespace Qt::StringLiterals;
using MarkdownSource::Segment;
using MarkdownSource::Split;

namespace
{
// The source of a loaded image that links a Joplin resource, on the text that shows that source,
// so the image can show once the resource loads (JOPL-0185) (QString).
constexpr int ResourceImageProperty = QTextFormat::UserProperty + 0x180;

// Image syntax that links a Joplin resource, ![alt](:/id): the alt text and the resource ID.
const QRegularExpression &resourceImagePattern()
{
    static const QRegularExpression pattern(u"^!\\[([^\\]\\r\\n]*)\\]\\(:/([0-9a-f]{32})\\)$"_s);
    return pattern;
}

// The picture at a data: URL or in a local file, or a null image.
QImage pictureAt(const QUrl &source)
{
    if (source.isLocalFile())
        return QImage(source.toLocalFile());
    if (source.scheme() != u"data"_s)
        return {};
    const QByteArray encoded = source.toEncoded();
    const qsizetype comma = encoded.indexOf(',');
    if (comma < 0)
        return {};
    const QByteArray header = encoded.sliced(5, comma - 5);
    const QByteArray payload = QByteArray::fromPercentEncoding(encoded.sliced(comma + 1));
    return QImage::fromData(header.endsWith(";base64") ? QByteArray::fromBase64(payload) : payload);
}

// Adds the picture of the images named `href`, such as ":/id", to the document's resources. Qt
// Quick sizes an image by its name resolved against the base URL, which a TextEdit sets, but
// QTextImageHandler paints it by the name with ":/" read as "qrc:/".
void addPicture(QTextDocument *document, const QString &href, const QImage &picture)
{
    document->addResource(QTextDocument::ImageResource, document->baseUrl().resolved(QUrl(href)), picture);
    document->addResource(QTextDocument::ImageResource, QUrl(u"qrc"_s + href), picture);
}

// An image named `href` that shows as wide as its picture but at most as wide as the text column.
// The layout applies the limit, so the image follows the column when the editor narrows or widens
// without a format change, an undo step or a change to the Markdown (JOPL-0192).
QTextImageFormat columnImage(const QString &href, const QString &alt)
{
    QTextImageFormat format;
    format.setName(href);
    format.setProperty(QTextFormat::ImageAltText, alt);
    format.setMaximumWidth(QTextLength(QTextLength::PercentageLength, 100));
    return format;
}

// An inline link typed at the end of the text, [label](destination), where the destination is a web
// URL or a Joplin internal link. The label has no brackets and the syntax is not image syntax.
const QRegularExpression &typedLinkPattern()
{
    static const QRegularExpression pattern(u"(?<!!)\\[([^\\[\\]\\x{2028}]+)\\]\\((https?://[^\\s()<>\\x{2028}]+|:/[0-9a-f]{32})\\)$"_s);
    return pattern;
}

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
        QTextCharFormat format = rawFormat(cursor.charFormat());
        const QString text = QString(spans[it->second]).replace(lineBreak, QString(QChar::LineSeparator));
        if (resourceImagePattern().match(text).hasMatch())
            format.setProperty(ResourceImageProperty, text);
        cursor.insertText(text, format);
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

bool isBullet(QTextListFormat::Style style)
{
    return style == QTextListFormat::ListDisc || style == QTextListFormat::ListCircle || style == QTextListFormat::ListSquare;
}

bool isTask(const QTextBlock &block)
{
    return block.textList() && block.blockFormat().marker() != QTextBlockFormat::MarkerType::NoMarker;
}

// Whether text in the block takes inline formatting: code and source show their text as written.
bool takesInlineFormat(const QTextBlock &block)
{
    return !isRawBlock(block) && !isCodeBlock(block);
}

QVariantMap selection(int start, int end)
{
    return {{u"start"_s, start}, {u"end"_s, end}};
}

// Sets or clears an inline format: "bold", "italic", "code" or "link" (with its target).
void setInline(QTextCharFormat &format, const QString &name, bool on, const QString &href = {})
{
    if (name == u"bold"_s) {
        if (on)
            format.setFontWeight(QFont::Bold);
        else
            format.clearProperty(QTextFormat::FontWeight);
    } else if (name == u"italic"_s) {
        if (on)
            format.setFontItalic(true);
        else
            format.clearProperty(QTextFormat::FontItalic);
    } else if (name == u"code"_s) {
        // The style sets the fixed-width font of the note style.
        if (on) {
            format.setFontFixedPitch(true);
            format.setFontFamilies(QFontDatabase::systemFont(QFontDatabase::FixedFont).families());
        } else {
            format.clearProperty(QTextFormat::FontFixedPitch);
            format.clearProperty(QTextFormat::FontFamilies);
        }
    } else if (name == u"link"_s) {
        if (on) {
            format.setAnchor(true);
            format.setAnchorHref(href);
            format.setFontUnderline(true);
        } else {
            for (const int property :
                 {QTextFormat::IsAnchor, QTextFormat::AnchorHref, QTextFormat::FontUnderline, QTextFormat::ForegroundBrush, QTextFormat::TextToolTip})
                format.clearProperty(property);
        }
    }
}

// The character format of a heading of the level, as the editor loads one from Markdown.
QTextCharFormat headingFormat(int level)
{
    QTextCharFormat out;
    if (level <= 0)
        return out;
    QTextDocument document;
    QTextCursor(&document).insertMarkdown(QString(level, u'#') + u" x"_s, MarkdownImport::features);
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        if (block.blockFormat().headingLevel() != level || block.begin().atEnd())
            continue;
        const QTextCharFormat imported = block.begin().fragment().charFormat();
        for (const int property : {QTextFormat::FontSizeAdjustment, QTextFormat::FontWeight}) {
            if (imported.hasProperty(property))
                out.setProperty(property, imported.property(property));
        }
        break;
    }
    return out;
}

// Replaces the heading character format of the block's text and of its empty-block format.
void setHeadingChars(QTextCursor &cursor, const QTextBlock &block, int level)
{
    const QTextCharFormat heading = headingFormat(level);
    const auto adjust = [&heading](QTextCharFormat format) {
        format.clearProperty(QTextFormat::FontSizeAdjustment);
        format.clearProperty(QTextFormat::FontWeight);
        format.merge(heading);
        return format;
    };
    QList<std::tuple<int, int, QTextCharFormat>> changes;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (fragment.isValid() && !fragment.charFormat().isImageFormat())
            changes.append({fragment.position(), fragment.position() + fragment.length(), adjust(fragment.charFormat())});
    }
    for (const auto &[start, end, format] : std::as_const(changes)) {
        cursor.setPosition(start);
        cursor.setPosition(end, QTextCursor::KeepAnchor);
        cursor.setCharFormat(format);
    }
    cursor.setPosition(block.position());
    cursor.setBlockCharFormat(adjust(block.charFormat()));
}

// Takes the block out of its list, if it is in one, and makes it a top-level block.
void leaveList(const QTextBlock &block)
{
    if (QTextList *list = block.textList())
        list->remove(block);
}

// The block format without list, heading or code properties, as for a paragraph.
QTextBlockFormat paragraphFormat(QTextBlockFormat format)
{
    for (const int property : {int(QTextFormat::BlockIndent),
                               int(QTextFormat::BlockMarker),
                               int(QTextFormat::HeadingLevel),
                               int(QTextFormat::BlockCodeFence),
                               int(QTextFormat::BlockCodeLanguage),
                               int(QTextFormat::BlockNonBreakableLines)})
        format.clearProperty(property);
    return format;
}

// Gives the block's text and its empty-block format the plain character format.
void setPlainChars(QTextCursor &cursor, const QTextBlock &block)
{
    cursor.setPosition(block.position());
    cursor.setPosition(block.position() + block.length() - 1, QTextCursor::KeepAnchor);
    cursor.setCharFormat(QTextCharFormat());
    cursor.setPosition(block.position());
    cursor.setBlockCharFormat(QTextCharFormat());
}

// The name of a dropped file as image alt text or link text that the reader matches: no brackets,
// backslashes or line breaks.
QString attachmentLabel(QString title)
{
    title.replace(u'[', u'(').replace(u']', u')').remove(u'\\');
    title.replace(u'\r', u' ').replace(u'\n', u' ');
    return title.trimmed();
}

// Whether the block is part of a run that only shows source or code, where an attachment cannot go.
bool keepsSource(const QTextBlock &block)
{
    return isRawBlock(block) || isCodeBlock(block);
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
        connect(current, &QTextDocument::contentsChange, this, [this](int position, int removed, int added) {
            endBlockFormatAfterBreak(position, added);
            endTypedLink(position, removed, added);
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

QStringList MarkdownDocument::resourceImageIds() const
{
    return m_resourceImageIds;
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
        list = isBullet(textList->format().style()) ? u"bullet"_s : u"ordered"_s;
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
        {u"task"_s, isTask(block)},
        {u"codeBlock"_s, codeBlock},
        {u"table"_s, cursor.currentTable() != nullptr},
    };
}

QVariantMap MarkdownDocument::formatOf(int start, int end) const
{
    QTextDocument *source = document();
    if (!source)
        return {};
    const int last = source->characterCount() - 1;
    const int from = std::clamp(std::min(start, end), 0, last);
    const int to = std::clamp(std::max(start, end), 0, last);
    if (from == to)
        return formatAt(from);

    bool bold = true, italic = true, strikethrough = true, underline = true, code = true;
    bool shownAsSource = false, table = false, anyText = false;
    std::optional<QString> link;
    std::optional<QVariantMap> blocks;
    const auto common = [](std::optional<QVariantMap> &all, const QVariantMap &one) {
        if (!all) {
            all = one;
            return;
        }
        for (auto it = all->begin(); it != all->end(); ++it) {
            if (it.value() != one.value(it.key()))
                it.value() = it.value().typeId() == QMetaType::Bool ? QVariant(false)
                    : it.value().typeId() == QMetaType::Int         ? QVariant(0)
                                                                    : QVariant(QString());
        }
    };
    for (const QTextBlock &block : blocksIn(start, end)) {
        const QTextBlockFormat blockFormat = block.blockFormat();
        const bool rawBlock = isRawBlock(block);
        const bool codeBlock = isCodeBlock(block);
        table |= QTextCursor(block).currentTable() != nullptr;
        shownAsSource |= rawBlock;
        QString list;
        if (const QTextList *textList = block.textList())
            list = isBullet(textList->format().style()) ? u"bullet"_s : u"ordered"_s;
        common(blocks,
               {
                   {u"heading"_s, blockFormat.headingLevel()},
                   {u"quote"_s, blockFormat.intProperty(QTextFormat::BlockQuoteLevel)},
                   {u"list"_s, list},
                   {u"task"_s, isTask(block)},
                   {u"codeBlock"_s, codeBlock},
               });
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || fragment.position() + fragment.length() <= from || fragment.position() >= to)
                continue;
            const QTextCharFormat format = fragment.charFormat();
            const bool raw = rawBlock || format.boolProperty(MarkdownWriter::RawTextProperty);
            shownAsSource |= raw;
            anyText = true;
            bold &= !raw && blockFormat.headingLevel() == 0 && format.fontWeight() > QFont::Medium;
            italic &= format.fontItalic();
            strikethrough &= format.fontStrikeOut();
            underline &= !format.isAnchor() && format.fontUnderline();
            code &= !raw && !codeBlock && format.fontFixedPitch();
            const QString href = format.isAnchor() ? format.anchorHref() : QString();
            link = !link || *link == href ? href : QString();
        }
    }
    QVariantMap out = blocks.value_or(QVariantMap{});
    out.insert({
        {u"bold"_s, anyText && bold},
        {u"italic"_s, anyText && italic},
        {u"strikethrough"_s, anyText && strikethrough},
        {u"underline"_s, anyText && underline},
        {u"code"_s, anyText && code},
        {u"source"_s, shownAsSource},
        {u"link"_s, link.value_or(QString())},
        {u"table"_s, table},
    });
    return out;
}

QList<QTextBlock> MarkdownDocument::blocksIn(int start, int end) const
{
    QList<QTextBlock> out;
    QTextDocument *source = document();
    if (!source)
        return out;
    const int last = source->characterCount() - 1;
    const int from = std::clamp(std::min(start, end), 0, last);
    const int to = std::clamp(std::max(start, end), 0, last);
    // A selection that ends where a block starts does not include that block.
    const QTextBlock lastBlock = source->findBlock(to > from ? to - 1 : to);
    for (QTextBlock block = source->findBlock(from); block.isValid(); block = block.next()) {
        out.append(block);
        if (block == lastBlock)
            break;
    }
    return out;
}

QList<QTextBlock> MarkdownDocument::editableBlocks(int start, int end) const
{
    QList<QTextBlock> out;
    for (const QTextBlock &block : blocksIn(start, end)) {
        if (!isRawBlock(block) && !QTextCursor(block).currentTable())
            out.append(block);
    }
    return out;
}

QVariantMap MarkdownDocument::applyBlocks(int start, int end, const std::function<void(QTextCursor &, const QList<QTextBlock> &)> &change)
{
    QTextDocument *target = document();
    const QList<QTextBlock> blocks = editableBlocks(start, end);
    if (!target || blocks.isEmpty())
        return {};
    const QScopedValueRollback commanding(m_commanding, true);
    QTextCursor cursor(target);
    cursor.beginEditBlock();
    change(cursor, blocks);
    cursor.endEditBlock();
    return selection(std::min(start, end), std::max(start, end));
}

std::pair<int, int> MarkdownDocument::wordAt(int position) const
{
    QTextCursor cursor(document());
    cursor.setPosition(position);
    cursor.select(QTextCursor::WordUnderCursor);
    if (cursor.selectedText().trimmed().isEmpty())
        return {position, position};
    return {cursor.selectionStart(), cursor.selectionEnd()};
}

// The extent of the link at the position, or an empty range when there is none.
std::pair<int, int> MarkdownDocument::linkAt(int position) const
{
    QTextCursor cursor(document());
    cursor.setPosition(position);
    const QTextBlock block = cursor.block();
    QString href;
    for (const int at : {position, position + 1}) {
        cursor.setPosition(std::min(at, block.position() + block.length() - 1));
        if (cursor.charFormat().isAnchor() && cursor.position() > block.position()) {
            href = cursor.charFormat().anchorHref();
            break;
        }
    }
    if (href.isEmpty())
        return {position, position};
    int start = -1, end = -1;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        const bool linked = fragment.isValid() && fragment.charFormat().isAnchor() && fragment.charFormat().anchorHref() == href;
        const int fragmentEnd = fragment.position() + fragment.length();
        if (linked && start < 0 && fragmentEnd >= position)
            start = fragment.position();
        if (linked && start >= 0)
            end = fragmentEnd;
        else if (start >= 0)
            break;
    }
    if (start < 0 || start > position || end < position)
        return {position, position};
    return {start, end};
}

QVariantMap MarkdownDocument::formatInline(const QString &name, bool on, int from, int to, const QString &href)
{
    QTextDocument *target = document();
    QList<std::tuple<int, int, QTextCharFormat>> changes;
    for (const QTextBlock &block : blocksIn(from, to)) {
        if (!takesInlineFormat(block) || (name == u"bold"_s && block.blockFormat().headingLevel() > 0))
            continue;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || fragment.charFormat().isImageFormat() || fragment.charFormat().boolProperty(MarkdownWriter::RawTextProperty))
                continue;
            const int start = std::max(from, fragment.position());
            const int end = std::min(to, fragment.position() + fragment.length());
            if (start >= end)
                continue;
            QTextCharFormat format = fragment.charFormat();
            setInline(format, name, on, href);
            changes.append({start, end, format});
        }
    }
    if (changes.isEmpty())
        return {};
    const QScopedValueRollback commanding(m_commanding, true);
    QTextCursor cursor(target);
    cursor.beginEditBlock();
    for (const auto &[start, end, format] : std::as_const(changes)) {
        cursor.setPosition(start);
        cursor.setPosition(end, QTextCursor::KeepAnchor);
        cursor.setCharFormat(format);
    }
    cursor.endEditBlock();
    return selection(from, to);
}

// Inserts text with the format at the position, where a word to format is missing.
QVariantMap MarkdownDocument::insertFormatted(int position, const QString &text, const QString &name, const QString &href)
{
    QTextDocument *target = document();
    QTextCursor cursor(target);
    cursor.setPosition(position);
    if (text.isEmpty() || !takesInlineFormat(cursor.block()))
        return {};
    QTextCharFormat format = cursor.charFormat();
    if (format.isImageFormat())
        format = QTextCharFormat();
    format.clearProperty(MarkdownWriter::RawTextProperty);
    setInline(format, u"link"_s, false);
    setInline(format, name, true, href);
    const QScopedValueRollback commanding(m_commanding, true);
    cursor.beginEditBlock();
    cursor.insertText(text, format);
    cursor.endEditBlock();
    return selection(position, position + int(text.size()));
}

QVariantMap MarkdownDocument::toggleInline(const QString &format, int start, int end, const QString &placeholder)
{
    if (!document() || (format != u"bold"_s && format != u"italic"_s && format != u"code"_s))
        return {};
    const int last = document()->characterCount() - 1;
    int from = std::clamp(std::min(start, end), 0, last);
    int to = std::clamp(std::max(start, end), 0, last);
    const bool caret = from == to;
    if (caret)
        std::tie(from, to) = wordAt(from);
    if (from == to)
        return insertFormatted(from, placeholder, format, {});
    const bool on = !formatOf(from, to).value(format).toBool();
    const QVariantMap done = formatInline(format, on, from, to, {});
    return done.isEmpty() || !caret ? done : selection(start, start);
}

QVariantMap MarkdownDocument::setLink(int start, int end, const QString &href)
{
    if (!document())
        return {};
    const QString target = href.trimmed();
    const int last = document()->characterCount() - 1;
    int from = std::clamp(std::min(start, end), 0, last);
    int to = std::clamp(std::max(start, end), 0, last);
    const bool caret = from == to;
    if (caret) {
        std::tie(from, to) = linkAt(from);
        if (from == to)
            std::tie(from, to) = wordAt(from);
    }
    if (from == to)
        return insertLink(from, target, target);
    const QVariantMap done = formatInline(u"link"_s, !target.isEmpty(), from, to, target);
    if (!done.isEmpty() && !target.isEmpty())
        markLinkEnd(to);
    return done.isEmpty() || !caret ? done : selection(start, start);
}

QVariantMap MarkdownDocument::insertLink(int position, const QString &label, const QString &href)
{
    const QString target = href.trimmed();
    if (!document() || target.isEmpty() || position < 0 || position >= document()->characterCount())
        return {};
    const QVariantMap done = insertFormatted(position, label, u"link"_s, target);
    if (!done.isEmpty())
        markLinkEnd(position + int(label.size()));
    return done;
}

QVariantMap MarkdownDocument::linkTypedSyntax(int position)
{
    QTextDocument *target = document();
    if (!target || position <= 0 || position >= target->characterCount())
        return {};
    const QTextBlock block = target->findBlock(position - 1);
    if (!takesInlineFormat(block))
        return {};
    const auto match = typedLinkPattern().match(block.text().first(position - block.position()));
    if (!match.hasMatch())
        return {};
    const int start = block.position() + int(match.capturedStart());
    // Code and source show their text as written, and an image or a link is not typed text.
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid() || fragment.position() + fragment.length() <= start || fragment.position() >= position)
            continue;
        const QTextCharFormat format = fragment.charFormat();
        if (format.isImageFormat() || format.isAnchor() || format.fontFixedPitch() || format.boolProperty(MarkdownWriter::RawTextProperty))
            return {};
    }
    const int labelEnd = start + 1 + int(match.capturedLength(1));
    QTextCharFormat link;
    setInline(link, u"link"_s, true, match.captured(2));
    const QScopedValueRollback commanding(m_commanding, true);
    QTextCursor cursor(target);
    cursor.beginEditBlock();
    cursor.setPosition(labelEnd);
    cursor.setPosition(position, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    cursor.setPosition(start);
    cursor.setPosition(start + 1, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    cursor.setPosition(labelEnd - 1, QTextCursor::KeepAnchor);
    cursor.mergeCharFormat(link);
    cursor.endEditBlock();
    markLinkEnd(labelEnd - 1);
    return selection(labelEnd - 1, labelEnd - 1);
}

QVariantMap MarkdownDocument::setHeading(int start, int end, int level)
{
    level = std::clamp(level, 0, 6);
    return applyBlocks(start, end, [level](QTextCursor &cursor, const QList<QTextBlock> &blocks) {
        const bool all = level > 0 && std::all_of(blocks.cbegin(), blocks.cend(), [level](const QTextBlock &block) {
                             return isCodeBlock(block) || block.blockFormat().headingLevel() == level;
                         });
        const int wanted = all ? 0 : level;
        for (const QTextBlock &block : blocks) {
            if (isCodeBlock(block))
                continue;
            const bool heading = block.blockFormat().headingLevel() > 0;
            leaveList(block);
            QTextBlockFormat format = paragraphFormat(block.blockFormat());
            if (wanted > 0)
                format.setHeadingLevel(wanted);
            cursor.setPosition(block.position());
            cursor.setBlockFormat(format);
            // Normal text keeps its bold text; a heading's text gets the heading size and weight.
            if (heading || wanted > 0)
                setHeadingChars(cursor, block, wanted);
        }
    });
}

QVariantMap MarkdownDocument::toggleList(const QString &kind, int start, int end)
{
    if (kind != u"bullet"_s && kind != u"ordered"_s && kind != u"task"_s)
        return {};
    const bool ordered = kind == u"ordered"_s;
    const auto matches = [ordered, kind](const QTextBlock &block) {
        const QTextList *list = block.textList();
        return list && isBullet(list->format().style()) != ordered && (kind == u"ordered"_s || isTask(block) == (kind == u"task"_s));
    };
    return applyBlocks(start, end, [&](QTextCursor &cursor, const QList<QTextBlock> &blocks) {
        QList<QTextBlock> items;
        std::copy_if(blocks.cbegin(), blocks.cend(), std::back_inserter(items), [](const QTextBlock &block) {
            return !isCodeBlock(block);
        });
        if (items.isEmpty())
            return;
        if (std::all_of(items.cbegin(), items.cend(), matches)) {
            for (const QTextBlock &block : std::as_const(items)) {
                leaveList(block);
                cursor.setPosition(block.position());
                cursor.setBlockFormat(paragraphFormat(block.blockFormat()));
            }
            return;
        }
        // Items join a list of the same kind right before them, so its numbering continues.
        QTextList *list = nullptr;
        const QTextBlock previous = items.constFirst().previous();
        if (QTextList *before = previous.textList(); before && isBullet(before->format().style()) != ordered && before->format().indent() == 1)
            list = before;
        QTextListFormat listFormat;
        listFormat.setStyle(ordered ? QTextListFormat::ListDecimal : QTextListFormat::ListDisc);
        listFormat.setIndent(1);
        if (ordered)
            listFormat.setStart(1);
        for (const QTextBlock &block : std::as_const(items)) {
            const bool checked = block.blockFormat().marker() == QTextBlockFormat::MarkerType::Checked;
            const bool heading = block.blockFormat().headingLevel() > 0;
            leaveList(block);
            QTextBlockFormat format = paragraphFormat(block.blockFormat());
            if (kind == u"task"_s)
                format.setMarker(checked ? QTextBlockFormat::MarkerType::Checked : QTextBlockFormat::MarkerType::Unchecked);
            cursor.setPosition(block.position());
            cursor.setBlockFormat(format);
            // A list item shows its text at the size of text; only a heading's text changes.
            if (heading)
                setHeadingChars(cursor, block, 0);
            if (list)
                list->add(block);
            else
                list = cursor.createList(listFormat);
        }
    });
}

QVariantMap MarkdownDocument::toggleCodeBlock(int start, int end)
{
    return applyBlocks(start, end, [](QTextCursor &cursor, const QList<QTextBlock> &blocks) {
        const bool all = std::all_of(blocks.cbegin(), blocks.cend(), isCodeBlock);
        for (const QTextBlock &block : blocks) {
            if (!all && isCodeBlock(block))
                continue;
            leaveList(block);
            QTextBlockFormat format = paragraphFormat(block.blockFormat());
            if (!all)
                format.setProperty(QTextFormat::BlockCodeFence, u"`"_s);
            cursor.setPosition(block.position());
            cursor.setBlockFormat(format);
            setPlainChars(cursor, block);
        }
    });
}

int MarkdownDocument::reserveInsertion(int position)
{
    QTextDocument *target = document();
    if (!target)
        return 0;
    QTextCursor cursor(target);
    cursor.setPosition(std::clamp(position, 0, target->characterCount() - 1));
    m_insertions.insert(++m_lastInsertion, cursor);
    return m_lastInsertion;
}

void MarkdownDocument::releaseInsertion(int reservation)
{
    m_insertions.remove(reservation);
}

// Where an attachment in a paragraph of its own goes: at the position, or after the code block,
// source lines or table that hold the position.
QTextCursor MarkdownDocument::blockInsertionPoint(QTextCursor cursor) const
{
    if (const QTextTable *table = cursor.currentTable()) {
        cursor.setPosition(table->lastPosition() + 1);
        return cursor;
    }
    QTextBlock block = cursor.block();
    if (!keepsSource(block))
        return cursor;
    const auto segment = block.blockFormat().property(MarkdownWriter::SegmentProperty);
    for (QTextBlock next = block.next(); next.isValid() && isRawBlock(next) == isRawBlock(block) && isCodeBlock(next) == isCodeBlock(block)
         && next.blockFormat().property(MarkdownWriter::SegmentProperty) == segment;
         next = next.next())
        block = next;
    cursor.setPosition(block.position() + block.length() - 1);
    return cursor;
}

QVariantMap MarkdownDocument::insertResource(int reservation, const QVariantMap &resource, const QUrl &image)
{
    QTextDocument *target = document();
    if (!target || !m_insertions.contains(reservation))
        return {};
    QTextCursor cursor = m_insertions.take(reservation);
    const auto id = resource.value(u"id"_s).toString();
    const auto mime = resource.value(u"mime"_s).toString();
    const auto href = u":/"_s + id;
    const auto label = attachmentLabel(resource.value(u"title"_s).toString());
    QImage picture;
    if (mime.startsWith(u"image/"_s) && image.isLocalFile())
        picture = QImage(image.toLocalFile());
    const bool media = !picture.isNull() || mime.startsWith(u"video/"_s);
    const auto syntax = u"!["_s + label + u"]("_s + href + u')';

    const QScopedValueRollback commanding(m_commanding, true);
    cursor.beginEditBlock();
    // An empty paragraph of its own at the position, without the format of the text around it.
    // The reader shows a resource as an image, a player or a card only on a line of its own
    // (JOPL-0191).
    cursor = blockInsertionPoint(cursor);
    if (!cursor.atBlockStart() || !cursor.block().text().isEmpty()) {
        if (!cursor.atBlockStart())
            cursor.insertBlock();
        if (!cursor.block().text().isEmpty()) {
            cursor.insertBlock();
            cursor.movePosition(QTextCursor::PreviousBlock);
        }
    }
    if (QTextList *list = cursor.block().textList())
        list->remove(cursor.block());
    makeParagraph(cursor);
    if (!picture.isNull()) {
        // The document draws the image from its resources, under the link's name.
        addPicture(target, href, picture);
        cursor.insertImage(columnImage(href, label));
    } else if (media) {
        cursor.insertText(syntax, rawFormat({}));
    } else {
        QTextCharFormat format;
        setInline(format, u"link"_s, true, href);
        cursor.insertText(label.isEmpty() ? href : label, format);
    }
    cursor.endEditBlock();
    return selection(cursor.position(), cursor.position());
}

bool MarkdownDocument::showResourceImage(const QString &id, const QUrl &source)
{
    QTextDocument *target = document();
    if (!target || !m_resourceImageIds.contains(id))
        return false;
    // Each image of the resource that still shows its loaded source. Equal images side by side
    // share one fragment. Text typed into the source keeps the property but no longer matches.
    struct Found {
        int position;
        int length;
        QString alt;
        QTextCharFormat format;
    };
    QList<Found> found;
    for (QTextBlock block = target->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            const QTextCharFormat format = fragment.charFormat();
            const QString syntax = format.stringProperty(ResourceImageProperty);
            const auto match = resourceImagePattern().match(syntax);
            const QString text = fragment.text();
            if (!match.hasMatch() || match.captured(2) != id || text.size() % syntax.size() != 0 || text != syntax.repeated(text.size() / syntax.size()))
                continue;
            for (qsizetype offset = 0; offset < text.size(); offset += syntax.size())
                found.append({fragment.position() + int(offset), int(syntax.size()), match.captured(1), format});
        }
    }
    const QImage picture = found.isEmpty() ? QImage() : pictureAt(source);
    if (picture.isNull()) {
        updateResourceImageIds();
        return false;
    }

    const QString href = u":/"_s + id;
    addPicture(target, href, picture);
    // A segment that saves unchanged keeps saving its source: the image writes the same syntax,
    // but the writer may spell the segment around it differently.
    const QStringList before = writeSegments();
    const bool undo = target->isUndoAvailable();
    const bool modified = target->isModified();
    {
        const QScopedValueRollback loading(m_loading, true);
        // With no edits to undo, showing the image is part of loading the body.
        if (!undo)
            target->setUndoRedoEnabled(false);
        QTextCursor cursor(target);
        cursor.beginEditBlock();
        for (auto it = found.crbegin(); it != found.crend(); ++it) {
            QTextImageFormat format = columnImage(href, it->alt);
            if (it->format.isAnchor()) {
                format.setAnchor(true);
                format.setAnchorHref(it->format.anchorHref());
            }
            cursor.setPosition(it->position);
            cursor.setPosition(it->position + it->length, QTextCursor::KeepAnchor);
            cursor.insertImage(format);
        }
        cursor.endEditBlock();
        const QStringList after = writeSegments();
        for (qsizetype segment = 0; segment < m_written.size() && segment < before.size(); ++segment) {
            if (!before[segment].isEmpty() && before[segment] == m_written[segment])
                m_written[segment] = after[segment];
        }
        restyle(undo);
        if (!undo)
            target->setUndoRedoEnabled(true);
        target->setModified(modified);
    }
    // An edited segment writes the image as the same syntax, but keep the Markdown in step.
    update();
    updateResourceImageIds();
    return true;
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
    // A new body has no place for the attachments that a drop on the previous one reserved.
    m_insertions.clear();
    m_typedLinkEnd = {};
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
    updateResourceImageIds();
}

void MarkdownDocument::updateResourceImageIds()
{
    QStringList found;
    QTextDocument *target = document();
    for (QTextBlock block = target ? target->begin() : QTextBlock(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QString syntax = it.fragment().charFormat().stringProperty(ResourceImageProperty);
            const QString id = resourceImagePattern().match(syntax).captured(2);
            if (!id.isEmpty() && !found.contains(id))
                found.append(id);
        }
    }
    if (found == m_resourceImageIds)
        return;
    m_resourceImageIds = found;
    Q_EMIT resourceImageIdsChanged();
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
        // A position, not a block: removing the import placeholder can end the last block's
        // QTextBlock, as next to a table, while the text at its position stays (JOPL-0180).
        const int previous = target->lastBlock().position();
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
            markSegment(target->findBlock(previous).next(), int(index));
        }
    }

    m_written = writeSegments();
    return std::none_of(m_written.cbegin(),
                        m_written.cend(),
                        [](const QString &written) {
                            return written.isEmpty();
                        })
        && serialize() == m_markdown;
}

// The writer's Markdown for the first run of each segment in the document.
QStringList MarkdownDocument::writeSegments() const
{
    QStringList written(m_split.segments.size());
    const QList<MarkdownWriter::Item> items = MarkdownWriter::items(*document());
    for (qsizetype start = 0; start < items.size();) {
        const int segment = MarkdownWriter::segment(items[start]);
        qsizetype end = start;
        while (end < items.size() && MarkdownWriter::segment(items[end]) == segment)
            ++end;
        if (segment >= 0 && segment < written.size() && written[segment].isEmpty())
            written[segment] = MarkdownWriter::write(items.mid(start, end - start));
        start = end;
    }
    return written;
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
    const int previous = target->lastBlock().position();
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
        restoreSpans(target, target->findBlock(previous).next(), spans);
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
        // The lists of the first and the last item, for list items that a command joined.
        const QTextList *firstList;
        const QTextList *lastList;
    };
    const auto listOf = [](const MarkdownWriter::Item &item) -> const QTextList * {
        return item.frame ? nullptr : item.block.textList();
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
        const QTextList *firstList = listOf(items[start]);
        const QTextList *lastList = listOf(items[end - 1]);
        start = end;
        if (segment >= m_split.segments.size())
            segment = -1;
        const bool first = segment >= 0 && !seen.contains(segment);
        seen.insert(segment);
        const QString text = first && segment < m_written.size() && written == m_written[segment] ? m_split.segments[segment].text : written;
        if (!text.isEmpty())
            parts.append({segment, first, text, firstList, lastList});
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
        // Items of one list stay one tight list, such as a paragraph that a command added to the list
        // before it. Neighbours from the source keep the text between them; other parts get a blank line.
        if (part.lastList && part.lastList == next.firstList)
            out += u'\n';
        else if (part.first && next.first && part.segment >= 0 && next.segment == part.segment + 1)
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
    if (m_loading || m_commanding || !target || added <= 0)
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

// Text added right after a link that linkTypedSyntax(), setLink() or insertLink() made takes the link's
// format, as text typed after any character does. It is not part of the link, so the link goes from it.
// Keys typed in the editor go through typeAfterLink() and never get the format; this handles other text,
// such as from an input method, and its link removal is an undo step of its own. Any other edit ends this.
void MarkdownDocument::endTypedLink(int position, int removed, int added)
{
    if (m_typedLinkEnd.isNull() || m_loading || m_commanding || m_styling)
        return;
    // The cursor moved past the typed text, so typing goes on where the text ends.
    if (removed != 0 || added <= 0 || m_typedLinkEnd.position() != position + added) {
        m_typedLinkEnd = {};
        return;
    }
    // The typed text, as a selection that follows later edits until the document stops changing.
    QTextCursor typed(document());
    typed.setPosition(position);
    typed.setPosition(position + added, QTextCursor::KeepAnchor);
    QTimer::singleShot(0, this, [this, typed]() {
        if (!document() || typed.document() != document() || !typed.hasSelection())
            return;
        const QScopedValueRollback commanding(m_commanding, true);
        QTextCursor cursor(document());
        cursor.joinPreviousEditBlock();
        for (int at = typed.selectionStart(); at < typed.selectionEnd(); ++at) {
            cursor.setPosition(at);
            cursor.setPosition(at + 1, QTextCursor::KeepAnchor);
            QTextCharFormat format = cursor.charFormat();
            if (!format.isAnchor())
                continue;
            setInline(format, u"link"_s, false);
            cursor.setCharFormat(format);
        }
        cursor.endEditBlock();
    });
}

// A character typed in the text area is one undo command that is not part of an edit block, and
// QTextDocument cannot join a later edit block to it. So endTypedLink() can only remove the link
// format in an undo step of its own. Text inserted here has no link format, and it is an edit
// block that the text typed next joins.
bool MarkdownDocument::typeAfterLink(int position, const QString &text)
{
    QTextDocument *target = document();
    const bool printable = std::all_of(text.cbegin(), text.cend(), std::mem_fn(&QChar::isPrint));
    if (!target || m_typedLinkEnd.isNull() || m_typedLinkEnd.position() != position || text.isEmpty() || !printable)
        return false;
    QTextCursor cursor(target);
    cursor.setPosition(position);
    QTextCharFormat format = cursor.charFormat();
    if (!format.isAnchor())
        return false;
    setInline(format, u"link"_s, false);
    m_typedLinkEnd = {};
    const QScopedValueRollback commanding(m_commanding, true);
    cursor.beginEditBlock();
    cursor.insertText(text, format);
    cursor.endEditBlock();
    return true;
}

// Ends the new link at the position for the text typed next (see endTypedLink()).
void MarkdownDocument::markLinkEnd(int position)
{
    m_typedLinkEnd = QTextCursor(document());
    m_typedLinkEnd.setPosition(position);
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
