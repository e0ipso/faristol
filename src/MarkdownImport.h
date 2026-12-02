#pragma once
#include <QTextDocument>

namespace MarkdownImport
{
// GitHub-flavoured Markdown without md4c's underline extension (MD_FLAG_UNDERLINE), so _text_ and
// __text__ are emphasis and strong emphasis, as Joplin shows them (JOPL-0158). The editor and the
// reader import note bodies with these features (JOPL-0159).
inline constexpr int md4cUnderline = 0x4000;
inline constexpr auto features = QTextDocument::MarkdownFeatures::fromInt(QTextDocument::MarkdownDialectGitHub & ~md4cUnderline);
}
