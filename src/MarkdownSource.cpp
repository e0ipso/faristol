#include "MarkdownSource.h"
#include <QHash>
#include <QRegularExpression>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace MarkdownSource
{
namespace
{
struct Line {
    qsizetype start = 0;
    // The end of the text, before the line break.
    qsizetype end = 0;
    // The start of the next line.
    qsizetype next = 0;
};

QList<Line> lines(const QString &body)
{
    QList<Line> out;
    const qsizetype size = body.size();
    qsizetype start = 0;
    while (start < size) {
        qsizetype end = start;
        while (end < size && body[end] != u'\n' && body[end] != u'\r')
            ++end;
        qsizetype next = end;
        if (next < size)
            next += body[next] == u'\r' && next + 1 < size && body[next + 1] == u'\n' ? 2 : 1;
        out.append({start, end, next});
        start = next;
    }
    return out;
}

const QRegularExpression &fenceOpening()
{
    static const QRegularExpression pattern(u"^( {0,3})(`{3,}|~{3,})(.*)$"_s);
    return pattern;
}

// The start of an HTML block, but not an autolink such as <https://example.com>.
const QRegularExpression &htmlOpening()
{
    static const QRegularExpression pattern(u"^ {0,3}<(?:[A-Za-z][A-Za-z0-9-]*(?:[\\s/>]|$)|/[A-Za-z]|!|\\?)"_s);
    return pattern;
}

// Joplin's block math.
const QRegularExpression &mathOpening()
{
    static const QRegularExpression pattern(u"^ {0,3}\\$\\$"_s);
    return pattern;
}

// A thematic break, such as --- or * * *.
const QRegularExpression &thematicBreak()
{
    static const QRegularExpression pattern(u"^ {0,3}([-*_])(?:[ \\t]*\\1){2,}[ \\t]*$"_s);
    return pattern;
}

// A link reference definition or a footnote definition.
const QRegularExpression &definition()
{
    static const QRegularExpression pattern(u"^ {0,3}\\[[^\\]]+\\]:"_s);
    return pattern;
}

// CommonMark blank lines hold only spaces and tabs.
bool isBlank(QStringView line)
{
    return std::all_of(line.begin(), line.end(), [](QChar character) {
        return character == u' ' || character == u'\t';
    });
}

// The closing fence pattern for an opening fence, or an empty pattern when the line is not one.
QRegularExpression fenceClosing(QStringView line)
{
    const auto match = fenceOpening().matchView(line);
    if (!match.hasMatch())
        return {};
    const QString fence = match.captured(2);
    if (fence[0] == u'`' && match.capturedView(3).contains(u'`'))
        return {};
    return QRegularExpression(u"^ {0,3}"_s + QRegularExpression::escape(QString(fence[0])) + u"{"_s + QString::number(fence.size()) + u",}[ \t]*$"_s);
}

bool startsRawBlock(QStringView line)
{
    return htmlOpening().matchView(line).hasMatch() || mathOpening().matchView(line).hasMatch() || definition().matchView(line).hasMatch();
}

bool interruptsProse(QStringView line)
{
    return !fenceClosing(line).pattern().isEmpty() || startsRawBlock(line);
}
}

Split split(const QString &body)
{
    Split result;
    const QList<Line> all = lines(body);
    const auto text = [&](qsizetype index) {
        return QStringView(body).sliced(all[index].start, all[index].end - all[index].start);
    };
    const qsizetype count = all.size();
    // A thematic break between blank lines, which the writer cannot write back as its source.
    const auto loneBreak = [&](qsizetype index) {
        return thematicBreak().matchView(text(index)).hasMatch() && (index + 1 == count || isBlank(text(index + 1)));
    };
    qsizetype index = 0;
    while (index < count && isBlank(text(index)))
        ++index;
    result.prefix = body.left(index < count ? all[index].start : body.size());

    while (index < count) {
        const qsizetype first = index;
        Segment segment;
        const QRegularExpression closing = fenceClosing(text(index));
        if (!closing.pattern().isEmpty()) {
            // A fenced block runs to its closing fence, or to the end of the body.
            segment.kind = Segment::Code;
            ++index;
            while (index < count && !closing.matchView(text(index)).hasMatch())
                ++index;
            if (index == count)
                --index;
        } else if (mathOpening().matchView(text(index)).hasMatch()) {
            segment.kind = Segment::Raw;
            const bool closedOnFirstLine = text(index).trimmed().size() > 2 && text(index).trimmed().endsWith(u"$$"_s);
            if (!closedOnFirstLine) {
                ++index;
                while (index < count && !text(index).contains(u"$$"_s))
                    ++index;
                if (index == count)
                    --index;
            }
        } else if (startsRawBlock(text(index))) {
            // HTML and definitions run to the next blank line.
            segment.kind = Segment::Raw;
            while (index + 1 < count && !isBlank(text(index + 1)))
                ++index;
        } else if (loneBreak(index)) {
            // A lone thematic break shows as source. Deciding that here saves loading the whole body
            // a second time.
            segment.kind = Segment::Raw;
        } else {
            // Prose runs to a blank line. An indented line after blank lines continues it, as a
            // list item's paragraph or indented code does, unless it is a lone thematic break.
            while (true) {
                while (index + 1 < count && !isBlank(text(index + 1)) && !interruptsProse(text(index + 1)))
                    ++index;
                qsizetype next = index + 1;
                while (next < count && isBlank(text(next)))
                    ++next;
                if (next == index + 1 || next == count || !(text(next).startsWith(u' ') || text(next).startsWith(u'\t')) || loneBreak(next))
                    break;
                index = next;
            }
        }
        const qsizetype segmentEnd = all[index].end;
        segment.text = body.sliced(all[first].start, segmentEnd - all[first].start);
        ++index;
        while (index < count && isBlank(text(index)))
            ++index;
        // The separator runs from the end of the segment's last line to the next segment.
        const qsizetype nextStart = index < count ? all[index].start : body.size();
        segment.separator = body.sliced(segmentEnd, nextStart - segmentEnd);
        result.segments.append(segment);
    }
    return result;
}

namespace
{
QString definitionsIn(const QList<Segment> &segments)
{
    static const QRegularExpression reference(u"^ {0,3}\\[(?!\\^)[^\\]]+\\]:[ \\t]*\\S.*$"_s, QRegularExpression::MultilineOption);
    QStringList found;
    for (const Segment &segment : segments) {
        if (segment.kind != Segment::Raw)
            continue;
        auto matches = reference.globalMatch(segment.text);
        while (matches.hasNext())
            found.append(matches.next().captured());
    }
    return found.join(u'\n');
}
}

QString referenceDefinitions(const QString &body)
{
    return definitionsIn(split(body).segments);
}

namespace
{
// A segment that a new part can start with: a fenced block, or a top-level paragraph or heading.
// List items, block quotes, tables and indented text continue what comes before them.
bool startsPart(const Segment &segment)
{
    if (segment.kind == Segment::Code)
        return true;
    if (segment.kind != Segment::Rich)
        return false;
    static const QRegularExpression continuation(u"^(?:[ \\t]|[-*+>|]|\\d{1,9}[.)])"_s);
    return !continuation.match(segment.text).hasMatch();
}

// The end of an HTML block that runs across blank lines (CommonMark types 1 to 5), when the text
// opens one and does not close it; else empty.
QString openHtmlBlockEnd(const QString &text)
{
    static const QRegularExpression opening(u"<!--|<\\?|<![A-Za-z]|<!\\[CDATA\\[|<(pre|script|style|textarea)(?=[\\s>]|$)"_s,
                                            QRegularExpression::CaseInsensitiveOption);
    qsizetype from = 0;
    QString end;
    while (true) {
        if (!end.isEmpty()) {
            const qsizetype closed = text.indexOf(end, from, Qt::CaseInsensitive);
            if (closed < 0)
                return end;
            from = closed + end.size();
            end.clear();
        }
        const auto match = opening.match(text, from);
        if (!match.hasMatch())
            return {};
        const QString found = match.captured().toLower();
        end = found == u"<!--"_s        ? u"-->"_s
            : found == u"<?"_s          ? u"?>"_s
            : found == u"<![cdata["_s   ? u"]]>"_s
            : found.startsWith(u"<!"_s) ? u">"_s
                                        : u"</"_s + match.captured(1).toLower() + u'>';
        from = match.capturedEnd();
    }
}
}

QStringList chunks(const QString &body, qsizetype size, bool includeReferences)
{
    const Split parts = split(body);
    QStringList out;
    QString current = parts.prefix;
    QString htmlEnd;
    for (const Segment &segment : parts.segments) {
        if (current.size() >= size && htmlEnd.isEmpty() && startsPart(segment)) {
            out.append(current);
            current.clear();
        }
        if (!htmlEnd.isEmpty()) {
            const qsizetype closed = segment.text.indexOf(htmlEnd, 0, Qt::CaseInsensitive);
            if (closed >= 0)
                htmlEnd = openHtmlBlockEnd(segment.text.sliced(closed + htmlEnd.size()));
        } else {
            htmlEnd = openHtmlBlockEnd(segment.text);
        }
        current += segment.text + segment.separator;
    }
    if (!current.isEmpty() || out.isEmpty())
        out.append(current);
    if (includeReferences && out.size() > 1) {
        const QString definitions = definitionsIn(parts.segments);
        if (!definitions.isEmpty()) {
            for (QString &part : out)
                part += u"\n\n"_s + definitions;
        }
    }
    return out;
}

QString escapeUnmatchedHtml(const QString &text)
{
    if (!text.contains(u'<'))
        return text;

    // Ignore angle brackets inside code, escapes, HTML comments and Markdown link destinations.
    // NoteSections already extracts standalone fenced blocks, but containers can still hold them.
    static const QRegularExpression tokens(
        uR"rx(
            ^[ \t>]*(?:(?:[-*+]|\d{1,9}[.)])[ \t]+)?(?<fence>~{3,})[^\r\n]*\R
                [\s\S]*?(?:^[ \t>]*\k<fence>~*[ \t]*\r?$|\z)
          | (?:\A|^[ \t]*\r?\n)(?:(?:[ ]{4}|\t)[^\r\n]*(?:\r?\n|\z))+
          | ^[ ]{0,3}(?:>[ \t]?+[ ]{0,3})*>[ \t]?+(?:[ ]{4}|\t)[^\r\n]*
          | (?<!`)(?<ticks>`+)(?!`)[\s\S]*?(?<!`)\k<ticks>(?!`)
          | \\[^\r\n]
          | <!--[\s\S]*?(?:-->|\z)
          | \]\([ \t\r\n]*<[^<>\r\n]*>
          | ^[ ]{0,3}\[[^\]\r\n]+\]:[ \t]*(?:\r?\n[ \t]*)?<[^<>\r\n]*>
          | <(?<close>/)?(?<name>[A-Za-z][A-Za-z0-9-]*)(?=[\s/>])(?:[^<>"']|"[^"]*"|'[^']*')*>
        )rx"_s,
        QRegularExpression::ExtendedPatternSyntaxOption | QRegularExpression::MultilineOption);
    static const QStringList voidElements{
        u"area"_s,
        u"base"_s,
        u"br"_s,
        u"col"_s,
        u"embed"_s,
        u"hr"_s,
        u"img"_s,
        u"input"_s,
        u"link"_s,
        u"meta"_s,
        u"param"_s,
        u"source"_s,
        u"track"_s,
        u"wbr"_s,
    };

    enum class Treatment {
        Literal,
        Keep,
        CloseVoid
    };
    struct Tag {
        qsizetype start;
        qsizetype end;
        Treatment treatment;
    };
    QList<Tag> tags;
    QHash<QString, QList<qsizetype>> openings;
    auto matches = tokens.globalMatch(text);
    while (matches.hasNext()) {
        const auto match = matches.next();
        if (match.capturedStart(u"name"_s) < 0 || match.capturedView().endsWith(u"/>"_s))
            continue;
        const QString name = match.captured(u"name"_s).toLower();
        auto treatment = Treatment::Literal;
        if (match.capturedStart(u"close"_s) >= 0) {
            auto opening = openings.find(name);
            if (opening != openings.end() && !opening->isEmpty()) {
                tags[opening->takeLast()].treatment = Treatment::Keep;
                treatment = Treatment::Keep;
            }
        } else if (voidElements.contains(name)) {
            treatment = Treatment::CloseVoid;
        } else {
            openings[name].append(tags.size());
        }
        tags.append({match.capturedStart(), match.capturedEnd(), treatment});
    }

    // Qt buffers following text until the number of opened and closed HTML tags matches. Escape
    // unmatched pseudo-tags such as <file-name>, and explicitly close void tags such as <br>.
    QString result;
    const QStringView source(text);
    qsizetype cursor = 0;
    for (const Tag &tag : tags) {
        if (tag.treatment == Treatment::Keep)
            continue;
        if (tag.treatment == Treatment::CloseVoid) {
            result += source.sliced(cursor, tag.end - cursor - 1);
            result += u"/>"_s;
        } else {
            result += source.sliced(cursor, tag.start - cursor);
            result += source.sliced(tag.start, tag.end - tag.start).toString().toHtmlEscaped();
        }
        cursor = tag.end;
    }
    return cursor ? result + source.sliced(cursor) : text;
}

bool protect(const QString &text, QString *protectedText, QStringList *spans)
{
    // Code spans and escapes stay as they are; the other alternatives are protected.
    static const QRegularExpression pattern(
        u"(`+)[\\s\\S]*?(?<!`)\\1(?!`)"
        u"|\\\\[\\s\\S]"
        u"|(!\\[[^\\]]*\\](?:\\([^)]*\\)|\\[[^\\]]*\\])?"
        u"|\\[\\^[^\\]\\s]+\\]"
        u"|<!--[\\s\\S]*?-->"
        u"|</?[A-Za-z][A-Za-z0-9-]*(?:\\s[^<>]*)?/?>"
        u"|\\$[^\\s$](?:[^$\\n]*[^\\s$])?\\$(?!\\d))"_s);
    for (const QChar character : text) {
        if (character.unicode() >= firstPlaceholder && character.unicode() < firstPlaceholder + placeholderCount)
            return false;
    }
    QString out;
    QStringList found;
    qsizetype cursor = 0;
    auto matches = pattern.globalMatch(text);
    while (matches.hasNext()) {
        const auto match = matches.next();
        if (match.capturedStart(2) < 0)
            continue;
        if (found.size() == placeholderCount)
            return false;
        out += QStringView(text).sliced(cursor, match.capturedStart() - cursor);
        out += QChar(char16_t(firstPlaceholder + found.size()));
        found.append(match.captured());
        cursor = match.capturedEnd();
    }
    out += QStringView(text).sliced(cursor);
    *protectedText = out;
    *spans = found;
    return true;
}
}
