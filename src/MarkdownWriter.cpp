#include "MarkdownWriter.h"
#include <QFont>
#include <QRegularExpression>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace MarkdownWriter
{
namespace
{
constexpr QChar lineSeparator = QChar::LineSeparator;

// A stretch of text with one set of inline formats.
struct Run {
    QString text;
    bool raw = false;
    bool code = false;
    bool bold = false;
    bool italic = false;
    bool strike = false;
    QString href;

    bool sameStyle(const Run &other) const
    {
        return raw == other.raw && code == other.code && bold == other.bold && italic == other.italic && strike == other.strike && href == other.href;
    }
    // Whitespace that can move outside emphasis without changing what the reader shows.
    bool isSpace() const
    {
        return !raw && !code && std::all_of(text.begin(), text.end(), [](QChar character) {
            return character == u' ' || character == u'\t';
        });
    }
};

enum class Mark {
    Link,
    Bold,
    Italic,
    Strike
};

struct Open {
    Mark mark;
    QString href;
};

bool hasMark(const Run &run, const Open &open)
{
    switch (open.mark) {
    case Mark::Link:
        return !run.href.isEmpty() && run.href == open.href;
    case Mark::Bold:
        return run.bold;
    case Mark::Italic:
        return run.italic;
    case Mark::Strike:
        return run.strike;
    }
    return false;
}

QString destination(const QString &href)
{
    static const QRegularExpression needsBrackets(u"[\\s()<>]"_s);
    if (!href.contains(needsBrackets))
        return href;
    QString escaped = href;
    escaped.replace(u'<', u"\\<"_s).replace(u'>', u"\\>"_s);
    return u'<' + escaped + u'>';
}

QString opener(const Open &open)
{
    switch (open.mark) {
    case Mark::Link:
        return u"["_s;
    case Mark::Bold:
        return u"**"_s;
    case Mark::Italic:
        return u"*"_s;
    case Mark::Strike:
        return u"~~"_s;
    }
    return {};
}

QString closer(const Open &open)
{
    return open.mark == Mark::Link ? u"]("_s + destination(open.href) + u')' : opener(open);
}

QList<Run> runs(const QTextBlock &block, bool plainWeight)
{
    QList<Run> out;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid())
            continue;
        const QTextCharFormat format = fragment.charFormat();
        Run run;
        run.text = fragment.text();
        if (format.isImageFormat()) {
            // An image pasted into the editor saves as image syntax.
            const QTextImageFormat image = format.toImageFormat();
            const QString syntax = u"!["_s + image.stringProperty(QTextFormat::ImageAltText) + u"]("_s + destination(image.name()) + u')';
            run.text = syntax.repeated(run.text.size());
            run.raw = true;
        } else {
            run.raw = format.boolProperty(RawTextProperty);
        }
        run.code = !run.raw && format.fontFixedPitch();
        run.bold = !plainWeight && format.fontWeight() > QFont::Medium;
        run.italic = format.fontItalic();
        run.strike = format.fontStrikeOut();
        run.href = format.isAnchor() ? format.anchorHref() : QString();
        if (!out.isEmpty() && out.last().sameStyle(run))
            out.last().text += run.text;
        else
            out.append(run);
    }
    return out;
}

bool isAsciiPunctuation(QChar character)
{
    const char16_t code = character.unicode();
    return (code >= u'!' && code <= u'/') || (code >= u':' && code <= u'@') || (code >= u'[' && code <= u'`') || (code >= u'{' && code <= u'~');
}

// Where a line that starts with this text needs a backslash so it stays a paragraph: the offset
// of the character to escape, or -1 when the line start is plain text.
qsizetype lineStartEscape(QStringView line)
{
    static const QRegularExpression heading(u"^#{1,6}(?:[ \\t]|$)"_s);
    static const QRegularExpression bullet(u"^[-+](?:[ \\t]|$)"_s);
    static const QRegularExpression rule(u"^(?:-[ \\t]*){3,}$|^=+[ \\t]*$"_s);
    static const QRegularExpression ordered(u"^([0-9]{1,9})[.)](?:[ \\t]|$)"_s);
    if (line.startsWith(u'>') || heading.matchView(line).hasMatch() || bullet.matchView(line).hasMatch() || rule.matchView(line).hasMatch())
        return 0;
    const auto match = ordered.matchView(line);
    return match.hasMatch() ? match.capturedLength(1) : -1;
}

