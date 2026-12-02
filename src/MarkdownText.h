#pragma once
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

public:
    using QObject::QObject;

    QQuickTextDocument *textDocument() const;
    void setTextDocument(QQuickTextDocument *textDocument);

    // Replaces the document's content with `markdown`. The importer takes the link color from the
    // application palette, so call it again after the palette changes.
    Q_INVOKABLE void load(const QString &markdown);

Q_SIGNALS:
    void textDocumentChanged();

private:
    QPointer<QQuickTextDocument> m_textDocument;
};
