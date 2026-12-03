#include "NoteChunks.h"
#include "MarkdownSource.h"
#include <QCoreApplication>
#include <QPointer>
#include <QRegularExpression>
#include <QThreadPool>
#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
// The number of paragraphs of a part, for its estimated height: one more than its blank lines.
int paragraphsOf(const QString &text)
{
    static const QRegularExpression blankLine(u"\\n[ \\t]*\\n"_s);
    int count = 1;
    for (auto matches = blankLine.globalMatch(text); matches.hasNext(); matches.next())
        ++count;
    return count;
}

// HTML elements that have no end tag.
bool isVoidElement(const QString &name)
{
    static const QStringList names{u"area"_s,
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
                                   u"wbr"_s};
    return names.contains(name);
}

// Elements that wrap a whole document. Their content counts as top level.
bool isDocumentElement(const QString &name)
{
    return name == u"html"_s || name == u"head"_s || name == u"body"_s;
}

// The end of the tag that starts at `from` (the index after its '>'), skipping quoted attribute
// values; the text's length when the tag does not end.
qsizetype tagEnd(const QString &text, qsizetype from)
{
    QChar quote;
    for (qsizetype at = from; at < text.size(); ++at) {
        const QChar c = text.at(at);
        if (!quote.isNull()) {
            if (c == quote)
                quote = QChar();
        } else if (c == u'"' || c == u'\'') {
            quote = c;
        } else if (c == u'>') {
            return at + 1;
        }
    }
    return text.size();
}
}

NoteChunkWindow::NoteChunkWindow(NoteChunks *chunks)
    : QAbstractListModel(chunks)
    , m_chunks(chunks)
{
}

int NoteChunkWindow::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_shown.size());
}

QVariant NoteChunkWindow::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_shown.size())
        return {};
    const int part = m_shown.at(index.row());
    if (role == PartIndexRole)
        return part;
    if (role == PartTextRole)
        return m_chunks->parts().value(part);
    return {};
}

QHash<int, QByteArray> NoteChunkWindow::roleNames() const
{
    return {{PartIndexRole, "partIndex"}, {PartTextRole, "partText"}};
}

void NoteChunkWindow::show(const QList<int> &parts)
{
    if (parts == m_shown)
        return;
    // Remove the rows that go, from the last, then insert the new ones in order.
    for (qsizetype row = m_shown.size() - 1; row >= 0; --row) {
        if (std::binary_search(parts.cbegin(), parts.cend(), m_shown.at(row)))
            continue;
        beginRemoveRows({}, int(row), int(row));
        m_shown.removeAt(row);
        endRemoveRows();
    }
    for (const int part : parts) {
        const auto at = std::lower_bound(m_shown.begin(), m_shown.end(), part);
        if (at != m_shown.end() && *at == part)
            continue;
        const int row = int(at - m_shown.begin());
        beginInsertRows({}, row, row);
        m_shown.insert(row, part);
        endInsertRows();
    }
}

void NoteChunkWindow::clear()
{
    if (m_shown.isEmpty())
        return;
    beginResetModel();
    m_shown.clear();
    endResetModel();
}

const QList<int> &NoteChunkWindow::shown() const
{
    return m_shown;
}

NoteChunks::NoteChunks(QObject *parent)
    : QObject(parent)
    , m_window(new NoteChunkWindow(this))
{
}

QString NoteChunks::body() const
{
    return m_body;
}

void NoteChunks::setBody(const QString &body)
{
    if (m_body == body)
        return;
    m_body = body;
    cut();
    Q_EMIT bodyChanged();
}

int NoteChunks::markup() const
{
    return m_markup;
}

void NoteChunks::setMarkup(int markup)
{
    if (m_markup == markup)
        return;
    m_markup = markup;
    cut();
    Q_EMIT markupChanged();
}

int NoteChunks::size() const
{
    return m_size;
}

void NoteChunks::setSize(int size)
{
    size = std::max(size, 1);
    if (m_size == size)
        return;
    m_size = size;
    cut();
    Q_EMIT sizeChanged();
}

QStringList NoteChunks::parts() const
{
    return m_parts;
}

int NoteChunks::count() const
{
    return int(m_parts.size());
}

qreal NoteChunks::columnWidth() const
{
    return m_width;
}

