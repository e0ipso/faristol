#pragma once
#include <QString>
#include <QStringView>

// Raw Markdown mode shows a note body in a plain-text TextEdit, which does not give back every
// character it was given (tst_markdown_editor.qml, test_plainTextNormalisation). These functions
// map the edited plain text back onto the body, so that the lines a writer did not change save
// byte for byte.
namespace MarkdownSourceText
{
// The text that a plain-text TextEdit gives back for `text`: CRLF, CR, U+2028, U+2029, U+FDD0 and
// U+FDD1 become LF, and U+00A0 becomes a space.
QString normalise(QStringView text);

// The Markdown for `edited`, the text of a plain-text TextEdit that was given `original`, so
// normalise() of the result is `edited`. A line diff pairs the lines of `edited` with equal lines
// of normalise(original), and each paired line writes the bytes and the line break of its
// original line, also between edits far apart. A changed line takes the line break of the
// original line that it replaces, or else the line break before it. With no edit, the result is
// `original`. One edit costs one pass over both texts.
QString restoreSource(const QString &original, const QString &edited);

// The Markdown after one edit of the plain text that normalise(original) shows: from `position`,
// `removed` characters of that text became `inserted`, with LF line breaks. All other characters
// keep their bytes, so a line equal to another line elsewhere cannot take its place. A replaced
// line that the edit wrote again keeps its bytes too (restoreSource()), and a new line break takes
// the line break of the line where it goes. `inserted` may hold characters that normalise()
// changes, such as a typed U+00A0; they save as typed.
QString replaceShown(const QString &original, qsizetype position, qsizetype removed, const QString &inserted);
}
