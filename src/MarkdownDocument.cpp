#include "MarkdownDocument.h"
#include "MarkdownCodeHighlighter.h"
#include "MarkdownImport.h"
#include "MarkdownSourceText.h"
#include "MarkdownStyle.h"
#include "MarkdownWriter.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFont>
#include <QFontDatabase>
#include <QImage>
#include <QKeyEvent>
#include <QPointer>
#include <QQuickItem>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QTextList>
#include <QTextTable>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <algorithm>
#include <array>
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
// The system's fixed-width font families. Read once, on the GUI thread: MarkdownDocument's
// constructor asks first, so a body that loads on a worker thread does not ask the platform.
const QStringList &fixedFamilies()
{
    static const QStringList families = QFontDatabase::systemFont(QFontDatabase::FixedFont).families();
    return families;
}

QTextCharFormat rawFormat(QTextCharFormat format)
{
    format.setProperty(MarkdownWriter::RawTextProperty, true);
    format.setFontFamilies(fixedFamilies());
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

void insertRaw(QTextCursor &cursor, const QString &text, int segment)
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
bool insertRich(QTextCursor &cursor, const Segment &segment, const QString &definitions)
{
    QString source = segment.text;
    QStringList spans;
    if (segment.kind == Segment::Rich && !MarkdownSource::protect(segment.text, &source, &spans))
        return false;
    QTextDocument *target = cursor.document();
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

// The writer's Markdown for the first run of each of `count` segments in the document.
QStringList writeSegmentsOf(const QTextDocument &document, qsizetype count)
{
    QStringList written(count);
    const QList<MarkdownWriter::Item> items = MarkdownWriter::items(document);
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

// The newest revision of the blocks of the items from start to end, and whether the writer's text
// for them depends on those blocks alone. A list with items outside them numbers its items from
// those, so a run with part of a list is written again each time.
std::pair<int, bool> runRevision(const QTextDocument &document, const QList<MarkdownWriter::Item> &items, qsizetype start, qsizetype end)
{
    int revision = 0;
    QList<const QTextList *> lists;
    const auto visit = [&](const QTextBlock &block) {
        revision = std::max(revision, block.revision());
        if (const QTextList *list = block.textList(); list && !lists.contains(list))
            lists.append(list);
    };
    for (qsizetype index = start; index < end; ++index) {
        const MarkdownWriter::Item &item = items[index];
        if (!item.frame) {
            visit(item.block);
            continue;
        }
        const int last = item.frame->lastPosition();
        for (QTextBlock block = document.findBlock(item.frame->firstPosition()); block.isValid() && block.position() <= last; block = block.next())
            visit(block);
    }
    if (lists.isEmpty())
        return {revision, true};
    const auto positionOf = [](const MarkdownWriter::Item &item) {
        return item.frame ? item.frame->firstPosition() : item.block.position();
    };
    const auto endOf = [](const MarkdownWriter::Item &item) {
        return item.frame ? item.frame->lastPosition() : item.block.position() + item.block.length() - 1;
    };
    const int lowest = positionOf(items[start]);
    const int highest = endOf(items[end - 1]);
    for (const QTextList *list : std::as_const(lists)) {
        if (list->item(0).position() < lowest || list->item(list->count() - 1).position() > highest)
            return {revision, false};
    }
    return {revision, true};
}

// How the document of a window of a long body joins the Markdown around it (JOPL-0216): the text
// before its first part and after its last one, and the segment that follows each segment in the body.
struct WindowEnds {
    QString prefix;
    QString trailing;
    const QList<int> *next = nullptr;
};

// The document as Markdown. A segment whose first run still writes what it wrote when loaded
// (`written`) saves as its source text. With a cache, a segment that the cache holds as clean is
// not written again; see MarkdownWriteCache. With a cache, a segment in one of the `fresh` ranges has
// just loaded and writes its source. With `ends`, the document is a window of a body; `starts`
// receives where each part starts.
QString serializeDocument(const QTextDocument &source,
                          const Split &split,
                          const QStringList &written,
                          const QString &markdown,
                          MarkdownWriteCache *cache,
                          const QList<std::pair<int, int>> *fresh = nullptr,
                          const WindowEnds *ends = nullptr,
                          QList<MarkdownWindow::PartStart> *starts = nullptr)
{
    struct Part {
        int segment;
        bool first;
        QString text;
        // The lists of the first and the last item, for list items that a command joined.
        const QTextList *firstList;
        const QTextList *lastList;
        qsizetype item;
    };
    const auto listOf = [](const MarkdownWriter::Item &item) -> const QTextList * {
        return item.frame ? nullptr : item.block.textList();
    };
    const qsizetype count = split.segments.size();
    // A window's split grows as chunks come in; the entries of its other segments stay.
    if (cache && cache->entries.size() != count)
        cache->entries.resize(count);
    QList<Part> parts;
    QList<bool> seen(count, false);
    const QList<MarkdownWriter::Item> items = MarkdownWriter::items(source);
    QList<int> segments;
    segments.reserve(items.size());
    for (const MarkdownWriter::Item &item : items)
        segments.append(MarkdownWriter::segment(item));
    for (qsizetype start = 0; start < items.size();) {
        int segment = segments[start];
        qsizetype end = start;
        while (end < items.size() && segments[end] == segment)
            ++end;
        if (segment >= count)
            segment = -1;
        const bool first = segment >= 0 && !seen[segment];
        if (segment >= 0)
            seen[segment] = true;
        const auto [revision, cacheable] = first && cache ? runRevision(source, items, start, end) : std::pair{0, false};
        MarkdownWriteCache::Entry *entry = cacheable ? &cache->entries[segment] : nullptr;
        QString text;
        if (entry && entry->clean && entry->items == end - start && entry->revision == revision) {
            text = entry->text;
        } else if (fresh && entry && segment < written.size()
                   && std::any_of(
                       fresh->cbegin(),
                       fresh->cend(),
                       [segment](const std::pair<int, int> &range) {
                           return segment >= range.first && segment < range.second;
                       })) {
            // Each segment of a body that has just loaded writes what it wrote when it loaded.
            text = split.segments[segment].text;
            *entry = {true, end - start, revision, text};
        } else {
            const QString runText = MarkdownWriter::write(items.mid(start, end - start));
            text = first && segment < written.size() && runText == written[segment] ? split.segments[segment].text : runText;
            if (entry)
                *entry = {true, end - start, revision, text};
        }
        const QTextList *firstList = listOf(items[start]);
        const QTextList *lastList = listOf(items[end - 1]);
        const qsizetype item = start;
        start = end;
        if (!text.isEmpty())
            parts.append({segment, first, text, firstList, lastList, item});
    }
    if (parts.isEmpty())
        return ends || !split.segments.isEmpty() ? QString() : split.prefix;

    QString out = ends ? ends->prefix : split.prefix;
    out.reserve(markdown.size() + markdown.size() / 16 + 64);
    const QString trailing = ends ? ends->trailing : split.segments.isEmpty() ? QString() : split.segments.last().separator;
    const auto follows = [ends](const Part &part, const Part &next) {
        if (part.segment < 0)
            return false;
        if (ends && ends->next)
            return next.segment >= 0 && next.segment == ends->next->value(part.segment, -1);
        return next.segment == part.segment + 1;
    };
    for (qsizetype index = 0; index < parts.size(); ++index) {
        const Part &part = parts[index];
        if (starts)
            starts->append({out.size(), part.segment, part.item});
        out += part.text;
        if (index + 1 == parts.size()) {
            out += trailing;
            continue;
        }
        const Part &next = parts[index + 1];
        const QString separator = part.segment >= 0 ? split.segments[part.segment].separator : QString();
        // Items of one list stay one tight list, such as a paragraph that a command added to the list
        // before it. Neighbours from the source keep the text between them; other parts get a blank line.
        if (part.lastList && part.lastList == next.firstList)
            out += u'\n';
        else if (part.first && next.first && follows(part, next))
            out += separator;
        else
            out += hasBlankLine(separator) ? separator : u"\n\n"_s;
    }
    return out;
}

// Loads the segments into the cleared document and sets `written` to what each one writes. Rich
// segments resolve the link reference `definitions` of the body. Returns whether the document writes
// the body unchanged.
bool build(QTextDocument *target, const QString &markdown, const Split &split, QStringList *written, const QString &definitions)
{
    written->clear();
    target->clear();
    if (markdown.isEmpty())
        return true;
    QTextCursor cursor(target);
    for (qsizetype index = 0; index < split.segments.size(); ++index) {
        // A position, not a block: removing the import placeholder can end the last block's
        // QTextBlock, as next to a table, while the text at its position stays (JOPL-0180).
        const int previous = target->lastBlock().position();
        const Segment &segment = split.segments[index];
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

    *written = writeSegmentsOf(*target, split.segments.size());
    return std::none_of(written->cbegin(),
                        written->cend(),
                        [](const QString &text) {
                            return text.isEmpty();
                        })
        && serializeDocument(*target, split, *written, markdown, nullptr) == markdown;
}

// Loads the body into the document as build() does. A segment that shows nothing, such as an
// unusual construct the importer drops, shows its source instead. If the body still does not
// save unchanged, all of it shows as source. Sets `split` and `written` to what was loaded.
void buildBody(QTextDocument *target, const QString &markdown, Split *split, QStringList *written, const QString &definitions)
{
    *split = MarkdownSource::split(markdown);
    if (build(target, markdown, *split, written, definitions))
        return;
    for (qsizetype index = 0; index < split->segments.size(); ++index) {
        if (index >= written->size() || (*written)[index].isEmpty())
            split->segments[index].kind = Segment::Raw;
    }
    if (build(target, markdown, *split, written, definitions))
        return;
    *split = {{}, {{Segment::Raw, markdown, {}}}};
    build(target, markdown, *split, written, definitions);
}

// Moves the segment numbers of the document's blocks and tables up by `base`.
void renumberSegments(QTextDocument *document, int base)
{
    if (base == 0)
        return;
    QSet<QTextTable *> tables;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        const QVariant segment = block.blockFormat().property(MarkdownWriter::SegmentProperty);
        QTextCursor cursor(block);
        if (segment.isValid()) {
            QTextBlockFormat format;
            format.setProperty(MarkdownWriter::SegmentProperty, segment.toInt() + base);
            cursor.mergeBlockFormat(format);
        }
        QTextTable *table = cursor.currentTable();
        if (!table || tables.contains(table))
            continue;
        tables.insert(table);
        QTextTableFormat format = table->format();
        if (format.hasProperty(MarkdownWriter::SegmentProperty)) {
            format.setProperty(MarkdownWriter::SegmentProperty, format.intProperty(MarkdownWriter::SegmentProperty) + base);
            table->setFormat(format);
        }
    }
}

// A chunk of a long body loaded into a document of its own, with its segments numbered from `base`
// (JOPL-0216). The document starts with an empty placeholder paragraph, so a copy from the line break
// before its first block keeps that block's format. `shown` is the text the chunk shows.
struct LoadedChunk {
    std::unique_ptr<QTextDocument> document;
    Split split;
    QStringList written;
    QString shown;
};

LoadedChunk loadChunk(const QString &markdown, const QString &definitions, int base)
{
    LoadedChunk out;
    out.document = std::make_unique<QTextDocument>();
    QTextDocument *document = out.document.get();
    document->setUndoRedoEnabled(false);
    buildBody(document, markdown, &out.split, &out.written, definitions);
    renumberSegments(document, base);
    out.shown = document->toPlainText();
    const QTextBlock first = document->firstBlock();
    QTextCursor cursor(document);
    cursor.insertBlock(first.blockFormat(), first.charFormat());
    cursor.setPosition(0);
    cursor.setBlockFormat(QTextBlockFormat());
    cursor.setBlockCharFormat(QTextCharFormat());
    return out;
}

// Copies the blocks of a loaded chunk, or of a document that starts with a placeholder paragraph as a
// loaded chunk does, after the last block of `target`.
void appendBlocks(QTextDocument *target, const QTextDocument &source)
{
    const QTextBlock first = source.firstBlock().next();
    if (!first.isValid())
        return;
    QTextCursor selection(const_cast<QTextDocument *>(&source));
    selection.setPosition(first.position() - 1);
    selection.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
    QTextCursor cursor(target);
    cursor.movePosition(QTextCursor::End);
    cursor.insertFragment(QTextDocumentFragment(selection));
}

// Removes the empty block that a document starts with, unless a table follows it, as build() does.
void removeLeadingEmptyBlock(QTextDocument *target)
{
    const QTextBlock leading = target->firstBlock();
    if (!leading.text().isEmpty() || !leading.next().isValid() || QTextCursor(leading.next()).currentTable())
        return;
    QTextCursor remover(target);
    remover.setPosition(leading.length(), QTextCursor::KeepAnchor);
    remover.removeSelectedText();
}

// The first block of a run of blocks that loads on its own (JOPL-0212): it starts a segment, and
// neither it nor the block before it is in a table, so copying up to it keeps lists and tables whole.
bool startsChunk(const QTextBlock &block)
{
    const QTextBlock previous = block.previous();
    if (!previous.isValid())
        return true;
    if (QTextCursor(block).currentFrame() != block.document()->rootFrame() || QTextCursor(previous).currentFrame() != block.document()->rootFrame())
        return false;
    const QVariant segment = block.blockFormat().property(MarkdownWriter::SegmentProperty);
    return segment.isValid() && segment != previous.blockFormat().property(MarkdownWriter::SegmentProperty);
}
}

// A body that loads on a worker thread (JOPL-0212): the document that its window loaded into, with a
// placeholder paragraph first, and what loading it found. MarkdownDocument copies it into the editor's
// document in runs of blocks between frames. The body's chunks are its window's chunks and the rest
// (JOPL-0216).
struct MarkdownDocument::StagedLoad {
    std::unique_ptr<QTextDocument> document;
    Split split;
    QStringList written;
    QList<MarkdownWindow::Chunk> chunks;
    qsizetype windowEnd = 0;
    QString definitions;
};

// What a window move changes, so undo and redo can apply it again (JOPL-0216): the chunks and the window
// before and after the move.
struct MarkdownDocument::WindowMove {
    QList<MarkdownWindow::Chunk> beforeChunks;
    qsizetype beforeFirst = 0;
    qsizetype beforeLast = 0;
    QList<MarkdownWindow::Chunk> afterChunks;
    qsizetype afterFirst = 0;
    qsizetype afterLast = 0;
};

// Two of these enclose the edits of a window move in the document's undo history. Undo reaches the
// closing one first and redo the opening one, so each puts the window state in place before the text
// of the move changes back or forward.
class MarkdownDocument::WindowUndo : public QAbstractUndoItem
{
public:
    WindowUndo(MarkdownDocument *owner, std::shared_ptr<const WindowMove> move, bool opening)
        : m_owner(owner)
        , m_move(std::move(move))
        , m_opening(opening)
    {
    }
    void undo() override
    {
        if (!m_opening && m_owner)
            m_owner->replayWindowMove(*m_move, false);
    }
    void redo() override
    {
        if (m_opening && m_owner)
            m_owner->replayWindowMove(*m_move, true);
    }

private:
    QPointer<MarkdownDocument> m_owner;
    std::shared_ptr<const WindowMove> m_move;
    bool m_opening;
};

// A Redo step that a window move kept (JOPL-0228). In the document, the text from the start of
// `chunk` is `prefix` and then `before`, which the step makes `fragment`. While the step is read,
// `position` and `removed` are where it changes the document and how many characters it replaces.
struct MarkdownDocument::RedoStep {
    qsizetype chunk = 0;
    QString prefix;
    QString before;
    QTextDocumentFragment fragment;
    int position = 0;
    int removed = 0;
};

// A window move takes the steps of the document's redo stack before its edits drop them, and they
// wait behind this item, which it leaves on the redo stack in their place (JOPL-0228). Redo of the
// item applies the next step as a new edit after it. From then on the item changes nothing, so Undo
// and Redo pass it as they pass a window move. An item placed with nothing to undo would stay as the
// bottom of the history, where Undo would stop at it and change nothing, so its Redo drops it
// (JOPL-0231).
class MarkdownDocument::WindowRedo : public QAbstractUndoItem
{
public:
    WindowRedo(MarkdownDocument *owner, std::shared_ptr<const QList<RedoStep>> steps, qsizetype index, bool bottom)
        : m_owner(owner)
        , m_steps(std::move(steps))
        , m_index(index)
        , m_bottom(bottom)
    {
    }
    ~WindowRedo() override
    {
        if (m_owner && m_owner->m_waitingRedo == this)
            m_owner->m_waitingRedo = nullptr;
    }
    void undo() override
    {
        if (m_applied && m_owner)
            m_owner->passKeptRedo(true);
    }
    void redo() override
    {
        if (!m_owner)
            return;
        if (m_applied) {
            m_owner->passKeptRedo(false);
            return;
        }
        if (m_owner->m_keepingRedo && m_owner->m_waitingRedo == this)
            m_owner->m_keptChange.waiting = true;
        if (m_owner->m_keepingRedo || m_owner->m_waitingRedo != this)
            return;
        m_applied = true;
        m_owner->m_waitingRedo = nullptr;
        m_owner->redoKeptStep(m_steps, m_index, m_bottom);
    }
    // The steps that wait behind the item, from the next one on.
    QList<RedoStep> waiting() const
    {
        return m_steps->mid(m_index);
    }

private:
    QPointer<MarkdownDocument> m_owner;
    std::shared_ptr<const QList<RedoStep>> m_steps;
    qsizetype m_index;
    // Whether nothing was left to undo when the item was placed. Redo reaches the item only when the
    // undo stack is again as it was then.
    bool m_bottom;
    bool m_applied = false;
};

// The window's Markdown cut at its chunks (see cutWindow()): where each chunk of the window starts in
// the Markdown and in the document. A position is -1 where the document cannot be cut.
struct MarkdownDocument::WindowCut {
    QString markdown;
    QList<qsizetype> offsets;
    QList<int> positions;
};

// A chunk loaded for the window (see prefetchChunks() and enterChunk()): the Markdown it loaded, the
// first number of its segments, and what loading it made. A chunk still loading has no document.
struct MarkdownDocument::Prefetched {
    QString markdown;
    int base = 0;
    std::shared_ptr<QTextDocument> document;
    Split split;
    QStringList written;
    QString shown;
};

MarkdownDocument::MarkdownDocument(QObject *parent)
    : QObject(parent)
{
    fixedFamilies();
}

MarkdownDocument::~MarkdownDocument() = default;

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
    // Its colours leave the previous document after the disconnect, so they reach no handler here.
    delete m_codeHighlighter;
    m_codeHighlighter = nullptr;
    if (m_textDocument && m_textDocument->parent())
        m_textDocument->parent()->removeEventFilter(this);
    m_textDocument = textDocument;
    // A TextEdit draws only the blocks in its viewport when it observes the viewport, which it
    // turns on itself only for long text set through its text property. The editor fills its
    // document directly, so each edit of a long note would draw the whole note again (JOPL-0212).
    if (auto *item = qobject_cast<QQuickItem *>(m_textDocument ? m_textDocument->parent() : nullptr)) {
        item->setFlag(QQuickItem::ItemObservesViewport);
        item->installEventFilter(this);
    }
    if (QTextDocument *current = document()) {
        connect(current, &QTextDocument::contentsChanged, this, &MarkdownDocument::scheduleUpdate);
        connect(current, &QTextDocument::contentsChange, this, [this](int position, int removed, int added) {
            if (m_keepingRedo) {
                m_keptChange.position = position;
                m_keptChange.removed = removed;
                m_keptChange.added = added;
                ++m_keptChange.changes;
                return;
            }
            markChanged(position, added);
            endBlockFormatAfterBreak(position, added);
            endTypedLink(position, removed, added);
            scheduleRestyle(position, added);
        });
        // Its passes change layout formats only. They emit contentsChanged, which writes the same
        // Markdown, but not contentsChange, so they do not mark segments changed or restyle.
        m_codeHighlighter = new MarkdownCodeHighlighter(current, this);
    }
    load();
    Q_EMIT textDocumentChanged();
}

QJSValue MarkdownDocument::prepareKeyPress() const
{
    return m_prepareKeyPress;
}

void MarkdownDocument::setPrepareKeyPress(const QJSValue &handler)
{
    m_prepareKeyPress = handler;
}

bool MarkdownDocument::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress && m_prepareKeyPress.isCallable()) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const QJSValue accepted = m_prepareKeyPress.call({key->key(), int(key->modifiers()), key->text()});
        if (accepted.isBool() && accepted.toBool()) {
            event->accept();
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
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
    if (m_sourceMode) {
        // The formatted document loads the new body when source mode ends.
        m_sourceStale = true;
        fillSource();
    } else {
        load();
    }
    Q_EMIT markdownChanged();
    Q_EMIT differsFromSavedChanged();
}