// Plain text with the backslashes that keep Markdown from reading it as syntax.
QString escapePlain(QStringView text, bool lineStart, const QString &continuation, bool lineBreaks, bool table)
{
    static const QRegularExpression entity(u"^&(?:#[0-9]{1,7}|#[xX][0-9a-fA-F]{1,6}|[A-Za-z][A-Za-z0-9]{1,31});"_s);
    const bool dollarPair = text.count(u'$') >= 2;
    QString out;
    bool start = lineStart;
    for (qsizetype index = 0; index < text.size(); ++index) {
        const QChar character = text[index];
        if (character == lineSeparator) {
            if (lineBreaks) {
                out += u"\\\n"_s + continuation;
                start = true;
            } else {
                out += u' ';
            }
            continue;
        }
        if (start) {
            if (character == u' ' || character == u'\t')
                continue;
            start = false;
            QStringView line = text.sliced(index);
            line = line.first(std::min(line.size(), line.indexOf(lineSeparator) < 0 ? line.size() : line.indexOf(lineSeparator)));
            const qsizetype escapeAt = lineStartEscape(line);
            if (escapeAt > 0) {
                out += line.first(escapeAt);
                index += escapeAt;
                out += u'\\';
                out += text[index];
                continue;
            }
            if (escapeAt == 0)
                out += u'\\';
        }
        const QChar previous = index > 0 ? text[index - 1] : QChar();
        const QChar next = index + 1 < text.size() ? text[index + 1] : QChar();
        switch (character.unicode()) {
        case u'\\':
            out += next.isNull() || isAsciiPunctuation(next) ? u"\\\\"_s : u"\\"_s;
            continue;
        case u'*':
        case u'`':
        case u'[':
        case u']':
        case u'~':
            out += u'\\';
            break;
        case u'_':
            if (!(previous.isLetterOrNumber() && next.isLetterOrNumber()))
                out += u'\\';
            break;
        case u'<':
            if (next.isLetter() || next == u'/' || next == u'!' || next == u'?')
                out += u'\\';
            break;
        case u'&':
            if (entity.matchView(text.sliced(index)).hasMatch())
                out += u'\\';
            break;
        case u'|':
            if (table)
                out += u'\\';
            break;
        case u'$':
            if (dollarPair)
                out += u'\\';
            break;
        default:
            break;
        }
        out += character;
    }
    return out;
}

QString codeSpan(QString content)
{
    content.replace(lineSeparator, u' ');
    if (content.isEmpty())
        return {};
    qsizetype longest = 0;
    qsizetype current = 0;
    for (const QChar character : content) {
        current = character == u'`' ? current + 1 : 0;
        longest = std::max(longest, current);
    }
    const QString fence(longest + 1, u'`');
    const bool pad = content.startsWith(u'`') || content.endsWith(u'`') || (content.startsWith(u' ') && content.endsWith(u' ') && !content.trimmed().isEmpty());
    const QString space = pad ? u" "_s : QString();
    return fence + space + content + space + fence;
}

// Leading and trailing spaces and tabs of a run's text.
void splitSpace(const QString &text, QString *lead, QString *core, QString *trail)
{
    qsizetype first = 0;
    while (first < text.size() && (text[first] == u' ' || text[first] == u'\t'))
        ++first;
    qsizetype last = text.size();
    while (last > first && (text[last - 1] == u' ' || text[last - 1] == u'\t'))
        --last;
    *lead = text.first(first);
    *core = text.sliced(first, last - first);
    *trail = text.sliced(last);
}

