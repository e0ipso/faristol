#pragma once
#include "MarkdownStyle.h"
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QtQml/qqmlregistration.h>

// Shows Markdown in a read-only TextEdit with the editor's import features (JOPL-0159), so the
// reader draws _text_ in italic and __text__ in bold instead of underlined. TextEdit.MarkdownText
// would use Qt's GitHub dialect, which reads underscores as underline.
class MarkdownText : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // The TextEdit's textDocument. Keep the TextEdit's textFormat at TextEdit.MarkdownText, so its
    // getFormattedText() still writes Markdown.
    Q_PROPERTY(QQuickTextDocument *textDocument READ textDocument WRITE setTextDocument NOTIFY textDocumentChanged)
    // The note style that load() applies, and applies again when the style changes (JOPL-0165).
    Q_PROPERTY(MarkdownStyle *style READ style WRITE setStyle NOTIFY styleChanged)

public:
    using QObject::QObject;

    QQuickTextDocument *textDocument() const;
    void setTextDocument(QQuickTextDocument *textDocument);
    MarkdownStyle *style() const;
    void setStyle(MarkdownStyle *style);

    // Replaces the document's content with `markdown` and applies the style.
    Q_INVOKABLE void load(const QString &markdown);
    // Scales each image in the document down to at most `maxWidth`, keeping its aspect ratio, and
    // gives an image that was scaled down earlier its own size again when it fits. Works for any
    // content of the document, Markdown or HTML (JOPL-0160, JOPL-0161).
    Q_INVOKABLE void fitImages(qreal maxWidth);
    // The links of the document's text in document order, {start, end, href}: each run of text that
    // links one target, read from the text's formats in one pass (JOPL-0212). A link that wraps stays
    // whole, with the spaces where it wraps (JOPL-0146). Works for Markdown and HTML.
    Q_INVOKABLE QVariantList links() const;

Q_SIGNALS:
    void textDocumentChanged();
    void styleChanged();

private:
    void restyle();

    QPointer<QQuickTextDocument> m_textDocument;
    QPointer<MarkdownStyle> m_style;
};