QString MarkdownDocument::savedMarkdown() const
{
    return m_savedMarkdown;
}

void MarkdownDocument::setSavedMarkdown(const QString &markdown)
{
    if (m_savedMarkdown == markdown)
        return;
    m_savedMarkdown = markdown;
    Q_EMIT savedMarkdownChanged();
    Q_EMIT differsFromSavedChanged();
}

bool MarkdownDocument::differsFromSaved() const
{
    return m_markdown != m_savedMarkdown;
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
    QTextDocument *target = editableDocument();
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
    if (!editableDocument() || (format != u"bold"_s && format != u"italic"_s && format != u"code"_s))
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
    if (!editableDocument())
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
    if (!editableDocument() || target.isEmpty() || position < 0 || position >= document()->characterCount())
        return {};
    const QVariantMap done = insertFormatted(position, label, u"link"_s, target);
    if (!done.isEmpty())
        markLinkEnd(position + int(label.size()));
    return done;
}

QVariantMap MarkdownDocument::linkTypedSyntax(int position)
{
    QTextDocument *target = editableDocument();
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

namespace
{
// The selection of a cell's text.
QVariantMap cellSelection(const QTextTableCell &cell)
{
    return selection(cell.firstCursorPosition().position(), cell.lastCursorPosition().position());
}

// The caret at the end of a cell's text.
QVariantMap cellEnd(const QTextTableCell &cell)
{
    const int end = cell.lastCursorPosition().position();
    return selection(end, end);
}

// Gives each block of the cells in the column the alignment, or no alignment for 0.
void alignColumn(QTextTable *table, int column, Qt::Alignment alignment)
{
    for (int row = 0; row < table->rows(); ++row) {
        const QTextTableCell cell = table->cellAt(row, column);
        for (auto it = cell.begin(); !it.atEnd(); ++it) {
            const QTextBlock block = it.currentBlock();
            if (!block.isValid())
                continue;
            QTextBlockFormat format = block.blockFormat();
            if (alignment)
                format.setAlignment(alignment);
            else
                format.clearProperty(QTextFormat::BlockAlignment);
            QTextCursor(block).setBlockFormat(format);
        }
    }
}

// Shows the header row bold, as a loaded table shows it, and gives the empty cells of the other rows
// plain text, so text typed in a new cell has the weight of its row. The writer saves header text
// without bold markers.
void styleHeaderRow(QTextTable *table)
{
    QTextCharFormat bold;
    bold.setFontWeight(QFont::Bold);
    for (int row = 0; row < table->rows(); ++row) {
        for (int column = 0; column < table->columns(); ++column) {
            const QTextTableCell cell = table->cellAt(row, column);
            QTextCursor cursor = cell.firstCursorPosition();
            if (row == 0) {
                cursor.setPosition(cell.lastCursorPosition().position(), QTextCursor::KeepAnchor);
                cursor.mergeCharFormat(bold);
                cursor.mergeBlockCharFormat(bold);
            } else if (cursor == cell.lastCursorPosition()) {
                cursor.setBlockCharFormat(QTextCharFormat());
            }
        }
    }
}

// The alignment that a column gets for an align action, or none for "alignDefault".
std::optional<Qt::Alignment> alignmentFor(const QString &action)
{
    if (action == u"alignLeft"_s)
        return Qt::AlignLeft;
    if (action == u"alignCenter"_s)
        return Qt::AlignHCenter;
    if (action == u"alignRight"_s)
        return Qt::AlignRight;
    if (action == u"alignDefault"_s)
        return Qt::Alignment();
    return std::nullopt;
}

// The rows and columns of the table's cells from the cell at `position` to the cell at `end`, or
// to the cell at `position` alone when `end` is outside the table: {firstRow, lastRow,
// firstColumn, lastColumn}.
std::array<int, 4> cellSpan(QTextTable *table, int position, int end)
{
    const QTextTableCell first = table->cellAt(position);
    const QTextTableCell final = end >= table->firstPosition() && end <= table->lastPosition() ? table->cellAt(end) : first;
    return {std::min(first.row(), final.row()),
            std::max(first.row(), final.row()),
            std::min(first.column(), final.column()),
            std::max(first.column(), final.column())};
}

// The name of a column's alignment, as the writer saves it from the header cell.
QString alignmentName(QTextTable *table, int column)
{
    const QTextBlockFormat format = table->cellAt(0, column).firstCursorPosition().blockFormat();
    if (!format.hasProperty(QTextFormat::BlockAlignment))
        return {};
    const Qt::Alignment alignment = format.alignment() & Qt::AlignHorizontal_Mask;
    return alignment == Qt::AlignHCenter ? u"center"_s : alignment & Qt::AlignRight ? u"right"_s : alignment & Qt::AlignLeft ? u"left"_s : QString();
}
}

QVariantMap MarkdownDocument::tableAt(int start, int end) const
{
    QTextDocument *source = document();
    if (!source)
        return {};
    const int last = source->characterCount() - 1;
    QTextCursor cursor(source);
    cursor.setPosition(std::clamp(std::min(start, end), 0, last));
    QTextTable *table = cursor.currentTable();
    if (!table)
        return {};
    const auto [row0, row1, column0, column1] = cellSpan(table, cursor.position(), std::clamp(std::max(start, end), 0, last));
    QString alignment = alignmentName(table, column0);
    for (int column = column0 + 1; column <= column1; ++column) {
        if (alignmentName(table, column) != alignment)
            alignment = u"mixed"_s;
    }
    return {
        {u"rows"_s, table->rows()},
        {u"columns"_s, table->columns()},
        {u"firstRow"_s, row0},
        {u"lastRow"_s, row1},
        {u"firstColumn"_s, column0},
        {u"lastColumn"_s, column1},
        {u"alignment"_s, alignment},
    };
}

QVariantMap MarkdownDocument::insertTable(int position, int rows, int columns)
{
    QTextDocument *target = editableDocument();
    if (!target || position < 0 || position >= target->characterCount() || rows < 1 || columns < 1)
        return {};
    // GFM has no tables in tables, and the writer writes a table only at the top level.
    QTextCursor cursor(target);
    cursor.setPosition(position);
    if (cursor.currentTable() || cursor.block().blockFormat().intProperty(QTextFormat::BlockQuoteLevel) > 0)
        return {};
    rows = std::min(rows, 100);
    columns = std::min(columns, 20);
    const QScopedValueRollback commanding(m_commanding, true);
    cursor.beginEditBlock();
    // An empty paragraph of its own after the block, without the format of the text around it.
    cursor = blockInsertionPoint(cursor);
    const QTextBlock block = cursor.block();
    if (!block.text().isEmpty() || !takesInlineFormat(block) || cursor.currentTable()) {
        cursor.movePosition(QTextCursor::EndOfBlock);
        cursor.insertBlock();
    }
    if (QTextList *list = cursor.block().textList())
        list->remove(cursor.block());
    makeParagraph(cursor);
    cursor.setCharFormat(QTextCharFormat());
    QTextTableFormat format;
    format.setHeaderRowCount(1);
    QTextTable *table = cursor.insertTable(rows + 1, columns, format);
    styleHeaderRow(table);
    cursor.endEditBlock();
    return cellEnd(table->cellAt(0, 0));
}

QVariantMap MarkdownDocument::editTable(const QString &action, int start, int end)
{
    QTextDocument *target = editableDocument();
    if (!target)
        return {};
    const int last = target->characterCount() - 1;
    QTextCursor cursor(target);
    cursor.setPosition(std::clamp(std::min(start, end), 0, last));
    QTextTable *table = cursor.currentTable();
    if (!table)
        return {};
    const auto [row0, row1, column0, column1] = cellSpan(table, cursor.position(), std::max(start, end));

    // Moves that change nothing need no undo step.
    if (action == u"previousCell"_s) {
        if (row0 == 0 && column0 == 0)
            return {};
        return column0 > 0 ? cellSelection(table->cellAt(row0, column0 - 1)) : cellSelection(table->cellAt(row0 - 1, table->columns() - 1));
    }
    const bool lastCell = row1 == table->rows() - 1 && column1 == table->columns() - 1;
    if (action == u"nextCell"_s && !lastCell) {
        return column1 < table->columns() - 1 ? cellSelection(table->cellAt(row1, column1 + 1)) : cellSelection(table->cellAt(row1 + 1, 0));
    }
    if (action == u"cellBelow"_s && row1 < table->rows() - 1)
        return cellEnd(table->cellAt(row1 + 1, column0));

    const std::optional<Qt::Alignment> alignment = alignmentFor(action);
    QVariantMap result;
    const QScopedValueRollback commanding(m_commanding, true);
    cursor.beginEditBlock();
    if (action == u"nextCell"_s || action == u"cellBelow"_s) {
        table->appendRows(1);
        const int row = table->rows() - 1;
        styleHeaderRow(table);
        result = action == u"nextCell"_s ? cellSelection(table->cellAt(row, 0)) : cellEnd(table->cellAt(row, column0));
    } else if (action == u"rowAbove"_s) {
        const int row = std::max(row0, 1);
        table->insertRows(row, 1);
        styleHeaderRow(table);
        result = cellEnd(table->cellAt(row, column0));
    } else if (action == u"rowBelow"_s) {
        table->insertRows(row1 + 1, 1);
        styleHeaderRow(table);
        result = cellEnd(table->cellAt(row1 + 1, column0));
    } else if (action == u"columnBefore"_s || action == u"columnAfter"_s) {
        const int column = action == u"columnBefore"_s ? column0 : column1 + 1;
        // A new column takes the alignment of no column, so it saves as ---.
        table->insertColumns(column, 1);
        alignColumn(table, column, {});
        styleHeaderRow(table);
        result = cellEnd(table->cellAt(row0, column));
    } else if ((action == u"removeRows"_s && row1 - row0 + 1 < table->rows()) || (action == u"removeColumns"_s && column1 - column0 + 1 < table->columns())) {
        if (action == u"removeRows"_s)
            table->removeRows(row0, row1 - row0 + 1);
        else
            table->removeColumns(column0, column1 - column0 + 1);
        styleHeaderRow(table);
        result = cellEnd(table->cellAt(std::min(row0, table->rows() - 1), std::min(column0, table->columns() - 1)));
    } else if (action == u"removeRows"_s || action == u"removeColumns"_s || action == u"removeTable"_s) {
        // The table goes with the frame characters around it; the caret goes where it was.
        const int at = table->firstPosition() - 1;
        cursor.setPosition(at);
        cursor.setPosition(table->lastPosition() + 1, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        result = selection(cursor.position(), cursor.position());
    } else if (alignment) {
        for (int column = column0; column <= column1; ++column)
            alignColumn(table, column, *alignment);
        result = selection(std::min(start, end), std::max(start, end));
    }
    cursor.endEditBlock();
    return result;
}

int MarkdownDocument::reserveInsertion(int position)
{
    if (QTextDocument *source = m_sourceMode ? plainSource() : nullptr) {
        QTextCursor cursor(source);
        cursor.setPosition(std::clamp(position, 0, source->characterCount() - 1));
        m_sourceInsertions.insert(++m_lastInsertion, cursor);
        return m_lastInsertion;
    }
    QTextDocument *target = editableDocument();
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
    m_sourceInsertions.remove(reservation);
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
    if (m_sourceInsertions.contains(reservation))
        return insertSourceResource(m_sourceInsertions.take(reservation), resource);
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

// In source mode, an attachment goes in as the Markdown that the formatted document saves for it,
// ![title](:/id) for an image or a video and [title](:/id) for any other file, on a line of its own.
QVariantMap MarkdownDocument::insertSourceResource(QTextCursor cursor, const QVariantMap &resource)
{
    const auto href = u":/"_s + resource.value(u"id"_s).toString();
    const auto mime = resource.value(u"mime"_s).toString();
    const auto label = attachmentLabel(resource.value(u"title"_s).toString());
    const bool media = mime.startsWith(u"image/"_s) || mime.startsWith(u"video/"_s);
    const auto link = (media ? u"!["_s : u"["_s) + (label.isEmpty() && !media ? href : label) + u"]("_s + href + u')';
    const QTextBlock block = cursor.block();
    const bool before = cursor.position() > block.position();
    const bool after = cursor.position() < block.position() + block.length() - 1;
    cursor.beginEditBlock();
    cursor.insertText((before ? u"\n"_s : QString()) + link + (after ? u"\n"_s : QString()));
    cursor.endEditBlock();
    const int end = cursor.position() - (after ? 1 : 0);
    return selection(end, end);
}

bool MarkdownDocument::showResourceImage(const QString &id, const QUrl &source)
{
    QTextDocument *target = editableDocument();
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
        resetWriteCache();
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

// The document, or null while a long body is still loading into it.
QTextDocument *MarkdownDocument::editableDocument() const
{
    return m_stagedLoading ? nullptr : document();
}

void MarkdownDocument::load()
{
    QTextDocument *target = document();
    ++m_loadGeneration;
    m_staged.reset();
    if (!target) {
        setStagedLoading(false);
        return;
    }
    // A new body has no place for the attachments that a drop on the previous one reserved.
    m_insertions.clear();
    m_typedLinkEnd = {};
    m_restyleStart = {};
    m_restyleEnd = {};
    const bool wasWindowed = m_window.isActive();
    m_replaying = false;
    m_window.clear();
    m_caretChunk = -1;
    m_prefetched.clear();
    m_segmentReserve = 0;
    m_next.clear();
    m_definitions.clear();
    m_findTerm.clear();
    if (wasWindowed)
        Q_EMIT windowChanged();
    if (m_markdown.size() >= StagedLoadSize) {
        startStagedLoad();
        return;
    }
    {
        const QScopedValueRollback loading(m_loading, true);
        target->setUndoRedoEnabled(false);
        // The body loads and takes its style in a document of its own, then is copied in at once:
        // each change to the editor's laid-out document costs a layout, so building and styling the
        // body there takes many times as long. The restyle below then changes only the first blocks.
        LoadedChunk loaded = loadChunk(m_markdown, MarkdownSource::referenceDefinitions(m_markdown), 0);
        if (m_style)
            m_style->apply(loaded.document.get(), false);
        m_split = std::move(loaded.split);
        m_written = std::move(loaded.written);
        target->clear();
        appendBlocks(target, *loaded.document);
        removeLeadingEmptyBlock(target);
        resetWriteCache();
        setStagedLoading(false);
        restyle(false);
        target->setUndoRedoEnabled(true);
        target->setModified(false);
    }
    updateResourceImageIds();
}

// A long body loads on a worker thread into a document of its own, which takes a fraction of the
// time that loading into the editor's laid-out document does. The editor then copies it in runs of
// blocks between frames, so the window keeps drawing (JOPL-0212).
void MarkdownDocument::startStagedLoad()
{
    QTextDocument *target = document();
    m_loading = true;
    target->setUndoRedoEnabled(false);
    target->clear();
    m_split = {};
    m_written.clear();
    m_cache = {};
    updateCodeBlocks();
    setStagedLoading(true);
    const int generation = m_loadGeneration;
    const QPointer<MarkdownDocument> self(this);
    QThread *home = thread();
    const QString markdown = m_markdown;
    QThreadPool::globalInstance()->start([self, home, markdown, generation]() {
        auto staged = std::make_shared<StagedLoad>();
        staged->document = std::make_unique<QTextDocument>();
        QTextDocument *source = staged->document.get();
        source->setUndoRedoEnabled(false);
        // The window takes the first chunks of the body (JOPL-0216). Every chunk loads once here, for
        // the text it shows, which find counts while the chunk is outside the window.
        staged->definitions = MarkdownSource::referenceDefinitions(markdown);
        const QStringList parts = MarkdownSource::chunks(markdown, MarkdownWindow::ChunkSize);
        qsizetype windowSize = 0;
        while (staged->windowEnd < parts.size() && (staged->windowEnd == 0 || windowSize < MarkdownWindow::WindowSize))
            windowSize += parts[staged->windowEnd++].size();
        for (qsizetype index = 0; index < parts.size(); ++index) {
            const bool inWindow = index < staged->windowEnd;
            const int base = int(staged->split.segments.size());
            const LoadedChunk loaded = loadChunk(parts[index], staged->definitions, inWindow ? base : 0);
            MarkdownWindow::Chunk chunk{parts[index], loaded.shown, loaded.split.prefix};
            if (inWindow) {
                chunk.firstSegment = base;
                chunk.segmentCount = int(loaded.split.segments.size());
                staged->split.segments += loaded.split.segments;
                staged->written += loaded.written;
                appendBlocks(source, *loaded.document);
            }
            staged->chunks.append(chunk);
        }
        source->moveToThread(home);
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, staged, generation]() {
                if (!self || self->m_loadGeneration != generation)
                    return;
                self->m_staged = staged;
                self->m_split = staged->split;
                self->m_written = staged->written;
                self->m_definitions = staged->definitions;
                self->m_window.reset(staged->chunks, 0, staged->windowEnd);
                self->m_segmentReserve = int(staged->split.segments.size());
                self->linkWindowSegments();
                self->m_stagedPosition = staged->document->firstBlock().next().position();
                self->transferStaged(generation);
            },
            Qt::QueuedConnection);
    });
}

// Copies the next run of blocks of the staged body to the end of the editor's document and styles
// it, then lets the window draw before the next run.
void MarkdownDocument::transferStaged(int generation)
{
    QTextDocument *target = document();
    if (generation != m_loadGeneration || !m_staged || !target)
        return;
    QTextDocument *source = m_staged->document.get();
    const QTextBlock from = source->findBlock(m_stagedPosition);
    if (from.isValid() && m_stagedPosition > 0) {
        QElapsedTimer timer;
        timer.start();
        QTextBlock end = from;
        for (int count = 1; count < m_chunkBlocks && end.next().isValid(); ++count)
            end = end.next();
        while (end.next().isValid() && !startsChunk(end.next()))
            end = end.next();
        QTextCursor selection(source);
        selection.setPosition(from.position() - 1);
        selection.setPosition(end.position() + end.length() - 1, QTextCursor::KeepAnchor);
        const bool firstRun = !from.previous().previous().isValid();
        QTextCursor cursor(target);
        cursor.movePosition(QTextCursor::End);
        const int start = cursor.position();
        cursor.insertFragment(QTextDocumentFragment(selection));
        // Remove the empty block that a cleared document starts with, unless a table follows it,
        // as build() does.
        const QTextBlock leading = target->firstBlock();
        if (firstRun && leading.text().isEmpty() && leading.next().isValid() && !QTextCursor(leading.next()).currentTable()) {
            QTextCursor remover(target);
            remover.setPosition(leading.length(), QTextCursor::KeepAnchor);
            remover.removeSelectedText();
        }
        restyleRange(false, firstRun ? 0 : start, target->characterCount() - 1);
        m_stagedPosition = end.position() + end.length();
        // Runs take about a quarter of a 60 Hz frame budget.
        const qint64 elapsed = timer.elapsed();
        if (elapsed < 6)
            m_chunkBlocks = std::min(m_chunkBlocks * 2, 4096);
        else if (elapsed > 16)
            m_chunkBlocks = std::max(m_chunkBlocks / 2, 4);
    }
    if (source->findBlock(m_stagedPosition).isValid()) {
        QTimer::singleShot(0, this, [this, generation]() {
            transferStaged(generation);
        });
        return;
    }
    m_staged.reset();
    m_loading = false;
    target->setUndoRedoEnabled(true);
    target->setModified(false);
    resetWriteCache();
    // The worker checked that the staged body writes the body unchanged, so the first edit need
    // not write every segment again.
    const QList<std::pair<int, int>> all{{0, int(m_split.segments.size())}};
    serializeWindow(&all);
    updateCodeBlocks();
    updateResourceImageIds();
    setStagedLoading(false);
    Q_EMIT windowChanged();
    prefetchChunks();
}

bool MarkdownDocument::loading() const
{
    return m_stagedLoading;
}

void MarkdownDocument::setStagedLoading(bool loading)
{
    if (m_stagedLoading == loading)
        return;
    m_stagedLoading = loading;
    Q_EMIT loadingChanged();
}

// Every segment writes what it wrote when the body loaded.
void MarkdownDocument::resetWriteCache()
{
    m_cache.entries = QList<MarkdownWriteCache::Entry>(m_split.segments.size());
}

// An edit changes the segments of the blocks from the one before `position` to the one after the
// added text, of their tables and of their lists; see MarkdownWriteCache.
void MarkdownDocument::markChanged(int position, int added)
{
    QTextDocument *target = document();
    if (m_loading || m_replaying || !target || m_cache.entries.isEmpty())
        return;
    const auto mark = [this](const QVariant &segment) {
        if (segment.isValid() && segment.toInt() >= 0 && segment.toInt() < m_cache.entries.size())
            m_cache.entries[segment.toInt()].clean = false;
    };
    const auto markBlock = [&](const QTextBlock &block) {
        mark(block.blockFormat().property(MarkdownWriter::SegmentProperty));
        if (const QTextList *list = block.textList()) {
            for (int index = 0; index < list->count(); ++index)
                mark(list->item(index).blockFormat().property(MarkdownWriter::SegmentProperty));
        }
        for (QTextFrame *frame = QTextCursor(block).currentFrame(); frame && frame != target->rootFrame(); frame = frame->parentFrame())
            mark(frame->frameFormat().property(MarkdownWriter::SegmentProperty));
    };
    QTextBlock first = target->findBlock(position);
    if (!first.isValid())
        first = target->lastBlock();
    if (first.previous().isValid())
        first = first.previous();
    QTextBlock last = target->findBlock(position + added);
    if (!last.isValid())
        last = target->lastBlock();
    if (last.next().isValid())
        last = last.next();
    for (QTextBlock block = first; block.isValid(); block = block.next()) {
        markBlock(block);
        if (block == last)
            break;
    }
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

QString MarkdownDocument::serialize() const
{
    QTextDocument *source = document();
    if (!source)
        return m_markdown;
    if (!m_window.isActive())
        return serializeDocument(*source, m_split, m_written, m_markdown, &m_cache);
    return m_window.body(serializeWindow(nullptr));
}

// The window's Markdown (JOPL-0216). See serializeDocument() for `fresh` and `starts`.
QString MarkdownDocument::serializeWindow(const QList<std::pair<int, int>> *fresh, QList<MarkdownWindow::PartStart> *starts) const
{
    QTextDocument *source = document();
    if (!source)
        return {};
    WindowEnds ends;
    ends.next = &m_next;
    int last = -1;
    for (qsizetype index = m_window.first(); index < m_window.last(); ++index) {
        const MarkdownWindow::Chunk &chunk = std::as_const(m_window).chunk(index);
        if (index == m_window.first())
            ends.prefix = chunk.prefix;
        if (chunk.segmentCount > 0)
            last = chunk.firstSegment + chunk.segmentCount - 1;
    }
    if (last >= 0 && last < m_split.segments.size())
        ends.trailing = m_split.segments[last].separator;
    // The body's size would reserve far more than the window needs.
    return serializeDocument(*source, m_split, m_written, QString(), &m_cache, fresh, &ends, starts);
}

QStringList MarkdownDocument::writeSegments() const
{
    return writeSegmentsOf(*document(), m_split.segments.size());
}

// A short body writes its Markdown after each change. A long one writes it once after the changes
// that one event makes, such as a typed character and its restyle, since writing it takes a while
// (JOPL-0212).
void MarkdownDocument::scheduleUpdate()
{
    if (m_loading || m_replaying)
        return;
    if (m_markdown.size() < StagedLoadSize) {
        update();
        return;
    }
    if (m_updatePending)
        return;
    m_updatePending = true;
    QTimer::singleShot(0, this, [this]() {
        m_updatePending = false;
        update();
    });
}

void MarkdownDocument::update()
{
    // In source mode the formatted document is hidden and can be stale: a restyle of it, such as
    // when the editor is disabled, must not write its Markdown over the source edits.
    if (m_loading || m_replaying || m_sourceMode)
        return;
    const QString next = serialize();
    if (next == m_markdown)
        return;
    m_markdown = next;
    Q_EMIT markdownChanged();
    Q_EMIT differsFromSavedChanged();
}

// After a line break, an empty new block leaves formatting that should not continue, as in other
// editors. The change waits for the edit to finish, because the document is still changing.
void MarkdownDocument::endBlockFormatAfterBreak(int position, int added)
{
    QTextDocument *target = document();
    if (m_loading || m_replaying || m_commanding || !target || added <= 0)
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
    if (m_typedLinkEnd.isNull() || m_loading || m_replaying || m_commanding || m_styling)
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
    QTextDocument *target = editableDocument();
    const bool printable = std::all_of(text.cbegin(), text.cend(), [](QChar c) {
        return c.isPrint();
    });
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

// Applies the style after an edit, when the document has stopped changing, to the blocks that the
// edits changed and their neighbours. The restyle joins the edit, so undo and redo restore styled
// text and need no restyle of their own; a restyle after them would clear the redo history.
void MarkdownDocument::scheduleRestyle(int position, int added)
{
    QTextDocument *target = document();
    if (m_loading || m_replaying || m_styling || !target)
        return;
    // Cursors follow the edits that come before the restyle runs.
    if (m_restyleStart.isNull() || position < m_restyleStart.position()) {
        m_restyleStart = QTextCursor(target);
        m_restyleStart.setPosition(std::min(position, target->characterCount() - 1));
    }
    if (m_restyleEnd.isNull() || position + added > m_restyleEnd.position()) {
        m_restyleEnd = QTextCursor(target);
        m_restyleEnd.setPosition(std::min(position + added, target->characterCount() - 1));
    }
    if (m_restylePending)
        return;
    m_restylePending = true;
    QTimer::singleShot(0, this, [this]() {
        m_restylePending = false;
        const int start = m_restyleStart.isNull() ? 0 : m_restyleStart.position();
        const int end = m_restyleEnd.isNull() ? 0 : m_restyleEnd.position();
        m_restyleStart = {};
        m_restyleEnd = {};
        restyleRange(true, std::min(start, end), std::max(start, end));
    });
}

void MarkdownDocument::restyle(bool joinPrevious)
{
    restyleRange(joinPrevious, 0, -1);
}

// Styles the blocks from the one before `start` to the one after `end`; all of them when end is -1.
void MarkdownDocument::restyleRange(bool joinPrevious, int start, int end)
{
    QTextDocument *target = document();
    if (!target)
        return;
    if (m_style) {
        const QScopedValueRollback styling(m_styling, true);
        const bool modified = target->isModified();
        m_style->apply(target, joinPrevious, start, end);
        target->setModified(modified);
    }
    if (!m_stagedLoading)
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

bool MarkdownDocument::windowed() const
{
    return m_window.isActive();
}

int MarkdownDocument::charactersBefore() const
{
    return int(m_window.sizeBefore());
}

int MarkdownDocument::charactersAfter() const
{
    return int(m_window.sizeAfter());
}

QQuickTextDocument *MarkdownDocument::sourceDocument() const
{
    return m_sourceDocument;
}

void MarkdownDocument::setSourceDocument(QQuickTextDocument *sourceDocument)
{
    if (m_sourceDocument == sourceDocument)
        return;
    if (QTextDocument *previous = plainSource())
        previous->disconnect(this);
    m_sourceInsertions.clear();
    m_sourceDocument = sourceDocument;
    if (QTextDocument *current = plainSource())
        connect(current, &QTextDocument::contentsChange, this, &MarkdownDocument::takeSourceEdit);
    if (m_sourceMode)
        fillSource();
    Q_EMIT sourceDocumentChanged();
}

bool MarkdownDocument::sourceMode() const
{
    return m_sourceMode;
}

void MarkdownDocument::setSourceMode(bool on)
{
    if (m_sourceMode == on)
        return;
    // An edit of the formatted document that a long body writes on the next turn writes now,
    // before source mode stops its writes.
    if (on && m_updatePending)
        update();
    m_sourceMode = on;
    if (on) {
        m_sourceStale = false;
        fillSource();
    } else {
        // A new body has no place for the attachments that a drop on the source reserved.
        m_sourceInsertions.clear();
        if (m_sourceStale) {
            load();
        } else if (QTextDocument *target = editableDocument()) {
            // Undo starts again in each mode, as after a load.
            target->setUndoRedoEnabled(false);
            target->setUndoRedoEnabled(true);
        }
        m_sourceStale = false;
    }
    Q_EMIT sourceModeChanged();
}

QTextDocument *MarkdownDocument::plainSource() const
{
    return m_sourceDocument ? m_sourceDocument->textDocument() : nullptr;
}

// Shows the body in the source document, with no undo history: Undo stays in one mode.
void MarkdownDocument::fillSource()
{
    m_sourceInsertions.clear();
    QTextDocument *source = plainSource();
    if (!source)
        return;
    const QScopedValueRollback filling(m_fillingSource, true);
    source->setUndoRedoEnabled(false);
    source->setPlainText(m_markdown);
    source->setUndoRedoEnabled(true);
    source->setModified(false);
}

// An edit of the source document sets the body. Only the text that the edit replaced changes: the
// rest keeps the bytes that the plain text cannot show, such as CRLF and no-break spaces.
void MarkdownDocument::takeSourceEdit(int position, int removed, int added)
{
    QTextDocument *source = plainSource();
    if (m_fillingSource || !m_sourceMode || !source)
        return;
    // A change can count the document's last paragraph separator, which the text does not have.
    const int excess = std::max(0, position + added - (source->characterCount() - 1));
    added -= excess;
    removed = std::max(0, removed - excess);
    // The inserted text as typed: unlike toPlainText(), the selection keeps no-break spaces.
    QTextCursor change(source);
    change.setPosition(position);
    change.setPosition(position + added, QTextCursor::KeepAnchor);
    const QString inserted = change.selectedText().replace(QChar::ParagraphSeparator, u'\n');
    QString markdown = MarkdownSourceText::replaceShown(m_markdown, position, removed, inserted);
    if (markdown == m_markdown)
        return;
    m_markdown = std::move(markdown);
    m_sourceStale = true;
    Q_EMIT markdownChanged();
    Q_EMIT differsFromSavedChanged();
}

// Links each segment of the window to the one after it in the body, so the window's Markdown keeps the
// source's text between neighbours that come from different chunks.
void MarkdownDocument::linkWindowSegments()
{
    m_next = QList<int>(m_split.segments.size(), -1);
    int previous = -1;
    for (qsizetype index = m_window.first(); index < m_window.last(); ++index) {
        const MarkdownWindow::Chunk &chunk = std::as_const(m_window).chunk(index);
        for (int segment = std::max(chunk.firstSegment, 0); segment < chunk.firstSegment + chunk.segmentCount; ++segment) {
            if (previous >= 0)
                m_next[previous] = segment;
            previous = segment;
        }
    }
}

// The chunk of the window that loaded the segment, or -1.
int MarkdownDocument::chunkOfSegment(int segment) const
{
    if (segment < 0)
        return -1;
    for (qsizetype index = m_window.first(); index < m_window.last(); ++index) {
        const MarkdownWindow::Chunk &chunk = std::as_const(m_window).chunk(index);
        if (segment >= chunk.firstSegment && segment < chunk.firstSegment + chunk.segmentCount)
            return int(index);
    }
    return -1;
}

// Where the first block of the window's chunk is, or 0 when none of its blocks is left.
int MarkdownDocument::chunkPosition(qsizetype chunk) const
{
    return std::max(chunkStart(chunk), 0);
}

// Where the first block of the chunk is in the document, or -1 when none is.
int MarkdownDocument::chunkStart(qsizetype chunk) const
{
    QTextDocument *source = document();
    for (QTextBlock block = source ? source->begin() : QTextBlock(); block.isValid(); block = block.next()) {
        const QVariant segment = block.blockFormat().property(MarkdownWriter::SegmentProperty);
        if (segment.isValid() && chunkOfSegment(segment.toInt()) == chunk)
            return block.position();
    }
    return -1;
}

// The window's Markdown and where each of its chunks starts. A chunk starts at the first part whose
// segment belongs to it or to a later chunk. The document cannot be cut next to a table, which would
// lose the block around it, or between items of one list, which numbers its items from all of them.
MarkdownDocument::WindowCut MarkdownDocument::cutWindow() const
{
    WindowCut cut;
    QTextDocument *source = document();
    QList<MarkdownWindow::PartStart> starts;
    cut.markdown = serializeWindow(nullptr, &starts);
    const QList<MarkdownWriter::Item> items = MarkdownWriter::items(*source);
    const auto cutAt = [&items](qsizetype item) {
        const MarkdownWriter::Item &here = items[item];
        if (here.frame)
            return -1;
        if (item > 0) {
            const MarkdownWriter::Item &previous = items[item - 1];
            if (previous.frame || (here.block.textList() && here.block.textList() == previous.block.textList()))
                return -1;
        }
        return here.block.position();
    };
    qsizetype part = 0;
    for (qsizetype chunk = m_window.first(); chunk < m_window.last(); ++chunk) {
        if (chunk == m_window.first()) {
            cut.offsets.append(0);
            cut.positions.append(0);
            continue;
        }
        while (part < starts.size() && chunkOfSegment(starts[part].segment) < chunk)
            ++part;
        if (part == starts.size()) {
            // The chunks from here on show nothing any more.
            cut.offsets.append(cut.markdown.size());
            cut.positions.append(source->characterCount());
        } else {
            cut.offsets.append(starts[part].offset);
            cut.positions.append(cutAt(starts[part].item));
        }
    }
    return cut;
}

QVariantMap MarkdownDocument::moveWindow(int offset, int anchor, int caret)
{
    return moveWindowTo(-1, offset, anchor, caret);
}

int MarkdownDocument::restoreCaret()
{
    const qsizetype chunk = m_caretChunk;
    m_caretChunk = -1;
    QTextDocument *target = editableDocument();
    if (chunk < 0 || !target || !m_window.isActive())
        return -1;
    if (chunk < m_window.first() || chunk >= m_window.last())
        moveWindowTo(chunk, 0, -1, -1);
    if (chunk < m_window.first() || chunk >= m_window.last())
        return -1;
    return std::min(chunkPosition(chunk) + m_caretOffset, target->characterCount() - 1);
}

void MarkdownDocument::forgetCaret()
{
    m_caretChunk = -1;
}

// Moves the window so that `wanted`, or the chunk with the body's Markdown offset when wanted is -1,
// is in it; see moveWindow() and MarkdownWindow::rangeFor().
QVariantMap MarkdownDocument::moveWindowTo(qsizetype wanted, qsizetype offset, int anchor, int caret)
{
    QTextDocument *target = editableDocument();
    if (!target || !m_window.isActive() || m_loading || m_replaying || !m_insertions.isEmpty())
        return {};
    if (wanted < 0)
        wanted = m_window.chunkAt(offset);
    qsizetype from = 0;
    qsizetype to = 0;
    std::tie(from, to) = m_window.rangeFor(wanted);
    const qsizetype first = m_window.first();
    const qsizetype last = m_window.last();
    if (from == first && to == last)
        return {};
    // The edits of the move would drop the steps that Redo has; they wait for Redo instead.
    const std::shared_ptr<const QList<RedoStep>> redo = target->isRedoAvailable() ? keepRedo(target) : nullptr;

    // The window's chunks take the Markdown they write now, which those that leave keep. A chunk that
    // still has the Markdown it came in with shows the text it showed then.
    const WindowCut cut = cutWindow();
    QList<bool> edited;
    for (qsizetype index = first; index < last; ++index) {
        const qsizetype start = cut.offsets[index - first];
        const qsizetype end = index + 1 < last ? cut.offsets[index + 1 - first] : cut.markdown.size();
        const QString markdown = cut.markdown.sliced(start, end - start);
        edited.append(markdown != std::as_const(m_window).chunk(index).markdown);
        if (edited.constLast())
            m_window.chunk(index).markdown = markdown;
    }
    // Undo puts back the window as it is now.
    auto move = std::make_shared<WindowMove>();
    move->beforeChunks = m_window.chunks();
    move->beforeFirst = first;
    move->beforeLast = last;

    // The document's end, as a cut where nothing follows.
    const int end = target->characterCount();
    const auto cutPosition = [&](qsizetype chunk) {
        return chunk >= last ? end : cut.positions[chunk - first];
    };
    const bool overlap = from < last && to > first;
    if (overlap) {
        // Chunks that the document cannot be cut after or before stay in the window.
        while (from > first && cutPosition(from) < 0)
            --from;
        while (to < last && cutPosition(to) < 0)
            ++to;
        if (from == first && to == last)
            return {};
    }
    // The text before topCut and from bottomCut on leaves the document.
    const int topCut = !overlap ? end : from > first ? cutPosition(from) : 0;
    const int bottomCut = !overlap ? end : to < last ? cutPosition(to) : end;

    // A leaving chunk that was edited takes the text it shows from the document, for find. A chunk
    // after a cut that the document cannot make gives its text to the chunk before it.
    for (qsizetype index = first; index < last; ++index) {
        if (index >= from && index < to)
            continue;
        if (edited[index - first]) {
            MarkdownWindow::Chunk &chunk = m_window.chunk(index);
            const int start = cutPosition(index);
            int stop = end;
            for (qsizetype next = index + 1; next < last; ++next) {
                if (cutPosition(next) >= 0) {
                    stop = cutPosition(next);
                    break;
                }
            }
            chunk.shown.clear();
            if (start >= 0 && stop > start) {
                QTextCursor range(target);
                range.setPosition(start);
                range.setPosition(std::min(stop, end - 1), QTextCursor::KeepAnchor);
                chunk.shown = QTextDocumentFragment(range).toPlainText();
            }
        }
    }

    // The chunks that come in, each loaded on its own or taken from prefetchChunks(), in a document for
    // those before the window and one for those after it. Their segments have just loaded.
    QList<std::pair<int, int>> fresh;
    const auto stage = [this, &fresh](qsizetype begin, qsizetype stop) {
        auto staged = std::make_unique<QTextDocument>();
        staged->setUndoRedoEnabled(false);
        for (qsizetype index = begin; index < stop; ++index)
            appendBlocks(staged.get(), *enterChunk(index, &fresh));
        return staged;
    };
    const std::unique_ptr<QTextDocument> above = overlap && from < first ? stage(from, first) : nullptr;
    const std::unique_ptr<QTextDocument> below = stage(overlap ? std::max(last, from) : from, to);

    const bool undoable = target->isUndoAvailable();
    const auto follow = [&](int position) {
        QTextCursor cursor;
        if (position >= topCut && position < bottomCut) {
            cursor = QTextCursor(target);
            cursor.setPosition(position);
        }
        return cursor;
    };
    QTextCursor anchorCursor = follow(anchor);
    QTextCursor caretCursor = follow(caret);
    // A caret whose text leaves waits in its chunk, at the same place in the text the chunk shows.
    if (caret >= 0 && caretCursor.isNull()) {
        m_caretChunk = -1;
        for (qsizetype index = first; index < last; ++index) {
            if (cutPosition(index) >= 0 && cutPosition(index) <= caret) {
                m_caretChunk = index;
                m_caretOffset = caret - cutPosition(index);
            }
        }
    }
    {
        const QScopedValueRollback loading(m_loading, true);
        const bool modified = target->isModified();
        // With nothing to undo, the move is part of how the body shows, as loading is. Any steps for
        // Redo are kept above, so this drops nothing.
        if (!undoable)
            target->setUndoRedoEnabled(false);
        // The window takes its new range first: the editor reacts to each change below, and find
        // counts the matches outside the window when the text changes.
        m_window.setRange(from, to);
        linkWindowSegments();
        QTextCursor cursor(target);
        // The changes to the document's text. Each one is an edit block of its own that joins the one
        // before it, so the editor lays out and draws again only the text that it changed, and one
        // Undo takes back all of them (JOPL-0226).
        QList<std::function<void()>> changes;
        if (bottomCut < end) {
            changes.append([&]() {
                cursor.setPosition(std::max(bottomCut - 1, 0));
                cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
                cursor.removeSelectedText();
            });
        }
        if (topCut > 0) {
            changes.append([&]() {
                cursor.setPosition(0);
                if (topCut >= end)
                    cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
                else
                    cursor.setPosition(topCut, QTextCursor::KeepAnchor);
                cursor.removeSelectedText();
            });
        }
        if (above && above->firstBlock().next().isValid()) {
            changes.append([&]() {
                // A line break at the start keeps the first block's format and list; the chunks go in
                // before it, and the empty block before them goes.
                cursor.setPosition(0);
                cursor.insertBlock();
                QTextCursor selection(above.get());
                selection.setPosition(above->firstBlock().next().position() - 1);
                selection.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
                const int length = target->characterCount();
                cursor.setPosition(0);
                cursor.insertFragment(QTextDocumentFragment(selection));
                removeLeadingEmptyBlock(target);
                if (m_style)
                    m_style->apply(target, false, 0, target->characterCount() - length);
            });
        }
        if (below && below->firstBlock().next().isValid()) {
            changes.append([&]() {
                const bool empty = target->characterCount() <= 1;
                const int start = target->characterCount() - 1;
                appendBlocks(target, *below);
                if (empty)
                    removeLeadingEmptyBlock(target);
                if (m_style)
                    m_style->apply(target, false, empty ? 0 : start, target->characterCount() - 1);
            });
        }
        // The window writes the Markdown of its chunks. Where the text between two parts that a move
        // joined or cut is spelled differently, the window loads again from that Markdown. This ends
        // the last change, so the editor sees the window's final text once.
        const auto check = [&]() {
            QString expected;
            for (qsizetype index = from; index < to; ++index)
                expected += std::as_const(m_window).chunk(index).markdown;
            if (serializeWindow(&fresh) == expected)
                return;
            anchorCursor = {};
            caretCursor = {};
            fresh.clear();
            const std::unique_ptr<QTextDocument> all = stage(from, to);
            cursor.setPosition(0);
            cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
            appendBlocks(target, *all);
            removeLeadingEmptyBlock(target);
            if (m_style)
                m_style->apply(target, false, 0, target->characterCount() - 1);
            linkWindowSegments();
            serializeWindow(&fresh);
        };
        if (changes.isEmpty())
            changes.append([]() { });
        for (qsizetype index = 0; index < changes.size(); ++index) {
            if (index == 0) {
                cursor.beginEditBlock();
                if (undoable)
                    target->appendUndoItem(new WindowUndo(this, move, true));
            } else {
                cursor.joinPreviousEditBlock();
            }
            changes[index]();
            if (index + 1 == changes.size()) {
                check();
                move->afterChunks = m_window.chunks();
                move->afterFirst = from;
                move->afterLast = to;
                if (undoable)
                    target->appendUndoItem(new WindowUndo(this, move, false));
            }
            cursor.endEditBlock();
        }
        if (!undoable)
            target->setUndoRedoEnabled(true);
        if (redo)
            placeRedo(target, redo, 0);
        target->setModified(modified);
    }
    m_typedLinkEnd = {};
    updateCodeBlocks();
    updateResourceImageIds();
    Q_EMIT windowChanged();
    prefetchChunks();
    return {
        {u"anchor"_s, anchorCursor.isNull() ? -1 : anchorCursor.position()},
        {u"target"_s, chunkPosition(std::clamp(wanted, from, to - 1))},
        {u"caret"_s, caretCursor.isNull() ? -1 : caretCursor.position()},
    };
}

// Puts the loaded chunk's segments in the split and returns its document: the one that
// prefetchChunks() loaded for the chunk's Markdown, or one loaded now. Adds its segments to `fresh`.
std::shared_ptr<QTextDocument> MarkdownDocument::enterChunk(qsizetype index, QList<std::pair<int, int>> *fresh)
{
    MarkdownWindow::Chunk &chunk = m_window.chunk(index);
    std::shared_ptr<Prefetched> loaded = m_prefetched.take(index);
    if (!loaded || !loaded->document || loaded->markdown != chunk.markdown) {
        loaded = std::make_shared<Prefetched>();
        loaded->markdown = chunk.markdown;
        loaded->base = m_segmentReserve;
        LoadedChunk now = loadChunk(chunk.markdown, m_definitions, loaded->base);
        loaded->document = std::move(now.document);
        loaded->split = std::move(now.split);
        loaded->written = std::move(now.written);
        loaded->shown = std::move(now.shown);
        m_segmentReserve += int(loaded->split.segments.size());
    }
    const int base = loaded->base;
    const int count = int(loaded->split.segments.size());
    if (m_split.segments.size() < base + count)
        m_split.segments.resize(base + count);
    m_written.resize(m_split.segments.size());
    for (int segment = 0; segment < count; ++segment) {
        m_split.segments[base + segment] = loaded->split.segments[segment];
        m_written[base + segment] = loaded->written.value(segment);
    }
    chunk.shown = loaded->shown;
    chunk.prefix = loaded->split.prefix;
    chunk.firstSegment = base;
    chunk.segmentCount = count;
    fresh->append({base, base + count});
    return loaded->document;
}

// Loads the chunks next to the window on worker threads, so a window move while scrolling only copies
// them in (JOPL-0216). So do the chunks that a jump away from the window loads: the ends of the body for
// Ctrl+Home and Ctrl+End, the caret that waits outside the window and the nearest find matches outside
// it (JOPL-0226). Each one numbers its segments from a range kept for it: a segment ends at a line
// break, so a chunk has at most one segment more than line breaks.
void MarkdownDocument::prefetchChunks()
{
    if (!m_window.isActive())
        return;
    const qsizetype first = m_window.first();
    const qsizetype last = m_window.last();
    const qsizetype count = m_window.chunks().size();
    QSet<qsizetype> wanted;
    const auto want = [&](qsizetype from, qsizetype to) {
        for (qsizetype chunk = std::max<qsizetype>(from, 0); chunk < std::min(to, count); ++chunk) {
            if (chunk < first || chunk >= last)
                wanted.insert(chunk);
        }
    };
    // See MarkdownWindow::rangeFor().
    const auto wantJump = [&](qsizetype chunk) {
        if (chunk < 0)
            return;
        const auto [from, to] = m_window.rangeAround(chunk, MarkdownWindow::JumpSize);
        want(from, to);
    };
    want(first - PrefetchChunks, first);
    want(last, last + PrefetchChunks);
    wantJump(0);
    wantJump(count - 1);
    wantJump(m_caretChunk);
    wantJump(m_window.nearestMatch(m_findTerm, m_findSensitivity, false));
    wantJump(m_window.nearestMatch(m_findTerm, m_findSensitivity, true));
    for (auto it = m_prefetched.begin(); it != m_prefetched.end();)
        it = wanted.contains(it.key()) ? std::next(it) : m_prefetched.erase(it);
    for (const qsizetype chunk : std::as_const(wanted)) {
        const QString &markdown = std::as_const(m_window).chunk(chunk).markdown;
        if (m_prefetched.contains(chunk) && m_prefetched.value(chunk)->markdown == markdown)
            continue;
        auto entry = std::make_shared<Prefetched>();
        entry->markdown = markdown;
        entry->base = m_segmentReserve;
        m_segmentReserve += int(markdown.count(u'\n')) + 2;
        m_prefetched.insert(chunk, entry);
        const QPointer<MarkdownDocument> self(this);
        QThread *home = thread();
        const QString definitions = m_definitions;
        const int generation = m_loadGeneration;
        QThreadPool::globalInstance()->start([self, home, entry, definitions, generation, chunk]() {
            auto loaded = std::make_shared<LoadedChunk>(loadChunk(entry->markdown, definitions, entry->base));
            loaded->document->moveToThread(home);
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, entry, loaded, generation, chunk]() {
                    // The entry is still the one kept for the chunk, else a move took it or the body
                    // changed.
                    if (!self || self->m_loadGeneration != generation || self->m_prefetched.value(chunk) != entry)
                        return;
                    entry->document = std::move(loaded->document);
                    entry->split = std::move(loaded->split);
                    entry->written = std::move(loaded->written);
                    entry->shown = std::move(loaded->shown);
                },
                Qt::QueuedConnection);
        });
    }
}

// Undo or redo of a window move puts the window state of its side in place (see WindowUndo). The
// document is still changing, so the rest waits.
void MarkdownDocument::replayWindowMove(const WindowMove &move, bool forward)
{
    if (forward)
        m_window.reset(move.afterChunks, move.afterFirst, move.afterLast);
    else
        m_window.reset(move.beforeChunks, move.beforeFirst, move.beforeLast);
    linkWindowSegments();
    if (m_keepingRedo) {
        m_keptChange.moved = true;
        return;
    }
    m_caretChunk = -1;
    m_replaying = true;
    m_typedLinkEnd = {};
    const int generation = m_loadGeneration;
    QTimer::singleShot(0, this, [this, forward, generation]() {
        if (generation != m_loadGeneration)
            return;
        m_replaying = false;
        updateCodeBlocks();
        updateResourceImageIds();
        update();
        Q_EMIT windowChanged();
        prefetchChunks();
        Q_EMIT windowRestored(!forward);
    });
}

// Takes the steps of the document's redo stack, so a window move can keep them (JOPL-0228): redoes
// each step and reads what it changed, then undoes them all again, so the document and its stacks are
// as they were. Steps that only move the window are left out, since the kept steps move the window
// themselves. Steps already waiting behind a WindowRedo follow. Returns null when nothing waits for
// Redo or a step cannot be read.
std::shared_ptr<const QList<MarkdownDocument::RedoStep>> MarkdownDocument::keepRedo(QTextDocument *target)
{
    WindowRedo *waiting = m_waitingRedo;
    QList<RedoStep> steps;
    bool readable = true;
    {
        const QList<MarkdownWindow::Chunk> chunks = m_window.chunks();
        const qsizetype first = m_window.first();
        const qsizetype last = m_window.last();
        const QScopedValueRollback keeping(m_keepingRedo, true);
        const QScopedValueRollback loading(m_loading, true);
        // The step that each redo read, or -1.
        QList<qsizetype> read;
        // The steps already waiting end the stack, behind `waiting`, which changes nothing here.
        while (target->isRedoAvailable()) {
            m_keptChange = {};
            target->redo();
            if (m_keptChange.waiting) {
                read.append(-1);
                break;
            }
            if (m_keptChange.moved || m_keptChange.changes == 0) {
                read.append(-1);
                continue;
            }
            // One redo makes one change; more would need a step for each.
            if (m_keptChange.changes > 1)
                readable = false;
            RedoStep step;
            step.position = m_keptChange.position;
            step.removed = m_keptChange.removed;
            // A change can reach the paragraph separator after the last block, which no cursor selects.
            const int added = std::min(m_keptChange.added, target->characterCount() - 1 - step.position);
            QTextCursor range(target);
            range.setPosition(step.position);
            range.setPosition(step.position + std::max(added, 0), QTextCursor::KeepAnchor);
            step.fragment = QTextDocumentFragment(range);
            read.append(steps.size());
            steps.append(step);
        }
        for (qsizetype index = read.size() - 1; index >= 0; --index) {
            target->undo();
            if (read[index] >= 0 && !anchorRedoStep(target, &steps[read[index]]))
                readable = false;
        }
        m_window.reset(chunks, first, last);
        linkWindowSegments();
    }
    if (!readable)
        return nullptr;
    if (waiting)
        steps += waiting->waiting();
    if (steps.isEmpty())
        return nullptr;
    return std::make_shared<const QList<RedoStep>>(std::move(steps));
}

// Finds where the step changes the document as it is before the step: in which chunk, and the text
// from the chunk's start up to the end of what it replaces.
bool MarkdownDocument::anchorRedoStep(QTextDocument *target, RedoStep *step) const
{
    step->removed = std::min(step->removed, target->characterCount() - 1 - step->position);
    if (step->removed < 0)
        return false;
    qsizetype chunk = -1;
    for (QTextBlock block = target->begin(); block.isValid() && block.position() <= step->position; block = block.next()) {
        const QVariant segment = block.blockFormat().property(MarkdownWriter::SegmentProperty);
        const int index = segment.isValid() ? chunkOfSegment(segment.toInt()) : -1;
        if (index >= 0)
            chunk = index;
    }
    const int start = chunk >= 0 ? chunkStart(chunk) : -1;
    if (start < 0 || start > step->position)
        return false;
    QTextCursor range(target);
    range.setPosition(start);
    range.setPosition(step->position, QTextCursor::KeepAnchor);
    step->chunk = chunk;
    step->prefix = range.selectedText();
    range.setPosition(step->position);
    range.setPosition(step->position + step->removed, QTextCursor::KeepAnchor);
    step->before = range.selectedText();
    return true;
}

// Puts a WindowRedo for the steps from `index` on at the end of the document's redo stack: it adds the
// item as an undo step and undoes it, which changes nothing.
void MarkdownDocument::placeRedo(QTextDocument *target, std::shared_ptr<const QList<RedoStep>> steps, qsizetype index)
{
    const bool modified = target->isModified();
    auto *item = new WindowRedo(this, std::move(steps), index, !target->isUndoAvailable());
    {
        const QScopedValueRollback keeping(m_keepingRedo, true);
        target->appendUndoItem(item);
        target->undo();
    }
    m_waitingRedo = item;
    target->setModified(modified);
}

// Redo reached a WindowRedo. Its step changes the document after the redo ends, as an edit of its own;
// the steps after it wait behind a new WindowRedo. A WindowRedo at the bottom of the history is then
// the only undo step, and it changes no text, so it is dropped: Undo ends where it ends in a short note.
void MarkdownDocument::redoKeptStep(std::shared_ptr<const QList<RedoStep>> steps, qsizetype index, bool bottom)
{
    const int generation = m_loadGeneration;
    QTimer::singleShot(0, this, [this, steps = std::move(steps), index, bottom, generation]() {
        QTextDocument *target = editableDocument();
        if (generation != m_loadGeneration || !target)
            return;
        if (bottom && !target->isRedoAvailable()) {
            const bool modified = target->isModified();
            target->clearUndoRedoStacks(QTextDocument::UndoStack);
            target->setModified(modified);
        }
        if (!applyRedoStep(target, steps->at(index)))
            return;
        if (index + 1 < steps->size())
            placeRedo(target, steps, index + 1);
    });
}

// Moves the window to the step's chunk and makes the step's change, if the text there is still the text
// the step changes. Returns whether it did.
bool MarkdownDocument::applyRedoStep(QTextDocument *target, const RedoStep &step)
{
    if (!m_window.isActive() || target->isRedoAvailable())
        return false;
    if (step.chunk < m_window.first() || step.chunk >= m_window.last())
        moveWindowTo(step.chunk, 0, -1, -1);
    const int start = step.chunk >= m_window.first() && step.chunk < m_window.last() ? chunkStart(step.chunk) : -1;
    const int position = start + int(step.prefix.size());
    const int end = position + int(step.before.size());
    if (start < 0 || end > target->characterCount() - 1)
        return false;
    QTextCursor cursor(target);
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    if (cursor.selectedText() != step.prefix + step.before)
        return false;
    cursor.beginEditBlock();
    cursor.setPosition(position);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    cursor.insertFragment(step.fragment);
    cursor.endEditBlock();
    Q_EMIT redoneAt(cursor.position());
    return true;
}

// Undo or Redo passed a WindowRedo whose step is in the document's history now. The editor takes the
// next step as part of the same command, as after a window move.
void MarkdownDocument::passKeptRedo(bool undone)
{
    if (m_keepingRedo)
        return;
    const int generation = m_loadGeneration;
    QTimer::singleShot(0, this, [this, undone, generation]() {
        if (generation == m_loadGeneration)
            Q_EMIT windowRestored(undone);
    });
}

QVariantMap MarkdownDocument::outsideMatches(const QString &term, bool caseSensitive)
{
    const Qt::CaseSensitivity sensitivity = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const auto [before, after] = m_window.outsideMatches(term, sensitivity);
    if (term != m_findTerm || sensitivity != m_findSensitivity) {
        m_findTerm = term;
        m_findSensitivity = sensitivity;
        // A window move prefetches when it ends.
        if (!m_loading)
            prefetchChunks();
    }
    return {{u"before"_s, before}, {u"after"_s, after}};
}

bool MarkdownDocument::showMatch(const QString &term, bool caseSensitive, int index, int windowMatches)
{
    const qsizetype chunk = m_window.chunkOfMatch(term, caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive, index, windowMatches);
    return chunk >= 0 && !moveWindowTo(chunk, 0, -1, -1).isEmpty();
}