// An emphasis delimiter written at [start, end) of the inline Markdown.
struct Delimiter {
    qsizetype start;
    qsizetype end;
    bool opens;
};

// A range of the inline Markdown that holds escaped plain text.
struct PlainRange {
    qsizetype start;
    qsizetype end;
};

// The code point that starts at index, or that ends at index when backward is true.
char32_t codePointAt(const QString &text, qsizetype index, bool backward, qsizetype *first)
{
    *first = index;
    if (backward && text[index].isLowSurrogate() && index > 0 && text[index - 1].isHighSurrogate()) {
        *first = index - 1;
        return QChar::surrogateToUcs4(text[index - 1], text[index]);
    }
    if (!backward && text[index].isHighSurrogate() && index + 1 < text.size() && text[index + 1].isLowSurrogate())
        return QChar::surrogateToUcs4(text[index], text[index + 1]);
    return text[index].unicode();
}

// Punctuation for CommonMark flanking. Unicode symbols count, so the check never misses one.
bool mayBePunctuation(char32_t code)
{
    return (code < 0x80 && isAsciiPunctuation(QChar(code))) || QChar::isPunct(code) || QChar::isSymbol(code);
}

// A character beside a delimiter that stops it from opening or closing emphasis when the other side
// is punctuation. Any character that is not whitespace or ASCII punctuation may be one.
bool mayBlockFlanking(char32_t code)
{
    return !QChar::isSpace(code) && !(code < 0x80 && isAsciiPunctuation(QChar(code)));
}

// Writes the plain characters that keep emphasis delimiters from opening or closing as numeric
// character references, which are punctuation in the Markdown source but show the same character. A
// closing ** after punctuation must not be followed by a letter, and an opening ** before
// punctuation must not follow a letter (CommonMark flanking rules).
QString keepDelimitersFlanking(const QString &markdown, const QList<Delimiter> &delimiters, const QList<PlainRange> &plain)
{
    const auto isPlain = [&plain](qsizetype index) {
        return std::any_of(plain.begin(), plain.end(), [index](const PlainRange &range) {
            return index >= range.start && index < range.end;
        });
    };
    QList<qsizetype> encode;
    for (const Delimiter &delimiter : delimiters) {
        // Adjacent delimiters of the same character form one delimiter run.
        const QChar mark = markdown[delimiter.start];
        qsizetype start = delimiter.start;
        while (start > 0 && markdown[start - 1] == mark)
            --start;
        qsizetype end = delimiter.end;
        while (end < markdown.size() && markdown[end] == mark)
            ++end;
        if (start == 0 || end == markdown.size())
            continue;
        qsizetype before = 0;
        qsizetype after = 0;
        const char32_t previous = codePointAt(markdown, start - 1, true, &before);
        const char32_t next = codePointAt(markdown, end, false, &after);
        if (delimiter.opens && mayBePunctuation(next) && mayBlockFlanking(previous) && isPlain(before))
            encode.append(before);
        else if (!delimiter.opens && mayBePunctuation(previous) && mayBlockFlanking(next) && isPlain(after))
            encode.append(after);
    }
    if (encode.isEmpty())
        return markdown;
    std::sort(encode.begin(), encode.end());
    encode.erase(std::unique(encode.begin(), encode.end()), encode.end());
    QString out;
    qsizetype copied = 0;
    for (const qsizetype index : std::as_const(encode)) {
        out += QStringView(markdown).sliced(copied, index - copied);
        // In escaped plain text a backslash before a letter is literal; it needs its own escape
        // once the letter becomes a reference, which starts with punctuation.
        qsizetype backslashes = 0;
        while (index - backslashes > 0 && markdown[index - backslashes - 1] == u'\\')
            ++backslashes;
        if (backslashes % 2 == 1)
            out += u'\\';
        qsizetype first = 0;
        const char32_t code = codePointAt(markdown, index, false, &first);
        out += u"&#"_s + QString::number(code) + u';';
        copied = index + (QChar::requiresSurrogates(code) ? 2 : 1);
    }
    out += QStringView(markdown).sliced(copied);
    return out;
}

