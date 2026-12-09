#include "MarkdownSourceText.h"
#include <QHash>
#include <QList>
#include <algorithm>
#include <optional>

namespace MarkdownSourceText
{
namespace
{
// A table of common run lengths with more cells than this costs too much for a keystroke.
constexpr qsizetype maxTableCells = 1 << 18;

// The characters that a plain-text QTextDocument reads as a line break. CR then LF is one break.
bool isLineBreak(QChar character)
{
    switch (character.unicode()) {
    case u'\n':
    case u'\r':
    case QChar::LineSeparator:
    case QChar::ParagraphSeparator:
    case 0xFDD0: // QTextBeginningOfFrame
    case 0xFDD1: // QTextEndOfFrame
        return true;
    default:
        return false;
    }
}

// A quick test for most characters of a note. Below U+00A0, a plain-text QTextDocument changes
// only LF and CR (test_plainTextNormalisation), so the characters from the space up show as they
// are. Other characters take the full test.
bool showsAsItIs(QChar character)
{
    return character.unicode() >= u' ' && character.unicode() < QChar::Nbsp;
}

// The character that a plain-text QTextDocument gives back for a character within a line.
QChar shownCharacter(QChar character)
{
    return character == QChar::Nbsp ? QChar(u' ') : character;
}

// The length of the line break that starts at `index`: 2 for CRLF, 1 for any other break and 0
// when there is none.
qsizetype lineBreakAt(QStringView text, qsizetype index)
{
    if (text[index] == u'\r' && index + 1 < text.size() && text[index + 1] == u'\n')
        return 2;
    return isLineBreak(text[index]) ? 1 : 0;
}

// The length of the line break that ends at `end` and does not start before `from`.
qsizetype lineBreakBefore(QStringView text, qsizetype end, qsizetype from)
{
    if (text[end - 1] == u'\n' && end - 2 >= from && text[end - 2] == u'\r')
        return 2;
    return isLineBreak(text[end - 1]) ? 1 : 0;
}

// The same place in the original text and in the edited text.
struct Position {
    qsizetype original = 0;
    qsizetype edited = 0;
};

// The start of the first line that differs, in both texts. Nothing when the texts are the same.
std::optional<Position> firstChangedLine(QStringView original, QStringView edited)
{
    Position line;
    Position at;
    while (at.original < original.size() && at.edited < edited.size()) {
        if (original[at.original] == edited[at.edited] && showsAsItIs(original[at.original])) {
            ++at.original;
            ++at.edited;
            continue;
        }
        const qsizetype breakSize = lineBreakAt(original, at.original);
        if (edited[at.edited] != (breakSize > 0 ? QChar(u'\n') : shownCharacter(original[at.original])))
            return line;
        at.original += std::max<qsizetype>(breakSize, 1);
        ++at.edited;
        if (breakSize > 0)
            line = at;
    }
    if (at.original == original.size() && at.edited == edited.size())
        return std::nullopt;
    return line;
}

// The start of the whole lines at the end that are the same in both texts, not before `from`.
// Nothing when the last lines differ.
std::optional<Position> sameLinesAtEnd(QStringView original, QStringView edited, Position from)
{
    std::optional<Position> line;
    Position at{original.size(), edited.size()};
    while (at.original > from.original && at.edited > from.edited) {
        if (original[at.original - 1] == edited[at.edited - 1] && showsAsItIs(original[at.original - 1])) {
            --at.original;
            --at.edited;
            continue;
        }
        const qsizetype breakSize = lineBreakBefore(original, at.original, from.original);
        if (edited[at.edited - 1] != (breakSize > 0 ? QChar(u'\n') : shownCharacter(original[at.original - 1])))
            break;
        if (breakSize > 0)
            line = at;
        at.original -= std::max<qsizetype>(breakSize, 1);
        --at.edited;
    }
    return line;
}

// A line of the original text: its text, then its line break, which the last line lacks.
struct SourceLine {
    qsizetype start = 0;
    qsizetype end = 0;
    qsizetype next = 0;
};

QStringView textOf(QStringView original, const SourceLine &line)
{
    return original.sliced(line.start, line.end - line.start);
}

QStringView lineBreakOf(QStringView original, const SourceLine &line)
{
    return original.sliced(line.end, line.next - line.end);
}

// The lines of `text` from the line start `from` up to the line start `to`, or to the end of the
// text when `to` is -1.
QList<SourceLine> sourceLines(QStringView text, qsizetype from, qsizetype to)
{
    QList<SourceLine> lines;
    for (qsizetype start = from;;) {
        qsizetype end = start;
        while (end < text.size() && !isLineBreak(text[end]))
            ++end;
        const qsizetype next = end < text.size() ? end + lineBreakAt(text, end) : end;
        lines.append({start, end, next});
        if (next == end || next == to)
            return lines;
        start = next;
    }
}

// The lines of `text`, split at LF, from the line start `from` up to the line start `to`, or to
// the end of the text when `to` is -1.
QList<QStringView> plainLines(QStringView text, qsizetype from, qsizetype to)
{
    QList<QStringView> lines;
    for (qsizetype start = from;;) {
        const qsizetype end = text.indexOf(u'\n', start);
        if (end < 0) {
            lines.append(text.sliced(start));
            return lines;
        }
        lines.append(text.sliced(start, end - start));
        if (end + 1 == to)
            return lines;
        start = end + 1;
    }
}

// An original line and an edited line that are the same, by their index among the changed lines.
struct LinePair {
    qsizetype source = 0;
    qsizetype edit = 0;
};

// Original lines and edited lines that are still to align.
struct LineRange {
    qsizetype sourceStart = 0;
    qsizetype sourceEnd = 0;
    qsizetype editStart = 0;
    qsizetype editEnd = 0;
};

// The longest run of `pairs`, which are in original line order, whose edited lines are in order
// too (patience sorting).
QList<LinePair> longestOrderedRun(const QList<LinePair> &pairs)
{
    // ends[n] is the pair that ends the run of n + 1 pairs with the earliest edited line so far.
    QList<qsizetype> ends;
    QList<qsizetype> previous(pairs.size(), -1);
    for (qsizetype index = 0; index < pairs.size(); ++index) {
        const auto place = std::lower_bound(ends.begin(), ends.end(), pairs[index].edit, [&](qsizetype end, qsizetype edit) {
            return pairs[end].edit < edit;
        });
        if (place != ends.begin())
            previous[index] = *(place - 1);
        if (place == ends.end())
            ends.append(index);
        else
            *place = index;
    }
    QList<LinePair> run(ends.size());
    qsizetype index = ends.isEmpty() ? -1 : ends.last();
    for (qsizetype count = ends.size(); count > 0; index = previous[index])
        run[--count] = pairs[index];
    return run;
}

// Lines that occur once among the original lines and once among the edited lines of `range`, in
// the longest run that keeps both orders (patience diff).
QList<LinePair> uniqueLines(const QList<QStringView> &sources, const QList<QStringView> &edits, const LineRange &range)
{
    struct Occurrences {
        qsizetype sources = 0;
        qsizetype edits = 0;
        qsizetype edit = -1;
    };
    QHash<QStringView, Occurrences> occurrences;
    occurrences.reserve(range.sourceEnd - range.sourceStart);
    for (qsizetype index = range.sourceStart; index < range.sourceEnd; ++index)
        ++occurrences[sources[index]].sources;
    for (qsizetype index = range.editStart; index < range.editEnd; ++index) {
        const auto found = occurrences.find(edits[index]);
        if (found != occurrences.end()) {
            ++found->edits;
            found->edit = index;
        }
    }
    QList<LinePair> pairs;
    for (qsizetype index = range.sourceStart; index < range.sourceEnd; ++index) {
        const Occurrences line = occurrences.value(sources[index]);
        if (line.sources == 1 && line.edits == 1)
            pairs.append({index, line.edit});
    }
    return longestOrderedRun(pairs);
}

// The longest common run of the lines in `range`, from a table of run lengths. A range too large
// for the table gets no pairs, so its edited lines are written as they are.
QList<LinePair> commonLines(const QList<QStringView> &sources, const QList<QStringView> &edits, const LineRange &range)
{
    const qsizetype rows = range.sourceEnd - range.sourceStart;
    const qsizetype columns = range.editEnd - range.editStart;
    if (rows * columns > maxTableCells)
        return {};
    const auto same = [&](qsizetype row, qsizetype column) {
        return sources[range.sourceStart + row] == edits[range.editStart + column];
    };
    // The cell of a row and a column holds the length of the longest common run from there on.
    const qsizetype width = columns + 1;
    QList<int> lengths((rows + 1) * width, 0);
    const auto length = [&](qsizetype row, qsizetype column) {
        return lengths[row * width + column];
    };
    for (qsizetype row = rows - 1; row >= 0; --row) {
        for (qsizetype column = columns - 1; column >= 0; --column)
            lengths[row * width + column] = same(row, column) ? length(row + 1, column + 1) + 1 : std::max(length(row + 1, column), length(row, column + 1));
    }
    QList<LinePair> pairs;
    for (qsizetype row = 0, column = 0; row < rows && column < columns;) {
        if (same(row, column))
            pairs.append({range.sourceStart + row++, range.editStart + column++});
        else if (length(row + 1, column) >= length(row, column + 1))
            ++row;
        else
            ++column;
    }
    return pairs;
}

// The pairs of the same original and edited lines, in order. In each range, the same lines at its
// start and end pair first. Lines that occur once on each side then anchor it, and the ranges
// between the anchors align in the same way. A range with no such line aligns by its longest
// common run.
QList<LinePair> alignLines(const QList<QStringView> &sources, const QList<QStringView> &edits)
{
    QList<LinePair> pairs;
    QList<LineRange> ranges{{0, sources.size(), 0, edits.size()}};
    while (!ranges.isEmpty()) {
        LineRange range = ranges.takeLast();
        while (range.sourceStart < range.sourceEnd && range.editStart < range.editEnd && sources[range.sourceStart] == edits[range.editStart])
            pairs.append({range.sourceStart++, range.editStart++});
        while (range.sourceStart < range.sourceEnd && range.editStart < range.editEnd && sources[range.sourceEnd - 1] == edits[range.editEnd - 1])
            pairs.append({--range.sourceEnd, --range.editEnd});
        if (range.sourceStart == range.sourceEnd || range.editStart == range.editEnd)
            continue;
        const QList<LinePair> anchors = uniqueLines(sources, edits, range);
        if (anchors.isEmpty()) {
            pairs.append(commonLines(sources, edits, range));
            continue;
        }
        LinePair from{range.sourceStart, range.editStart};
        for (const LinePair &anchor : anchors) {
            ranges.append({from.source, anchor.source, from.edit, anchor.edit});
            from = {anchor.source + 1, anchor.edit + 1};
        }
        ranges.append({from.source, range.sourceEnd, from.edit, range.editEnd});
        pairs.append(anchors);
    }
    std::sort(pairs.begin(), pairs.end(), [](const LinePair &first, const LinePair &second) {
        return first.source < second.source;
    });
    return pairs;
}

// Appends a line break, or the lines after the changed lines. A CR that LF follows would read as
// one CRLF line break instead of two, so the CR becomes CRLF first.
void appendApart(QString &restored, QStringView text)
{
    if (text.startsWith(u'\n') && restored.endsWith(u'\r'))
        restored.append(u'\n');
    restored.append(text);
}

// The lines between the same lines at the start and at the end of both texts.
struct ChangedLines {
    QList<SourceLine> sources;
    QList<QStringView> edits;
    // Whether the lines run to the end of the text, so that the last edited line has no line break.
    bool endsText = false;
};

// The line break for a new line with no line break before it among the changed lines: the line
// break before them, or else the line break of the first original line, or else LF.
QStringView firstLineBreak(QStringView original, const ChangedLines &changed)
{
    const SourceLine &first = changed.sources.first();
    if (first.start > 0) {
        const qsizetype size = lineBreakBefore(original, first.start, 0);
        return original.sliced(first.start - size, size);
    }
    const QStringView lineBreak = lineBreakOf(original, first);
    return lineBreak.isEmpty() ? QStringView(u"\n") : lineBreak;
}

// Appends the edited lines. A line paired with an original line writes that line's text, and any
// other line its edited text. Each line but the last of the text then writes the line break of
// its original line. A changed line takes the line break of the original line it replaces,
// counted from the end of the changed run, so that a join keeps the line break after the joined
// lines. A line with neither repeats the line break before it.
void appendLines(QString &restored, QStringView original, const ChangedLines &changed, const QList<LinePair> &pairs)
{
    QStringView lineBreak = firstLineBreak(original, changed);
    const auto appendLine = [&](qsizetype edit, QStringView text, const SourceLine *source) {
        restored.append(text);
        if (changed.endsText && edit == changed.edits.size() - 1)
            return;
        if (source && !lineBreakOf(original, *source).isEmpty())
            lineBreak = lineBreakOf(original, *source);
        appendApart(restored, lineBreak);
    };
    qsizetype source = 0;
    qsizetype edit = 0;
    for (qsizetype index = 0; index <= pairs.size(); ++index) {
        const bool last = index == pairs.size();
        const LinePair pair = last ? LinePair{changed.sources.size(), changed.edits.size()} : pairs[index];
        // The changed run: original lines that the edit replaced, then the edited lines in their place.
        const qsizetype replaced = pair.source - source;
        const qsizetype written = pair.edit - edit;
        for (qsizetype line = 0; line < written; ++line) {
            const qsizetype replacedLine = source + replaced - written + line;
            appendLine(edit + line, changed.edits[edit + line], replacedLine >= source ? &changed.sources[replacedLine] : nullptr);
        }
        if (!last) {
            const SourceLine &kept = changed.sources[pair.source];
            appendLine(pair.edit, textOf(original, kept), &kept);
        }
        source = pair.source + 1;
        edit = pair.edit + 1;
    }
}
}

QString normalise(QStringView text)
{
    QString shown(text.size(), Qt::Uninitialized);
    QChar *out = shown.data();
    for (qsizetype index = 0; index < text.size();) {
        const qsizetype breakSize = lineBreakAt(text, index);
        *out++ = breakSize > 0 ? QChar(u'\n') : shownCharacter(text[index]);
        index += std::max<qsizetype>(breakSize, 1);
    }
    shown.truncate(out - shown.constData());
    return shown;
}

QString restoreSource(const QString &original, const QString &edited)
{
    // The common case is one edit: the lines before and after it are the same in one pass each,
    // and only the few lines between them are aligned.
    const std::optional<Position> start = firstChangedLine(original, edited);
    if (!start)
        return original;
    const std::optional<Position> end = sameLinesAtEnd(original, edited, *start);
    ChangedLines changed;
    changed.sources = sourceLines(original, start->original, end ? end->original : -1);
    changed.edits = plainLines(edited, start->edited, end ? end->edited : -1);
    changed.endsText = !end;
    const QString shownText = normalise(QStringView(original).sliced(start->original, (end ? end->original : original.size()) - start->original));
    const QList<QStringView> shown = plainLines(shownText, 0, end ? shownText.size() : -1);
    Q_ASSERT(shown.size() == changed.sources.size());

    QString restored;
    restored.reserve(original.size() + edited.size() - start->edited);
    restored.append(QStringView(original).first(start->original));
    appendLines(restored, original, changed, alignLines(shown, changed.edits));
    if (end)
        appendApart(restored, QStringView(original).sliced(end->original));
    return restored;
}

QString replaceShown(const QString &original, qsizetype position, qsizetype removed, const QString &inserted)
{
    // A CRLF line break shows as one character; every other character shows as one.
    const auto sourceOffset = [&original](qsizetype from, qsizetype shown) {
        for (; shown > 0 && from < original.size(); --shown)
            from += std::max<qsizetype>(lineBreakAt(original, from), 1);
        return from;
    };
    const qsizetype start = sourceOffset(0, position);
    const qsizetype end = sourceOffset(start, removed);
    const QString replaced = original.sliced(start, end - start);
    QString written;
    if (std::any_of(replaced.cbegin(), replaced.cend(), isLineBreak)) {
        written = restoreSource(replaced, inserted);
    } else {
        // The line break that ends the line where the text goes, or else the one before it.
        qsizetype next = end;
        while (next < original.size() && !lineBreakAt(original, next))
            ++next;
        QStringView lineBreak;
        if (next < original.size())
            lineBreak = QStringView(original).sliced(next, lineBreakAt(original, next));
        else if (start > 0)
            lineBreak = QStringView(original).first(start).last(lineBreakBefore(original, start, 0));
        written = inserted;
        if (!lineBreak.isEmpty() && lineBreak != u"\n")
            written.replace(u'\n', lineBreak.toString());
    }
    QString restored;
    restored.reserve(original.size() - replaced.size() + written.size() + 1);
    restored.append(QStringView(original).first(start));
    appendApart(restored, written);
    appendApart(restored, QStringView(original).sliced(end));
    return restored;
}
}
