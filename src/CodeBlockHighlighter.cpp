#include "CodeBlockHighlighter.h"
#include "CodeHighlighting.h"
#include <KSyntaxHighlighting/Format>
#include <QTextBlock>

CodeBlockHighlighter::CodeBlockHighlighter(QObject *parent)
    : QSyntaxHighlighter(parent)
{
    CodeHighlighting *core = CodeHighlighting::instance();
    setTheme(core->currentTheme());
    connect(core, &CodeHighlighting::themeChanged, this, &CodeBlockHighlighter::updateTheme);
}

QQuickTextDocument *CodeBlockHighlighter::quickDocument() const
{
    return m_document;
}

void CodeBlockHighlighter::setQuickDocument(QQuickTextDocument *document)
{
    if (document == m_document)
        return;
    m_document = document;
    setDocument(document ? document->textDocument() : nullptr);
    Q_EMIT documentChanged();
}

QString CodeBlockHighlighter::language() const
{
    return m_language;
}

void CodeBlockHighlighter::setLanguage(const QString &language)
{
    if (language == m_language)
        return;
    m_language = language;
    setDefinition(CodeHighlighting::instance()->definitionFor(language));
    rehighlight();
    Q_EMIT languageChanged();
}

// Each line continues from the state the previous line ended in. The block state is a hash of
// that state, so QSyntaxHighlighter highlights the next lines again when it changes.
void CodeBlockHighlighter::highlightBlock(const QString &text)
{
    if (!definition().isValid())
        return;
    KSyntaxHighlighting::State state;
    if (const auto *previous = dynamic_cast<CodeHighlightingState *>(currentBlock().previous().userData()))
        state = previous->state;
    state = highlightLine(text, state);
    if (auto *current = dynamic_cast<CodeHighlightingState *>(currentBlockUserData()))
        current->state = state;
    else
        setCurrentBlockUserData(new CodeHighlightingState(state));
    setCurrentBlockState(static_cast<int>(qHash(state)));
}

// Normal text keeps the reader's text colour.
void CodeBlockHighlighter::applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format)
{
    if (length > 0 && !format.isDefaultTextStyle(theme()))
        setFormat(offset, length, CodeHighlighting::charFormatFor(format, theme()));
}

void CodeBlockHighlighter::updateTheme()
{
    setTheme(CodeHighlighting::instance()->currentTheme());
    rehighlight();
}