// Inline Markdown for one block's runs. continuation starts each line after a hard break.
QString writeInline(const QList<Run> &runs, const QString &continuation, bool lineBreaks, bool table)
{
    QString out;
    QList<Open> stack;
    QString pending;
    bool lineStart = true;
    QList<Delimiter> delimiters;
    QList<PlainRange> plain;
    const auto writeDelimiter = [&out, &delimiters](const Open &open, bool opens) {
        const qsizetype start = out.size();
        out += opens ? opener(open) : closer(open);
        if (open.mark != Mark::Link)
            delimiters.append({start, out.size(), opens});
    };
    // How many of the following non-space runs keep a mark, so the longest-lasting mark opens first.
    const auto persistence = [&runs](qsizetype from, const Open &open) {
        qsizetype count = 0;
        for (qsizetype index = from; index < runs.size(); ++index) {
            if (runs[index].isSpace())
                continue;
            if (!hasMark(runs[index], open))
                break;
            ++count;
        }
        return count;
    };
    for (qsizetype index = 0; index < runs.size(); ++index) {
        const Run &run = runs[index];
        QString lead, core = run.text, trail;
        if (!run.raw && !run.code) {
            splitSpace(run.text, &lead, &core, &trail);
            if (core.isEmpty()) {
                pending += run.text;
                continue;
            }
        }
        qsizetype keep = 0;
        while (keep < stack.size() && hasMark(run, stack[keep]))
            ++keep;
        for (qsizetype open = stack.size() - 1; open >= keep; --open)
            writeDelimiter(stack[open], false);
        stack.resize(keep);
        if (!lineStart)
            out += pending + lead;
        pending.clear();

        QList<Open> missing;
        const auto isOpen = [&stack](Mark mark) {
            return std::any_of(stack.begin(), stack.end(), [mark](const Open &open) {
                return open.mark == mark;
            });
        };
        if (!run.href.isEmpty() && !isOpen(Mark::Link))
            missing.append({Mark::Link, run.href});
        if (run.bold && !isOpen(Mark::Bold))
            missing.append({Mark::Bold, {}});
        if (run.italic && !isOpen(Mark::Italic))
            missing.append({Mark::Italic, {}});
        if (run.strike && !isOpen(Mark::Strike))
            missing.append({Mark::Strike, {}});
        std::stable_sort(missing.begin(), missing.end(), [&](const Open &left, const Open &right) {
            return persistence(index, left) > persistence(index, right);
        });
        for (const Open &open : std::as_const(missing)) {
            writeDelimiter(open, true);
            stack.append(open);
        }

        const qsizetype contentStart = out.size();
        if (run.raw)
            out += QString(core).replace(lineSeparator, u'\n');
        else if (run.code)
            out += codeSpan(core);
        else
            out += escapePlain(core, lineStart && stack.isEmpty(), continuation, lineBreaks, table);
        if (!run.raw && !run.code)
            plain.append({contentStart, out.size()});
        lineStart = !run.raw && !run.code && lineBreaks && core.endsWith(lineSeparator);
        pending = trail;
    }
    for (qsizetype open = stack.size() - 1; open >= 0; --open)
        writeDelimiter(stack[open], false);
    return keepDelimitersFlanking(out, delimiters, plain);
}

QString quotePrefix(const QTextBlockFormat &format)
{
    return u"> "_s.repeated(format.intProperty(QTextFormat::BlockQuoteLevel));
}

bool isCode(const QTextBlockFormat &format)
{
    return format.hasProperty(QTextFormat::BlockCodeFence) || format.hasProperty(QTextFormat::BlockCodeLanguage);
}

bool isRaw(const Item &item)
{
    return !item.frame && item.block.blockFormat().boolProperty(RawBlockProperty);
}

