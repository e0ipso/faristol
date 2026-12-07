#include "MarkdownCodeHighlighter.h"
#include "CodeHighlighting.h"
#include <KSyntaxHighlighting/Format>
#include <QHashFunctions>
#include <QTextBlock>
#include <QTextDocument>

namespace
{
bool isCode(const QTextBlockFormat &format)
{
    return format.hasProperty(QTextFormat::BlockCodeFence) || format.hasProperty(QTextFormat::BlockCodeLanguage);
}

// Whether the block is a code line in the language at the quote level. The line after it then
// belongs to the same code block, as the Markdown writer puts them in one fence.
bool isCodeOf(const QTextBlock &block, const QString &language, int quote)
{
    if (!block.isValid())
        return false;
    const QTextBlockFormat format = block.blockFormat();
    return isCode(format) && format.stringProperty(QTextFormat::BlockCodeLanguage) == language && format.intProperty(QTextFormat::BlockQuoteLevel) == quote;
}
}

MarkdownCodeHighlighter::MarkdownCodeHighlighter(QTextDocument *document, QObject *parent)
    : QSyntaxHighlighter(parent)
{
    connect(CodeHighlighting::instance(), &CodeHighlighting::themeChanged, this, &MarkdownCodeHighlighter::updateTheme);
    setDocument(document);
}

// A block of text costs one format check. A code line continues from the state that the line before
// it ended in when both are in one code block; the first line of a block starts afresh. The block
// state is a hash of all that the next line depends on, so QSyntaxHighlighter highlights the next
// line again when it changes.
void MarkdownCodeHighlighter::highlightBlock(const QString &text)
{
    const QTextBlock block = currentBlock();
    const QTextBlockFormat format = block.blockFormat();
    if (!isCode(format)) {
        setCurrentBlockState(-1);
        return;
    }
    const QString language = format.stringProperty(QTextFormat::BlockCodeLanguage);
    const int quote = format.intProperty(QTextFormat::BlockQuoteLevel);
    KSyntaxHighlighting::State state;
    if (isCodeOf(block.previous(), language, quote))
        state = CodeHighlightingState::of(block.previous());
    selectLanguage(language);
    if (definition().isValid())
        state = highlightLine(text, state);
    CodeHighlightingState::keep(block, state);
    setCurrentBlockState(static_cast<int>(qHashMulti(0, language, quote, state)));
}

// Normal text keeps the editor's text colour.
void MarkdownCodeHighlighter::applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format)
{
    if (length > 0 && !format.isDefaultTextStyle(theme()))
        setFormat(offset, length, CodeHighlighting::charFormatFor(format, theme()));
}

// The theme loads with the first known language, so a note without code does not load the syntax
// repository.
void MarkdownCodeHighlighter::selectLanguage(const QString &language)
{
    if (language == m_language)
        return;
    m_language = language;
    CodeHighlighting *core = CodeHighlighting::instance();
    setDefinition(core->definitionFor(language));
    if (definition().isValid() && !theme().isValid())
        setTheme(core->currentTheme());
}

void MarkdownCodeHighlighter::updateTheme()
{
    if (!theme().isValid())
        return;
    setTheme(CodeHighlighting::instance()->currentTheme());
    rehighlight();
}
