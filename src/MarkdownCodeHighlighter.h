#pragma once
#include <KSyntaxHighlighting/AbstractHighlighter>
#include <QSyntaxHighlighter>

class QTextDocument;

// Colours the code blocks of the editor's document by their fence language (#33). The document holds
// the whole note, so each code line names its language in its block format. Text, unlabelled code
// and code in an unknown language stay plain.
//
// The colours are layout formats, as with any QSyntaxHighlighter. They are not in the text or its
// char formats, so they add no undo step and the Markdown writer never sees them.
//
// Edits and format changes highlight their blocks again through contentsChange. Only a theme
// change calls rehighlight(): in an open edit block it would hide that block's contentsChange.
class MarkdownCodeHighlighter : public QSyntaxHighlighter, public KSyntaxHighlighting::AbstractHighlighter
{
    Q_OBJECT
    Q_INTERFACES(KSyntaxHighlighting::AbstractHighlighter)

public:
    MarkdownCodeHighlighter(QTextDocument *document, QObject *parent);

protected:
    void highlightBlock(const QString &text) override;
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format) override;

private:
    void selectLanguage(const QString &language);
    void updateTheme();

    // The fence language of the last code line, so the lines of a block look it up once.
    QString m_language;
};