bool isOrdered(QTextListFormat::Style style)
{
    return style == QTextListFormat::ListDecimal || style == QTextListFormat::ListLowerAlpha || style == QTextListFormat::ListUpperAlpha
        || style == QTextListFormat::ListLowerRoman || style == QTextListFormat::ListUpperRoman;
}

QString blockSource(const QTextBlock &block)
{
    return block.text().replace(lineSeparator, u'\n');
}

QString writeTable(QTextTable *table)
{
    QStringList lines;
    for (int row = 0; row < table->rows(); ++row) {
        QStringList cells;
        for (int column = 0; column < table->columns(); ++column) {
            const QTextTableCell cell = table->cellAt(row, column);
            QStringList parts;
            if (cell.row() == row && cell.column() == column) {
                for (auto it = cell.begin(); !it.atEnd(); ++it) {
                    if (it.currentBlock().isValid() && !it.currentBlock().text().isEmpty())
                        parts.append(writeInline(runs(it.currentBlock(), row == 0), {}, false, true));
                }
            }
            cells.append(parts.join(u' '));
        }
        lines.append(u"| "_s + cells.join(u" | "_s) + u" |"_s);
        if (row == 0) {
            QStringList rules;
            for (int column = 0; column < table->columns(); ++column) {
                const QTextBlockFormat format = table->cellAt(0, column).firstCursorPosition().blockFormat();
                const Qt::Alignment alignment =
                    format.hasProperty(QTextFormat::BlockAlignment) ? format.alignment() & Qt::AlignHorizontal_Mask : Qt::Alignment();
                rules.append(alignment == Qt::AlignHCenter    ? u":-:"_s
                                 : alignment & Qt::AlignRight ? u"--:"_s
                                 : alignment & Qt::AlignLeft  ? u":--"_s
                                                              : u"---"_s);
            }
            lines.append(u"| "_s + rules.join(u" | "_s) + u" |"_s);
        }
    }
    return lines.join(u'\n');
}

QString writeCode(const QList<QTextBlock> &blocks)
{
    const QTextBlockFormat format = blocks.constFirst().blockFormat();
    const QString quote = quotePrefix(format);
    const QString fenceText = format.stringProperty(QTextFormat::BlockCodeFence);
    const QChar fenceCharacter = fenceText.startsWith(u'~') ? u'~' : u'`';
    QStringList lines;
    qsizetype longest = 0;
    for (const QTextBlock &block : blocks) {
        const QString source = blockSource(block);
        qsizetype current = 0;
        for (const QChar character : source) {
            current = character == fenceCharacter ? current + 1 : 0;
            longest = std::max(longest, current);
        }
        for (const QString &line : source.split(u'\n'))
            lines.append(quote + line);
    }
    const QString fence(std::max<qsizetype>(3, longest + 1), fenceCharacter);
    const QString language = format.stringProperty(QTextFormat::BlockCodeLanguage);
    return quote + fence + language + u'\n' + lines.join(u'\n') + u'\n' + quote + fence;
}
}

QList<Item> items(const QTextDocument &document)
{
    QList<Item> out;
    for (auto it = document.rootFrame()->begin(); !it.atEnd(); ++it) {
        if (QTextFrame *frame = it.currentFrame())
            out.append(Item{QTextBlock(), frame});
        else if (it.currentBlock().isValid())
            out.append(Item{it.currentBlock(), nullptr});
    }
    return out;
}

int segment(const Item &item)
{
    const QVariant value = item.frame ? item.frame->frameFormat().property(SegmentProperty) : item.block.blockFormat().property(SegmentProperty);
    return value.isValid() ? value.toInt() : -1;
}