void NoteChunks::setColumnWidth(qreal width)
{
    if (qFuzzyCompare(m_width, width))
        return;
    m_width = width;
    dropHiddenHeights();
}

qreal NoteChunks::lineHeight() const
{
    return m_lineHeight;
}

void NoteChunks::setLineHeight(qreal lineHeight)
{
    if (qFuzzyCompare(m_lineHeight, lineHeight))
        return;
    m_lineHeight = lineHeight;
    dropHiddenHeights();
}

qreal NoteChunks::characterWidth() const
{
    return m_characterWidth;
}

void NoteChunks::setCharacterWidth(qreal characterWidth)
{
    characterWidth = std::max<qreal>(characterWidth, 1);
    if (qFuzzyCompare(m_characterWidth, characterWidth))
        return;
    m_characterWidth = characterWidth;
    dropHiddenHeights();
}

qreal NoteChunks::paragraphSpacing() const
{
    return m_paragraphSpacing;
}

void NoteChunks::setParagraphSpacing(qreal paragraphSpacing)
{
    if (qFuzzyCompare(m_paragraphSpacing, paragraphSpacing))
        return;
    m_paragraphSpacing = paragraphSpacing;
    dropHiddenHeights();
}

qreal NoteChunks::spacing() const
{
    return m_spacing;
}

void NoteChunks::setSpacing(qreal spacing)
{
    if (qFuzzyCompare(m_spacing, spacing))
        return;
    m_spacing = spacing;
    place(0);
    Q_EMIT metricsChanged();
    Q_EMIT layoutChanged();
}

qreal NoteChunks::contentHeight() const
{
    return m_offsets.last();
}

QAbstractListModel *NoteChunks::window() const
{
    return m_window;
}

qreal NoteChunks::partY(int index) const
{
    return index >= 0 && index < m_info.size() ? m_offsets.at(index) : 0;
}

qreal NoteChunks::partHeight(int index) const
{
    if (index < 0 || index >= m_info.size())
        return 0;
    const Part &part = m_info.at(index);
    return part.measured >= 0 ? part.measured : estimate(part);
}

bool NoteChunks::partMeasured(int index) const
{
    return index >= 0 && index < m_info.size() && m_info.at(index).measured >= 0;
}

int NoteChunks::partAt(qreal y) const
{
    if (m_info.isEmpty())
        return -1;
    // The offsets are in order: find the last part that starts at or above y.
    const auto after = std::upper_bound(m_offsets.cbegin(), m_offsets.cbegin() + m_info.size(), y);
    return std::max(0, int(after - m_offsets.cbegin()) - 1);
}

void NoteChunks::setPartHeight(int index, qreal height)
{
    if (index < 0 || index >= m_info.size() || height < 0)
        return;
    const qreal before = partHeight(index);
    m_info[index].measured = height;
    if (qFuzzyCompare(before + 1, height + 1))
        return;
    place(index);
    Q_EMIT layoutChanged();
}

void NoteChunks::showParts(int first, int last, int held)
{
    QList<int> shown;
    if (!m_info.isEmpty() && first <= last) {
        first = std::clamp(first, 0, int(m_info.size()) - 1);
        last = std::clamp(last, first, int(m_info.size()) - 1);
        for (int index = first; index <= last; ++index)
            shown.append(index);
        if (held >= 0 && held < m_info.size() && (held < first || held > last)) {
            shown.append(held);
            std::sort(shown.begin(), shown.end());
        }
    }
    m_window->show(shown);
}

qreal NoteChunks::estimate(const Part &part) const
{
    const qreal lines = std::ceil(part.length * m_characterWidth / std::max(m_characterWidth, m_width));
    return lines * m_lineHeight + part.paragraphs * (m_lineHeight + m_paragraphSpacing);
}

// Sets the offsets of the parts from `from` on.
void NoteChunks::place(int from)
{
    m_offsets.resize(m_info.size() + 1);
    if (m_info.isEmpty()) {
        m_offsets[0] = 0;
        return;
    }
    from = std::clamp(from, 0, int(m_info.size()) - 1);
    if (from == 0)
        m_offsets[0] = 0;
    for (qsizetype index = from; index < m_info.size(); ++index)
        m_offsets[index + 1] = m_offsets[index] + partHeight(int(index)) + (index + 1 < m_info.size() ? m_spacing : 0);
}

