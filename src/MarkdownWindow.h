#pragma once
#include <QList>
#include <QString>
#include <utility>

// The chunks of a long note body and the run of them, the window, that the editor's document holds
// (JOPL-0216). Typing lays out, styles and writes only the window. The chunks before and after it stay
// Markdown, so the body is the Markdown before the window, the window's Markdown and the Markdown
// after it, joined byte for byte.
class MarkdownWindow
{
public:
    struct Chunk {
        // The chunk's Markdown. A chunk in the window has the Markdown it had when it went in.
        QString markdown;
        // The text that the chunk shows, as the editor's plain text has it, for find.
        QString shown;
        // While the chunk is in the window: blank lines before its first segment, and its segments
        // in the document's split, the first and the count.
        QString prefix;
        int firstSegment = -1;
        int segmentCount = 0;
    };

    // Where a part of the window's Markdown starts: the offset, its segment and its first item of
    // MarkdownWriter::items().
    struct PartStart {
        qsizetype offset = 0;
        int segment = -1;
        qsizetype item = 0;
    };

    // The size of a chunk of a long body and the size of the window, in characters of Markdown. A
    // window move while scrolling loads one chunk, which keeps the move within a frame budget.
    static constexpr qsizetype ChunkSize = 8 * 1024;
    static constexpr qsizetype WindowSize = 64 * 1024;

    // Holds the chunks with the chunks from `first` up to `last` in the window.
    void reset(const QList<Chunk> &chunks, qsizetype first, qsizetype last);
    void clear();
    bool isActive() const;

    const QList<Chunk> &chunks() const;
    Chunk &chunk(qsizetype index);
    const Chunk &chunk(qsizetype index) const;
    qsizetype first() const;
    qsizetype last() const;
    // Puts the chunks from `first` up to `last` in the window.
    void setRange(qsizetype first, qsizetype last);

    // The Markdown before and after the window.
    const QString &before() const;
    const QString &after() const;

    // The chunk that holds the body's character at `offset`, counting each chunk's Markdown.
    qsizetype chunkAt(qsizetype offset) const;
    // The Markdown offset in the body where the chunk starts.
    qsizetype offsetOf(qsizetype chunk) const;
    // A window of at least WindowSize characters, or all chunks, with `chunk` in its middle.
    std::pair<qsizetype, qsizetype> rangeAround(qsizetype chunk) const;
    // The window for `chunk`: when it is in the window or next to it, the window moves by as few
    // chunks as keep a chunk on each side of it; otherwise see rangeAround().
    std::pair<qsizetype, qsizetype> rangeFor(qsizetype chunk) const;
    // The characters of Markdown of the chunks from `from` up to `to`.
    qsizetype sizeOf(qsizetype from, qsizetype to) const;

    // The matches of `term` in the text that the chunks before and after the window show. A match
    // never crosses chunks, which end at a paragraph break.
    std::pair<int, int> outsideMatches(const QString &term, Qt::CaseSensitivity sensitivity) const;
    // The chunk outside the window that holds the match `index` of all the body's matches, where the
    // window has `windowMatches` of them, or -1 when the match is in the window or does not exist.
    qsizetype chunkOfMatch(const QString &term, Qt::CaseSensitivity sensitivity, int index, int windowMatches) const;
    // The non-overlapping occurrences of `term` in `text`.
    static int countMatches(const QString &text, const QString &term, Qt::CaseSensitivity sensitivity);

private:
    int matchesIn(qsizetype chunk, const QString &term, Qt::CaseSensitivity sensitivity) const;
    void join();

    QList<Chunk> m_chunks;
    qsizetype m_first = 0;
    qsizetype m_last = 0;
    QString m_before;
    QString m_after;
    // The match count of each chunk for the last term, so typing with the find bar open counts again
    // only in the window.
    mutable QString m_countedTerm;
    mutable Qt::CaseSensitivity m_countedSensitivity = Qt::CaseSensitive;
    mutable QList<int> m_counts;
};