QString write(const QList<Item> &items)
{
    enum class Kind {
        None,
        List,
        Other
    };
    QString out;
    Kind previous = Kind::None;
    // The content indentation of each open list level.
    QList<qsizetype> listWidths;
    const auto append = [&](const QString &chunk, Kind kind) {
        if (chunk.isEmpty())
            return;
        if (!out.isEmpty())
            out += previous == Kind::List && kind == Kind::List ? u"\n"_s : u"\n\n"_s;
        out += chunk;
        previous = kind;
    };

    for (qsizetype index = 0; index < items.size(); ++index) {
        const Item &item = items[index];
        if (item.frame) {
            listWidths.clear();
            if (auto *table = qobject_cast<QTextTable *>(item.frame)) {
                append(writeTable(table), Kind::Other);
            } else {
                QList<Item> inner;
                for (auto it = item.frame->begin(); !it.atEnd(); ++it) {
                    if (it.currentBlock().isValid())
                        inner.append(Item{it.currentBlock(), nullptr});
                }
                append(write(inner), Kind::Other);
            }
            continue;
        }
        const QTextBlock &block = item.block;
        const QTextBlockFormat format = block.blockFormat();
        if (isRaw(item)) {
            QStringList lines;
            for (; index < items.size() && isRaw(items[index]); ++index)
                lines.append(blockSource(items[index].block));
            --index;
            listWidths.clear();
            append(lines.join(u'\n'), Kind::Other);
            continue;
        }
        if (isCode(format)) {
            QList<QTextBlock> blocks;
            for (; index < items.size() && !items[index].frame && isCode(items[index].block.blockFormat())
                 && items[index].block.blockFormat().property(QTextFormat::BlockCodeLanguage) == format.property(QTextFormat::BlockCodeLanguage)
                 && items[index].block.blockFormat().property(QTextFormat::BlockQuoteLevel) == format.property(QTextFormat::BlockQuoteLevel);
                 ++index)
                blocks.append(items[index].block);
            --index;
            listWidths.clear();
            append(writeCode(blocks), Kind::Other);
            continue;
        }

        const QString quote = quotePrefix(format);
        const bool rule = format.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth);
        if (rule)
            append(quote + u"---"_s, Kind::Other);
        const int heading = format.headingLevel();
        const QList<Run> blockRuns = runs(block, heading > 0);

        if (QTextList *list = block.textList()) {
            const QTextListFormat listFormat = list->format();
            const int level = std::max(1, listFormat.indent());
            listWidths.resize(level, 0);
            qsizetype indent = 0;
            for (int parent = 0; parent + 1 < level; ++parent)
                indent += listWidths[parent];
            QString marker = u"-"_s;
            if (isOrdered(listFormat.style())) {
                const int number = std::max(0, listFormat.start()) + list->itemNumber(block);
                marker = QString::number(number) + (listFormat.numberSuffix() == u")"_s ? u")"_s : u"."_s);
            }
            listWidths[level - 1] = marker.size() + 1;
            const QString lead = quote + QString(indent, u' ');
            const QString task = format.marker() == QTextBlockFormat::MarkerType::Checked ? u"[x] "_s
                : format.marker() == QTextBlockFormat::MarkerType::Unchecked              ? u"[ ] "_s
                                                                                          : QString();
            const QString content = writeInline(blockRuns, lead + QString(marker.size() + 1, u' '), true, false);
            append(lead + marker + (content.isEmpty() && task.isEmpty() ? QString() : u" "_s + task + content), Kind::List);
            continue;
        }

        QString lead = quote;
        if (format.indent() > 0 && !listWidths.isEmpty()) {
            // A paragraph that continues a list item.
            qsizetype indent = 0;
            for (int level = 0; level < std::min<qsizetype>(format.indent(), listWidths.size()); ++level)
                indent += listWidths[level];
            lead += QString(indent, u' ');
        } else {
            listWidths.clear();
        }
        if (block.text().trimmed().isEmpty())
            continue;
        if (heading > 0) {
            static const QRegularExpression closingHashes(u"([ \\t])(#+)$"_s);
            QString content = writeInline(blockRuns, {}, false, false);
            content.replace(closingHashes, u"\\1\\\\\\2"_s);
            append(lead + QString(std::min(heading, 6), u'#') + u' ' + content, Kind::Other);
        } else {
            append(lead + writeInline(blockRuns, lead, true, false), Kind::Other);
        }
    }
    return out;
}
}
