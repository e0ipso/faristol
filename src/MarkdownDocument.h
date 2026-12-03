#pragma once
#include "MarkdownSource.h"
#include "MarkdownStyle.h"
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextCursor>
#include <QUrl>
#include <QtQml/qqmlregistration.h>
#include <functional>
#include <memory>

class QTextDocument;

// The saved text of the first run of each segment of a loaded body, so a save writes again only
// the segments that edits touched (JOPL-0212): the segment's source while the writer still writes
// what it wrote when loaded, else what it writes. An entry is used while it is clean (no edit
// marked it), its run has the same number of items and none of its blocks has a newer revision.
struct MarkdownWriteCache {
    struct Entry {
        bool clean = false;
        qsizetype items = 0;
        int revision = 0;
        QString text;
    };
    QList<Entry> entries;
};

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
    // The Joplin resources that images of the loaded body link, ![alt](:/id), while those images
    // still show as their source (JOPL-0185). See showResourceImage().
    Q_PROPERTY(QStringList resourceImageIds READ resourceImageIds NOTIFY resourceImageIdsChanged)
    // A long body is still loading into the document, in runs of blocks between frames (JOPL-0212).
    // The document takes no edits or commands until it ends; markdown is the body meanwhile.
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)

public:
    explicit MarkdownDocument(QObject *parent = nullptr);
    ~MarkdownDocument() override;

    // Bodies of at least this many characters load on a worker thread and then in runs; shorter
    // ones load at once (JOPL-0212).
    static constexpr qsizetype StagedLoadSize = 256 * 1024;

    QQuickTextDocument *textDocument() const;
    void setTextDocument(QQuickTextDocument *textDocument);
    QString markdown() const;
    void setMarkdown(const QString &markdown);
    MarkdownStyle *style() const;
    void setStyle(MarkdownStyle *style);
    QVariantList codeBlocks() const;
    QStringList resourceImageIds() const;
    bool loading() const;

    // The formatting of the character at a text position, as the editor shows it: bold, italic,
    // strikethrough, underline, code and source (bool), link (the target or ""), heading and quote (levels),
    // list ("bullet", "ordered" or ""), task (bool), codeBlock and table (bool).
    Q_INVOKABLE QVariantMap formatAt(int position) const;
    // The formatting that the text from start to end has throughout, with the keys of formatAt(). A
    // flag is set when all of the text has it; link, heading and list have a value when all of the
    // text shares it. source and table are set when any of the text is source or in a table. With no
    // selection, it is formatAt(start).
    Q_INVOKABLE QVariantMap formatOf(int start, int end) const;

    // Formatting commands (JOPL-0046). Each one applies to the text from start to end, as one undo
    // step. With no selection, an inline command applies to the word at the caret, or inserts the
    // placeholder text with the format where there is no word, and a block command applies to the
    // block at the caret. Each returns the selection to show afterwards, {start, end}, or an empty
    // map when it changed nothing.
    // Turns "bold", "italic" or "code" on for the text, or off when all of it has the format.
    Q_INVOKABLE QVariantMap toggleInline(const QString &format, int start, int end, const QString &placeholder);
    // Links the text to href, or removes the link when href is empty. With no selection, a link at the
    // caret is changed as a whole, and where there is no word the link inserts its target as text.
    Q_INVOKABLE QVariantMap setLink(int start, int end, const QString &href);
    // Inserts the label linked to href at the position, as one undo step, such as a link to a note
    // dropped on the editor (JOPL-0189). Text typed right after it is plain, as after setLink().
    // Returns the inserted label, {start, end}, or an empty map when the position takes no link.
    Q_INVOKABLE QVariantMap insertLink(int position, const QString &label, const QString &href);
    // Turns Markdown link syntax typed in front of the position, [label](destination), into the label
    // linked to the destination, as one undo step that one Undo reverses (JOPL-0187). The destination
    // is a web URL or a Joplin internal link, :/<id>. Image syntax, code and source text stay as
    // typed. Returns the caret position after the label, {start, end}, or an empty map when it
    // changed nothing.
    Q_INVOKABLE QVariantMap linkTypedSyntax(int position);
    // Inserts text typed at the end of a new link (see linkTypedSyntax(), setLink() and insertLink()) as
    // plain text that is not part of the link. The text typed next joins its undo step, so one Undo
    // removes all the typing and the next removes the link (JOPL-0199). Returns false and changes
    // nothing when the position is not the end of a new link or the text has a control character.
    Q_INVOKABLE bool typeAfterLink(int position, const QString &text);
    // Makes the blocks headings of the level (1 to 6), or paragraphs for level 0. Headings that already
    // have the level become paragraphs.
    Q_INVOKABLE QVariantMap setHeading(int start, int end, int level);
    // Makes the blocks a "bullet", "ordered" or "task" list, or paragraphs when all of them already are.
    Q_INVOKABLE QVariantMap toggleList(const QString &kind, int start, int end);
    // Makes the blocks one fenced code block, or paragraphs when all of them already are code.
    Q_INVOKABLE QVariantMap toggleCodeBlock(int start, int end);

    // Attachments dropped on the editor (JOPL-0133). A drop reserves its text position before the
    // library stores the file; the position follows later edits until the reservation ends.
    // Returns the reservation, which is 0 without a document.
    Q_INVOKABLE int reserveInsertion(int position);
    // Ends a reservation without inserting anything.
    Q_INVOKABLE void releaseInsertion(int reservation);
    // Inserts a link to the stored resource {id, title, mime} at the reserved position, as one
    // undo step, and ends the reservation. An image shows as an image, as wide as it is but at most
    // as wide as the text column, and saves as ![title](:/id); `image` is the dropped file, read for
    // the picture only. A video shows and saves as that image syntax, written as source. Any other
    // file is a link, [title](:/id). Each one is a paragraph of its own, splitting the paragraph at
    // the position, so the reader shows it as an image, a player or an attachment card (JOPL-0191).
    // Returns the caret position after the insertion, {start, end}, or an empty map when the
    // reservation has ended.
    Q_INVOKABLE QVariantMap insertResource(int reservation, const QVariantMap &resource, const QUrl &image);
    // Shows the loaded images of the resource `id` that still show as source as the picture at
    // `source`, a data: URL or a local file URL, as wide as it is but at most as wide as the text
    // column (JOPL-0185, JOPL-0192). The Markdown does not change: a segment that was unchanged still
    // saves byte for byte. Returns false, and changes nothing, when no such image is loaded or the
    // picture cannot be read.
    Q_INVOKABLE bool showResourceImage(const QString &id, const QUrl &source);

