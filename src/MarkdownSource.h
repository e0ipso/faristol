#pragma once
#include <QList>
#include <QString>
#include <QStringList>

// Splits a Markdown note body into the blocks the editor loads one by one, so that the blocks a
// writer did not touch can be saved back byte for byte.
namespace MarkdownSource
{
struct Segment {
    // Rich segments load as formatted text, and Code segments as a fenced code block. Raw
    // segments (HTML, math, reference or footnote definitions and lone thematic breaks) show and
    // save as their source.
    enum Kind {
        Rich,
        Code,
        Raw
    };
    Kind kind = Rich;
    // The exact source, without the line break that ends it.
    QString text;
    // The exact text between this segment and the next one, or the end of the body.
    QString separator;
};

struct Split {
    // Blank lines before the first segment.
    QString prefix;
    QList<Segment> segments;
};

// prefix + every segment's text and separator is the body, byte for byte.
Split split(const QString &body);

// The link reference definitions in the body, so that a segment loaded alone still resolves them.
QString referenceDefinitions(const QString &body);

// The body in consecutive parts of about `size` characters or more, for a reader that lays out a long
// note part by part (JOPL-0212). Joined, the parts are the body. A part ends only between segments
// where Markdown reads the same in two documents: not inside a list, a block quote, a table, an
// indented block or an HTML block that runs across blank lines. With includeReferences, each
// part of a multi-part note also gets the note's link reference definitions.
QStringList chunks(const QString &body, qsizetype size, bool includeReferences = false);

// Keeps unmatched HTML-like text visible when importing a Markdown section for display.
QString escapeUnmatchedHtml(const QString &text);

// Source spans in a rich segment that load as source text: images (a video shows as its
// Markdown image syntax), inline HTML, footnote references and inline math. Each span becomes
// one Private Use Area character; spans holds the replaced source in order. Returns false when
// the text cannot be protected, for example when it already uses those characters.
bool protect(const QString &text, QString *protectedText, QStringList *spans);

// The first character that protect() uses for a span.
inline constexpr char16_t firstPlaceholder = 0xE100;
inline constexpr int placeholderCount = 0xEFFF - 0xE100 + 1;
}
