#pragma once
#include <QList>
#include <QString>
#include <QTextBlock>
#include <QTextFormat>

class QTextFrame;

// Writes formatted editor text as Markdown that the reader renders the same way.
namespace MarkdownWriter
{
// The source segment a block or table was loaded from (int). New text inherits it.
inline constexpr int SegmentProperty = QTextFormat::UserProperty + 1;
// A block that shows and saves its source text, such as an HTML block (bool).
inline constexpr int RawBlockProperty = QTextFormat::UserProperty + 2;
// Text that shows and saves as source, such as image syntax or inline HTML (bool).
inline constexpr int RawTextProperty = QTextFormat::UserProperty + 3;

// One top-level part of a document: a block, or a frame such as a table.
struct Item {
    QTextBlock block;
    QTextFrame *frame = nullptr;
};

// The top-level parts of the document's root frame, in order.
QList<Item> items(const QTextDocument &document);

// The segment an item belongs to, or -1 for text that no segment loaded.
int segment(const Item &item);

// The Markdown for consecutive items, without a final line break.
QString write(const QList<Item> &items);
}