Q_SIGNALS:
    void textDocumentChanged();
    void markdownChanged();
    void styleChanged();
    void codeBlocksChanged();
    void resourceImageIdsChanged();
    void loadingChanged();

private:
    struct StagedLoad;

    QTextDocument *document() const;
    QTextDocument *editableDocument() const;
    void load();
    void startStagedLoad();
    void transferStaged(int generation);
    void setStagedLoading(bool loading);
    void resetWriteCache();
    void markChanged(int position, int added);
    QString serialize() const;
    QStringList writeSegments() const;
    void updateResourceImageIds();
    void update();
    void scheduleUpdate();
    void endBlockFormatAfterBreak(int position, int added);
    void endTypedLink(int position, int removed, int added);
    void markLinkEnd(int position);
    void restyle(bool joinPrevious);
    void restyleRange(bool joinPrevious, int start, int end);
    void scheduleRestyle(int position, int added);
    void updateCodeBlocks();
    QList<QTextBlock> blocksIn(int start, int end) const;
    QList<QTextBlock> editableBlocks(int start, int end) const;
    std::pair<int, int> wordAt(int position) const;
    std::pair<int, int> linkAt(int position) const;
    QVariantMap formatInline(const QString &name, bool on, int from, int to, const QString &href);
    QVariantMap insertFormatted(int position, const QString &text, const QString &name, const QString &href);
    QTextCursor blockInsertionPoint(QTextCursor cursor) const;
    QVariantMap applyBlocks(int start, int end, const std::function<void(QTextCursor &, const QList<QTextBlock> &)> &change);

    QPointer<QQuickTextDocument> m_textDocument;
    QPointer<MarkdownStyle> m_style;
    QVariantList m_codeBlocks;
    QStringList m_resourceImageIds;
    bool m_restylePending = false;
    bool m_updatePending = false;
    bool m_styling = false;
    QString m_markdown;
    MarkdownSource::Split m_split;
    // The writer's Markdown for each segment as loaded; a segment that still writes it is unchanged.
    QStringList m_written;
    bool m_loading = false;
    // See loading(): the staged body, the position of its next block to copy, and the run length.
    bool m_stagedLoading = false;
    std::shared_ptr<StagedLoad> m_staged;
    int m_stagedPosition = 0;
    int m_chunkBlocks = 64;
    // Each load() has its own number, so the work of a replaced load ends.
    int m_loadGeneration = 0;
    mutable MarkdownWriteCache m_cache;
    // The text that edits changed since the last restyle; see scheduleRestyle().
    QTextCursor m_restyleStart;
    QTextCursor m_restyleEnd;
    // A formatting command is changing the document, so the rules for new empty blocks do not apply.
    bool m_commanding = false;
    // Reserved insertion positions by reservation; a cursor moves with the edits around it.
    QHash<int, QTextCursor> m_insertions;
    // The end of a link that linkTypedSyntax() or setLink() made, while typing continues there; null otherwise.
    QTextCursor m_typedLinkEnd;
    int m_lastInsertion = 0;
};