// The parts that are not shown were laid out at other measures; they take estimates again. The
// shown parts report their new heights when they lay out again.
void NoteChunks::dropHiddenHeights()
{
    const QList<int> &shown = m_window->shown();
    for (qsizetype index = 0; index < m_info.size(); ++index) {
        if (!std::binary_search(shown.cbegin(), shown.cend(), int(index)))
            m_info[index].measured = -1;
    }
    place(0);
    Q_EMIT metricsChanged();
    Q_EMIT layoutChanged();
}

void NoteChunks::setParts(const QStringList &parts)
{
    m_window->clear();
    m_parts = parts;
    m_info.clear();
    m_info.reserve(parts.size());
    for (const QString &text : parts)
        m_info.append({text.size(), paragraphsOf(text), -1});
    place(0);
    Q_EMIT partsChanged();
    Q_EMIT layoutChanged();
}

void NoteChunks::cut()
{
    const int generation = ++m_generation;
    if (!m_parts.isEmpty())
        setParts({});
    if (m_body.isEmpty())
        return;
    const QPointer<NoteChunks> self(this);
    const QString body = m_body;
    const qsizetype size = m_size;
    const bool html = m_markup == 2;
    QThreadPool::globalInstance()->start([self, body, size, html, generation]() {
        QStringList parts = html ? htmlChunks(body, size) : MarkdownSource::chunks(body, size);
        if (html) {
            const QString styles = parts.size() > 1 ? htmlStyleSheets(body) : QString();
            for (qsizetype index = 1; !styles.isEmpty() && index < parts.size(); ++index)
                parts[index].prepend(styles);
        } else {
            const QString definitions = parts.size() > 1 ? MarkdownSource::referenceDefinitions(body) : QString();
            if (!definitions.isEmpty()) {
                for (QString &part : parts)
                    part += u"\n\n"_s + definitions;
            }
        }
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, parts, generation]() {
                if (!self || self->m_generation != generation)
                    return;
                self->setParts(parts);
            },
            Qt::QueuedConnection);
    });
}

QStringList NoteChunks::htmlChunks(const QString &body, qsizetype size)
{
    static const QRegularExpression tagName(u"\\G</?([A-Za-z][A-Za-z0-9-]*)"_s);
    QStringList out;
    qsizetype start = 0;
    int depth = 0;
    qsizetype at = 0;
    while (at < body.size()) {
        const qsizetype open = body.indexOf(u'<', at);
        if (open < 0)
            break;
        const QStringView rest = QStringView(body).sliced(open);
        if (rest.startsWith(u"<!--")) {
            const qsizetype close = body.indexOf(u"-->"_s, open + 4);
            at = close < 0 ? body.size() : close + 3;
            continue;
        }
        if (rest.startsWith(u"<!") || rest.startsWith(u"<?")) {
            at = tagEnd(body, open + 2);
            continue;
        }
        const auto match = tagName.match(body, open);
        if (!match.hasMatch()) {
            at = open + 1;
            continue;
        }
        const QString name = match.captured(1).toLower();
        const bool closing = body.at(open + 1) == u'/';
        qsizetype end = tagEnd(body, match.capturedEnd());
        const bool selfClosing = end >= 2 && body.at(end - 2) == u'/';
        if (!closing && (name == u"script"_s || name == u"style"_s || name == u"textarea"_s)) {
            // Raw text runs to the end tag.
            const qsizetype close = body.indexOf(u"</"_s + name, end, Qt::CaseInsensitive);
            end = close < 0 ? body.size() : tagEnd(body, close + 2);
        } else if (!isDocumentElement(name) && !isVoidElement(name) && !selfClosing) {
            depth = closing ? std::max(0, depth - 1) : depth + 1;
        }
        at = end;
        // Cut after an element that ends at the top level.
        if (depth == 0 && !isDocumentElement(name) && at - start >= size && at < body.size()) {
            out.append(body.sliced(start, at - start));
            start = at;
        }
    }
    if (start < body.size() || out.isEmpty())
        out.append(body.sliced(start));
    return out;
}

QString NoteChunks::htmlStyleSheets(const QString &body)
{
    static const QRegularExpression style(u"<style\\b[^>]*>[\\s\\S]*?</style\\s*>"_s, QRegularExpression::CaseInsensitiveOption);
    QString found;
    for (auto matches = style.globalMatch(body); matches.hasNext();)
        found += matches.next().captured();
    return found;
}
