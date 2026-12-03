#include "MarkdownWindow.h"
#include <algorithm>

void MarkdownWindow::reset(const QList<Chunk> &chunks, qsizetype first, qsizetype last)
{
    m_chunks = chunks;
    m_counts.clear();
    setRange(first, last);
}

void MarkdownWindow::clear()
{
    reset({}, 0, 0);
}

bool MarkdownWindow::isActive() const
{
    return !m_chunks.isEmpty();
}

const QList<MarkdownWindow::Chunk> &MarkdownWindow::chunks() const
{
    return m_chunks;
}

MarkdownWindow::Chunk &MarkdownWindow::chunk(qsizetype index)
{
    // The caller may change the text that the chunk shows.
    if (index < m_counts.size())
        m_counts[index] = -1;
    return m_chunks[index];
}

const MarkdownWindow::Chunk &MarkdownWindow::chunk(qsizetype index) const
{
    return m_chunks[index];
}

qsizetype MarkdownWindow::first() const
{
    return m_first;
}

qsizetype MarkdownWindow::last() const
{
    return m_last;
}

void MarkdownWindow::setRange(qsizetype first, qsizetype last)
{
    m_first = std::clamp<qsizetype>(first, 0, m_chunks.size());
    m_last = std::clamp<qsizetype>(last, m_first, m_chunks.size());
    // The Markdown outside the window joins only when the body is written (JOPL-0226).
    m_sizeBefore = sizeOf(0, m_first);
    m_sizeAfter = sizeOf(m_last, m_chunks.size());
}

qsizetype MarkdownWindow::sizeBefore() const
{
    return m_sizeBefore;
}

qsizetype MarkdownWindow::sizeAfter() const
{
    return m_sizeAfter;
}

QString MarkdownWindow::body(const QString &window) const
{
    QString out;
    out.reserve(m_sizeBefore + window.size() + m_sizeAfter);
    for (qsizetype index = 0; index < m_first; ++index)
        out += m_chunks[index].markdown;
    out += window;
    for (qsizetype index = m_last; index < m_chunks.size(); ++index)
        out += m_chunks[index].markdown;
    return out;
}

qsizetype MarkdownWindow::chunkAt(qsizetype offset) const
{
    qsizetype start = 0;
    for (qsizetype index = 0; index < m_chunks.size(); ++index) {
        start += m_chunks[index].markdown.size();
        if (offset < start)
            return index;
    }
    return std::max<qsizetype>(0, m_chunks.size() - 1);
}

qsizetype MarkdownWindow::offsetOf(qsizetype chunk) const
{
    qsizetype offset = 0;
    for (qsizetype index = 0; index < chunk && index < m_chunks.size(); ++index)
        offset += m_chunks[index].markdown.size();
    return offset;
}

std::pair<qsizetype, qsizetype> MarkdownWindow::rangeAround(qsizetype chunk, qsizetype minimum) const
{
    if (m_chunks.isEmpty())
        return {0, 0};
    qsizetype from = std::clamp<qsizetype>(chunk, 0, m_chunks.size() - 1);
    qsizetype to = from + 1;
    qsizetype size = m_chunks[from].markdown.size();
    // Alternately add the chunk after and the chunk before, so the chunk stays in the middle.
    for (bool after = true; size < minimum && (from > 0 || to < m_chunks.size()); after = !after) {
        if (after && to < m_chunks.size())
            size += m_chunks[to++].markdown.size();
        else if (!after && from > 0)
            size += m_chunks[--from].markdown.size();
    }
    return {from, to};
}

std::pair<qsizetype, qsizetype> MarkdownWindow::rangeFor(qsizetype chunk) const
{
    const qsizetype count = m_chunks.size();
    if (m_last <= m_first || chunk < m_first - 1 || chunk > m_last)
        return rangeAround(chunk, JumpSize);
    qsizetype from = std::min(m_first, std::max<qsizetype>(chunk - 1, 0));
    qsizetype to = std::max(m_last, std::min(chunk + 2, count));
    // The chunks on the side the window moves away from go while the rest is large enough.
    if (to > m_last) {
        while (from < chunk - 1 && sizeOf(from + 1, to) >= WindowSize)
            ++from;
    } else if (from < m_first) {
        while (to > chunk + 2 && sizeOf(from, to - 1) >= WindowSize)
            --to;
    }
    return {from, to};
}

qsizetype MarkdownWindow::sizeOf(qsizetype from, qsizetype to) const
{
    qsizetype size = 0;
    for (qsizetype index = std::max<qsizetype>(from, 0); index < to && index < m_chunks.size(); ++index)
        size += m_chunks[index].markdown.size();
    return size;
}

int MarkdownWindow::countMatches(const QString &text, const QString &term, Qt::CaseSensitivity sensitivity)
{
    if (term.isEmpty())
        return 0;
    int count = 0;
    for (qsizetype index = text.indexOf(term, 0, sensitivity); index >= 0; index = text.indexOf(term, index + term.size(), sensitivity))
        ++count;
    return count;
}

int MarkdownWindow::matchesIn(qsizetype chunk, const QString &term, Qt::CaseSensitivity sensitivity) const
{
    if (m_countedTerm != term || m_countedSensitivity != sensitivity || m_counts.size() != m_chunks.size()) {
        m_countedTerm = term;
        m_countedSensitivity = sensitivity;
        m_counts = QList<int>(m_chunks.size(), -1);
    }
    int &count = m_counts[chunk];
    if (count < 0)
        count = countMatches(m_chunks[chunk].shown, term, sensitivity);
    return count;
}

std::pair<int, int> MarkdownWindow::outsideMatches(const QString &term, Qt::CaseSensitivity sensitivity) const
{
    int before = 0;
    int after = 0;
    if (term.isEmpty())
        return {0, 0};
    for (qsizetype index = 0; index < m_first; ++index)
        before += matchesIn(index, term, sensitivity);
    for (qsizetype index = m_last; index < m_chunks.size(); ++index)
        after += matchesIn(index, term, sensitivity);
    return {before, after};
}

qsizetype MarkdownWindow::chunkOfMatch(const QString &term, Qt::CaseSensitivity sensitivity, int index, int windowMatches) const
{
    if (index < 0 || term.isEmpty())
        return -1;
    for (qsizetype chunk = 0; chunk < m_first; ++chunk) {
        index -= matchesIn(chunk, term, sensitivity);
        if (index < 0)
            return chunk;
    }
    index -= windowMatches;
    if (index < 0)
        return -1;
    for (qsizetype chunk = m_last; chunk < m_chunks.size(); ++chunk) {
        index -= matchesIn(chunk, term, sensitivity);
        if (index < 0)
            return chunk;
    }
    return -1;
}

qsizetype MarkdownWindow::nearestMatch(const QString &term, Qt::CaseSensitivity sensitivity, bool after) const
{
    if (term.isEmpty())
        return -1;
    if (after) {
        for (qsizetype chunk = m_last; chunk < m_chunks.size(); ++chunk) {
            if (matchesIn(chunk, term, sensitivity) > 0)
                return chunk;
        }
    } else {
        for (qsizetype chunk = m_first - 1; chunk >= 0; --chunk) {
            if (matchesIn(chunk, term, sensitivity) > 0)
                return chunk;
        }
    }
    return -1;
}
