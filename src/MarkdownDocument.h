#pragma once
#include "MarkdownSource.h"
#include "MarkdownStyle.h"
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QtQml/qqmlregistration.h>

class QTextCursor;
class QTextDocument;

// Shows a Markdown note body as formatted text in an editor's document and writes the edited
// document back as Markdown. A source block that the writer did not change saves byte for byte,
// so an untouched note keeps its body exactly (JOPL-0035).
class MarkdownDocument : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // The TextEdit's textDocument.
    Q_PROPERTY(QQuickTextDocument *textDocument READ textDocument WRITE setTextDocument NOTIFY textDocumentChanged)
    // The note body. Setting it loads the editor; editing the document updates it.
    Q_PROPERTY(QString markdown READ markdown WRITE setMarkdown NOTIFY markdownChanged)
    // The note style, applied after loading and after each edit (JOPL-0165). It changes formats
    // only, never the Markdown.
    Q_PROPERTY(MarkdownStyle *style READ style WRITE setStyle NOTIFY styleChanged)
    // The code blocks, in order, for the decorations drawn behind them: {start, end, language,
    // quoteLevel}, where start and end are the first and the last position of the code.
    Q_PROPERTY(QVariantList codeBlocks READ codeBlocks NOTIFY codeBlocksChanged)

public:
    explicit MarkdownDocument(QObject *parent = nullptr);

    QQuickTextDocument *textDocument() const;
    void setTextDocument(QQuickTextDocument *textDocument);
    QString markdown() const;
    void setMarkdown(const QString &markdown);
    MarkdownStyle *style() const;
    void setStyle(MarkdownStyle *style);
    QVariantList codeBlocks() const;

    // The formatting of the character at a text position, as the editor shows it: bold, italic,
    // strikethrough, underline, code and source (bool), link (the target or ""), heading and quote (levels),
    // list ("bullet", "ordered" or ""), codeBlock and table (bool).
    Q_INVOKABLE QVariantMap formatAt(int position) const;

Q_SIGNALS:
    void textDocumentChanged();
    void markdownChanged();
    void styleChanged();
    void codeBlocksChanged();

private:
    QTextDocument *document() const;
    void load();
    bool build(const MarkdownSource::Split &split);
    void insertRaw(QTextCursor &cursor, const QString &text, int segment);
    bool insertRich(QTextCursor &cursor, const MarkdownSource::Segment &segment, const QString &definitions);
    QString serialize() const;
    void update();
    void endBlockFormatAfterBreak(int position, int added);
    void restyle(bool joinPrevious);
    void scheduleRestyle();
    void updateCodeBlocks();

    QPointer<QQuickTextDocument> m_textDocument;
    QPointer<MarkdownStyle> m_style;
    QVariantList m_codeBlocks;
    bool m_restylePending = false;
    bool m_styling = false;
    QString m_markdown;
    MarkdownSource::Split m_split;
    // The writer's Markdown for each segment as loaded; a segment that still writes it is unchanged.
    QStringList m_written;
    bool m_loading = false;
};
