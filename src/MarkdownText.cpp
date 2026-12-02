#include "MarkdownText.h"
#include "MarkdownImport.h"
#include <QTextDocument>

QQuickTextDocument *MarkdownText::textDocument() const
{
    return m_textDocument;
}

void MarkdownText::setTextDocument(QQuickTextDocument *textDocument)
{
    if (m_textDocument == textDocument)
        return;
    m_textDocument = textDocument;
    Q_EMIT textDocumentChanged();
}

void MarkdownText::load(const QString &markdown)
{
    if (QTextDocument *document = m_textDocument ? m_textDocument->textDocument() : nullptr)
        document->setMarkdown(markdown, MarkdownImport::features);
}
