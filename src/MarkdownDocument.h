#pragma once
#include "MarkdownSource.h"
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

public:
    explicit MarkdownDocument(QObject *parent = nullptr);

    QQuickTextDocument *textDocument() const;
    void setTextDocument(QQuickTextDocument *textDocument);
    QString markdown() const;
    void setMarkdown(const QString &markdown);

    // The formatting of the character at a text position, as the editor shows it: bold, italic,
    // strikethrough, underline, code and source (bool), link (the target or ""), heading and quote (levels),
    // list ("bullet", "ordered" or ""), codeBlock and table (bool).
    Q_INVOKABLE QVariantMap formatAt(int position) const;

Q_SIGNALS:
    void textDocumentChanged();
    void markdownChanged();

private:
    QTextDocument *document() const;
    void load();
    bool build(const MarkdownSource::Split &split);
    void insertRaw(QTextCursor &cursor, const QString &text, int segment);
    bool insertRich(QTextCursor &cursor, const MarkdownSource::Segment &segment, const QString &definitions);
    QString serialize() const;
    void update();
    void endBlockFormatAfterBreak(int position, int added);

    QPointer<QQuickTextDocument> m_textDocument;
    QString m_markdown;
    MarkdownSource::Split m_split;
    // The writer's Markdown for each segment as loaded; a segment that still writes it is unchanged.
    QStringList m_written;
    bool m_loading = false;
};
