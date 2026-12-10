#pragma once
#include "MarkdownSource.h"
#include "MarkdownStyle.h"
#include "MarkdownWindow.h"
#include <QHash>
#include <QJSValue>
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextCursor>
#include <QUrl>
#include <QtQml/qqmlregistration.h>
#include <functional>
#include <memory>

class MarkdownCodeHighlighter;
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
    Q_PROPERTY(QString savedMarkdown READ savedMarkdown WRITE setSavedMarkdown NOTIFY savedMarkdownChanged)
    Q_PROPERTY(bool differsFromSaved READ differsFromSaved NOTIFY differsFromSavedChanged)
    Q_PROPERTY(QJSValue prepareKeyPress READ prepareKeyPress WRITE setPrepareKeyPress)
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
    // A long body is edited in a window (JOPL-0216): the document holds the chunks of the body near the
    // view, and the Markdown before and after them stays as it is. Positions are in the window.
    Q_PROPERTY(bool windowed READ windowed NOTIFY windowChanged)
    // The characters of Markdown before and after the window, 0 without one.
    Q_PROPERTY(int charactersBefore READ charactersBefore NOTIFY windowChanged)
    Q_PROPERTY(int charactersAfter READ charactersAfter NOTIFY windowChanged)
    // The plain-text TextEdit's textDocument of raw Markdown mode (issue #44).
    Q_PROPERTY(QQuickTextDocument *sourceDocument READ sourceDocument WRITE setSourceDocument NOTIFY sourceDocumentChanged)
    // Raw Markdown mode: sourceDocument shows the body as plain text, and its edits set markdown
    // without a load. The formatted document loads again when the mode ends, only if the body
    // changed. Lines that the writer did not change keep their bytes (MarkdownSourceText).
    Q_PROPERTY(bool sourceMode READ sourceMode WRITE setSourceMode NOTIFY sourceModeChanged)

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
    QString savedMarkdown() const;
    void setSavedMarkdown(const QString &markdown);
    bool differsFromSaved() const;
    QJSValue prepareKeyPress() const;
    void setPrepareKeyPress(const QJSValue &handler);
    MarkdownStyle *style() const;
    void setStyle(MarkdownStyle *style);
    QVariantList codeBlocks() const;
    QStringList resourceImageIds() const;
    bool loading() const;
    bool windowed() const;
    int charactersBefore() const;
    int charactersAfter() const;
    QQuickTextDocument *sourceDocument() const;
    void setSourceDocument(QQuickTextDocument *sourceDocument);
    bool sourceMode() const;
    void setSourceMode(bool on);

    // Moves the window of a long body so that the chunk with the body's Markdown offset is in its
    // middle (JOPL-0216). Chunks that leave the window keep the Markdown they write; chunks that come in
    // load from theirs, so the body does not change. When the document has edits to undo, the move is
    // part of the undo history and Undo moves the window back. Returns {anchor, target, caret}: where
    // the positions `anchor` and `caret` are now, or -1 when their text left the window, and where the
    // chunk with the offset starts. Returns an empty map when the window did not move. A caret whose
    // text left the window waits outside it; see restoreCaret().
    Q_INVOKABLE QVariantMap moveWindow(int offset, int anchor, int caret = -1);
    // Moves the window back to the caret that the last window move left outside it, as an editor
    // shows the caret when a key is pressed after scrolling away from it. Returns the caret's position,
    // or -1 when there is none.
    Q_INVOKABLE int restoreCaret();
    // Forgets the caret outside the window, after the editor placed a new one.
    Q_INVOKABLE void forgetCaret();
    // The matches of the term in the text that the body shows before and after the window, {before,
    // after}, counted as the find bar counts them in the window. The chunks of the nearest matches
    // outside the window load ahead of a find step to them (JOPL-0226).
    Q_INVOKABLE QVariantMap outsideMatches(const QString &term, bool caseSensitive);
    // Moves the window to the match `index` of all the body's matches of the term when the match is
    // outside it; `windowMatches` is the number of matches in the window. Returns whether it moved.
    Q_INVOKABLE bool showMatch(const QString &term, bool caseSensitive, int index, int windowMatches);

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
    // Inserts a GFM table with a header row, `rows` body rows and `columns` columns, all empty, as
    // one undo step. It goes after the block at the position, or after the table, code block or
    // source text that holds it, out of any list, and the caret goes to its first cell. Returns
    // {start, end} of the caret, or an empty map when it inserted nothing.
    Q_INVOKABLE QVariantMap insertTable(int position, int rows, int columns);
    // Changes the table that holds the text from start to end, as one undo step, or moves the caret
    // in it. The rows and columns are the ones that the text touches. Actions:
    // "rowAbove", "rowBelow", "columnBefore", "columnAfter" add an empty row or column; a row never
    // goes above the header row.
    // "removeRows", "removeColumns" remove the rows or columns, and the table with the last of them.
    // "removeTable" removes the table.
    // "alignLeft", "alignCenter", "alignRight", "alignDefault" align the columns (:--, :-:, --:, ---).
    // "nextCell", "previousCell" select the next or previous cell's text; "nextCell" in the last cell
    // adds a row first. "cellBelow" puts the caret at the end of the cell below, after adding a row
    // in the last row.
    // Returns the selection to show afterwards, {start, end}, or an empty map when it changed nothing.
    Q_INVOKABLE QVariantMap editTable(const QString &action, int start, int end);
    // The table cells that the text from start to end touches: {rows, columns, firstRow, lastRow,
    // firstColumn, lastColumn, alignment}, where alignment is "left", "center", "right" or "" when
    // the columns share it and "mixed" when they do not. An empty map when start is not in a table.
    Q_INVOKABLE QVariantMap tableAt(int start, int end) const;

    // Attachments dropped on the editor (JOPL-0133). A drop reserves its text position before the
    // library stores the file; the position follows later edits until the reservation ends.
    // In source mode the position is in sourceDocument, and the link goes in as its Markdown.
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
    void savedMarkdownChanged();
    void differsFromSavedChanged();
    void styleChanged();
    void codeBlocksChanged();
    void resourceImageIdsChanged();
    void loadingChanged();
    void sourceDocumentChanged();
    void sourceModeChanged();
    void windowChanged();
    // Undo or redo moved the window back or forward (JOPL-0216), or passed a step that a window move
    // left for Redo (JOPL-0228). That changed no text, so the editor undoes (`undone`) or redoes the
    // next step as part of the same command.
    void windowRestored(bool undone);
    // Redo applied a step that a window move kept (JOPL-0228); the caret goes to where it ends.
    void redoneAt(int position);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct StagedLoad;
    struct WindowMove;
    class WindowUndo;
    struct RedoStep;
    class WindowRedo;
    struct WindowCut;
    struct Prefetched;

    WindowCut cutWindow() const;
    int chunkOfSegment(int segment) const;
    int chunkPosition(qsizetype chunk) const;
    int chunkStart(qsizetype chunk) const;
    void linkWindowSegments();
    QVariantMap moveWindowTo(qsizetype wanted, qsizetype offset, int anchor, int caret);
    std::shared_ptr<QTextDocument> enterChunk(qsizetype index, QList<std::pair<int, int>> *fresh);
    void prefetchChunks();
    void replayWindowMove(const WindowMove &move, bool forward);
    std::shared_ptr<const QList<RedoStep>> keepRedo(QTextDocument *target);
    bool anchorRedoStep(QTextDocument *target, RedoStep *step) const;
    void placeRedo(QTextDocument *target, std::shared_ptr<const QList<RedoStep>> steps, qsizetype index);
    void redoKeptStep(std::shared_ptr<const QList<RedoStep>> steps, qsizetype index, bool bottom);
    bool applyRedoStep(QTextDocument *target, const RedoStep &step);
    void passKeptRedo(bool undone);
    QString serializeWindow(const QList<std::pair<int, int>> *fresh, QList<MarkdownWindow::PartStart> *starts = nullptr) const;

    QTextDocument *document() const;
    QTextDocument *editableDocument() const;
    QTextDocument *plainSource() const;
    void fillSource();
    void takeSourceEdit(int position, int removed, int added);
    QVariantMap insertSourceResource(QTextCursor cursor, const QVariantMap &resource);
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
    // Colours the code blocks of the document (#33). A child, created with each document.
    MarkdownCodeHighlighter *m_codeHighlighter = nullptr;
    QVariantList m_codeBlocks;
    QStringList m_resourceImageIds;
    bool m_restylePending = false;
    bool m_updatePending = false;
    bool m_styling = false;
    QString m_markdown;
    QString m_savedMarkdown;
    QJSValue m_prepareKeyPress;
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
    // See windowed(): the body's chunks and the window, the link reference definitions of the whole
    // body, and the segment that follows each segment of the window in the body, or -1.
    MarkdownWindow m_window;
    // Undo or redo is moving the window back or forward; see replayWindowMove().
    bool m_replaying = false;
    // A window move is reading the document's redo stack to keep its steps; see keepRedo(). What one
    // redo or undo of it changed: the last change, the number of changes, whether it moved the window,
    // and whether it reached the WindowRedo behind which steps already wait.
    struct KeptChange {
        int position = -1;
        int removed = 0;
        int added = 0;
        int changes = 0;
        bool moved = false;
        bool waiting = false;
    };
    bool m_keepingRedo = false;
    KeptChange m_keptChange;
    // The item at the end of the document's redo stack behind which the kept steps wait, or null.
    WindowRedo *m_waitingRedo = nullptr;
    // Chunks next to the window and chunks that a jump would load, loaded or loading, by chunk; see
    // prefetchChunks(). New segments are numbered from m_segmentReserve.
    static constexpr qsizetype PrefetchChunks = 2;
    QHash<qsizetype, std::shared_ptr<Prefetched>> m_prefetched;
    int m_segmentReserve = 0;
    // The caret outside the window: its chunk and its position in the text the chunk shows, or -1.
    qsizetype m_caretChunk = -1;
    int m_caretOffset = 0;
    // The last term that find counted outside the window; see outsideMatches().
    QString m_findTerm;
    Qt::CaseSensitivity m_findSensitivity = Qt::CaseSensitive;
    QString m_definitions;
    QList<int> m_next;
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
    // Raw Markdown mode; see sourceMode(). Whether the formatted document no longer shows the body,
    // whether the source document is being filled, and the reserved insertion positions in the
    // source document.
    QPointer<QQuickTextDocument> m_sourceDocument;
    bool m_sourceMode = false;
    bool m_sourceStale = false;
    bool m_fillingSource = false;
    QHash<int, QTextCursor> m_sourceInsertions;
};
