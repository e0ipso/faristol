#include "MarkdownSource.h"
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
        } else {
            // Prose runs to a blank line. An indented line after blank lines continues it, as a
            // list item's paragraph or indented code does.
            while (true) {
                while (index + 1 < count && !isBlank(text(index + 1)) && !interruptsProse(text(index + 1)))
                    ++index;
                qsizetype next = index + 1;
                while (next < count && isBlank(text(next)))
                    ++next;
                if (next == index + 1 || next == count || !(text(next).startsWith(u' ') || text(next).startsWith(u'\t')))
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

QString referenceDefinitions(const QString &body)
{
    static const QRegularExpression reference(u"^ {0,3}\\[(?!\\^)[^\\]]+\\]:[ \\t]*\\S.*$"_s, QRegularExpression::MultilineOption);
    QStringList found;
    for (const Segment &segment : split(body).segments) {
        if (segment.kind != Segment::Raw)
            continue;
        auto matches = reference.globalMatch(segment.text);
        while (matches.hasNext())
            found.append(matches.next().captured());
    }
    return found.join(u'\n');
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
