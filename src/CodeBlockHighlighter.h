#pragma once
#include <KSyntaxHighlighting/AbstractHighlighter>
#include <QPointer>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QtQml/qqmlregistration.h>

// Colours one reader code block by its fence language. The block is a plain-text TextEdit, so
// the whole document has one language. The formats live in the text layout: copied text stays
// plain. With no known language it applies no formats.
class CodeBlockHighlighter : public QSyntaxHighlighter, public KSyntaxHighlighting::AbstractHighlighter
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(KSyntaxHighlighting::AbstractHighlighter)
    // The TextEdit's textDocument.
    Q_PROPERTY(QQuickTextDocument *document READ quickDocument WRITE setQuickDocument NOTIFY documentChanged)
    // The fence word, such as "css" or "js".
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)

public:
    explicit CodeBlockHighlighter(QObject *parent = nullptr);

    QQuickTextDocument *quickDocument() const;
    void setQuickDocument(QQuickTextDocument *document);
    QString language() const;
    void setLanguage(const QString &language);

Q_SIGNALS:
    void documentChanged();
    void languageChanged();

protected:
    void highlightBlock(const QString &text) override;
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format) override;

private:
    void updateTheme();

    QPointer<QQuickTextDocument> m_document;
    QString m_language;
};
