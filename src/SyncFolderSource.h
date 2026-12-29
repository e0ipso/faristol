#pragma once
#include "JoplinItemCodec.h"
#include "LibrarySource.h"
#include "NoteCache.h"
#include "SyncFolderCache.h"
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QMutex>
#include <QPromise>
#include <QSet>
#include <functional>
#include <optional>

// A Joplin File system sync target, read as a library. docs/research/joplin-filesystem-sync.md
// is the format contract. A save writes one note item file atomically through temp/ and reads it
// back. The source never deletes or renames an item file, except to replace it with that write
// and to delete a resource that Faristol stored and no note links (JOPL-0194).
class SyncFolderSource : public LibrarySource
{
    Q_OBJECT
public:
    using LibrarySource::LibrarySource;
    ~SyncFolderSource() override;

    using Item = JoplinItemCodec::Item;

    // Reads the folder at `path`, which SyncTarget::inspect has accepted, on a worker thread, so a
    // large folder does not freeze the window. Every signal comes on the GUI thread and never
    // before control returns to the event loop.
    //
    // With a metadata cache of the folder (JOPL-0211), libraryStarted shows the cached library at
    // once. The worker then checks every item file's size and modification time, parses only the
    // changed and new files, and libraryChanged applies the differences. Without a usable cache,
    // the worker reads every file and libraryStarted and libraryChanged bring the rows as it finds
    // them, while loadProgress reports the read. Either way libraryListed follows, then failed with
    // the number of skipped files, if any. The cache is written again after a read that changed it.
    //
    // The read keeps only the notes' metadata (JOPL-0208): another worker then reads the bodies for
    // search and emits them in batches, and loadNote and previewNote read a note's file again when
    // it opens. A folder that is not `writable` (end-to-end encryption) opens read-only.
    void open(const QString &path, bool writable);
    // The folder of the metadata caches; empty keeps no cache.
    void setCacheDirectory(const QString &directory);
    // Forgets the folder and drops a read that has not finished. Emits loadProgress(false) when it
    // drops a read.
    void close();

    void loadNote(QString id, int requestId) override;
    void previewNote(QString id, int requestId) override;
    void loadNotebook(QString id, int requestId) override;
    void retrySearchLoad() override;
    void saveNote(QString folder, QVariantMap original, QVariantMap edits) override;
    void writeNote(NoteWrite write, StillCurrent current, WriteDone done) override;
    void readNotebookForWrite(const QString &id, StillCurrent current, WriteDone done) override;
    void readNotebookTree(StillCurrent current, NotebookTreeDone done) override;
    void readTrashTree(StillCurrent current, NotebookTreeDone done) override;
    // Reads the folder again on a worker thread, as the check of a cached library does, and writes
    // nothing in it. The search bodies come from the changed notes only. The reason is
    // SyncTarget::inspect's when the folder is not a sync target before or after the read; then no
    // row changes. A file that is not a valid item now, for example because Joplin is writing it, is
    // no failure: its row stays, and the next sync reads the file again.
    void syncLibrary(ShownRows shown, StillCurrent current, SyncDone done) override;
    void readTrashItem(bool notebook, const QString &id, StillCurrent current, WriteDone done) override;
    void writeTrashItem(const TrashStep &step, StillCurrent current, WriteDone done) override;
    WriteStatus trashWriteStatus() const override;
    void writeNotebook(const QString &id, const QVariantMap &edits, const QByteArray &ifMatch, StillCurrent current, WriteDone done) override;
    bool supportsApiWrites() const override;
    Kind kind() const override;
    // A folder that is not writable (end-to-end encryption) offers no writes.
    Capabilities capabilities() const override;
    // <folder>/<id>.md, when `id` is a Joplin item ID and that file exists.
    QString noteFilePath(const QString &id) const override;
    QByteArray mutationIdentity() const override;
    void writePlannedCreate(PlannedCreate plan, bool confirmOnly, StillCurrent current, WriteDone done) override;
    void readNoteForWrite(const QString &id, StillCurrent current, WriteDone done) override;
    void verifyApiNotebookPath(NotebookPath path, StillCurrent current, PathVerified done) override;
    void discardCreateDraft() override;
    QString unconfirmedNote() const override;
    bool editable(const QVariantMap &note) const override;
    // Reads the resource item <id>.md and its file .resource/<id>.
    void loadResource(QString id) override;
    void readApiAttachment(const QString &id, bool download, StillCurrent current, AttachmentDone done) override;
    // Writes the blob .resource/<id>, then the resource item <id>.md, each atomically through
    // temp/, and reads both back. A folder that is not writable refuses.
    void createResource(QByteArray data, QVariantMap file, int requestId) override;
    // Removes the resource item <id>.md, then its file .resource/<id>, as a Joplin delete does.
    // A folder that is not writable refuses. The check for links reads every note file on a
    // worker thread (JOPL-0218); a close before it removes a file answers false.
    void deleteUnlinkedResource(QString id, QString earlierNote) override;

Q_SIGNALS:
    // A sync found that Joplin turned end-to-end encryption on or off, so capabilities changed. The
    // libraryChanged with the rows of the notes follows.
    void encryptionChanged(bool encrypted);

private:
    void readApiTree(bool includeTrash, StillCurrent current, NotebookTreeDone done);
    QString path;
    bool writable = false;
    quint64 generation = 0;
    // The item files as the source last read or wrote them, by item ID, without bodies (JOPL-0208).
    // A file that a sync could not read keeps its earlier entry.
    SyncFolderCache::Entries files;
    // The notes opened most recently, with their bodies.
    NoteCache opened{8, 32 * 1024 * 1024};
    // The ID of a new note whose save was not confirmed. The next save of the draft writes the
    // same note again, so a retry never makes a second note.
    QString unconfirmedCreate;

    QString cacheDirectory;

    // A part of a folder read, as the worker thread sends it (JOPL-0211).
    struct ScanPart {
        enum class Kind {
            // The library as the metadata cache has it; the check follows.
            Cached,
            // Items that a read without a cache found.
            Found,
            // The last part: the read is done.
            Done,
        };
        Kind kind = Kind::Found;
        // The new and changed files, and the IDs whose file is gone.
        SyncFolderCache::Entries files;
        QStringList gone;
        // The rows of the notebooks and notes to show, sorted as the source sends them, and the IDs
        // of the rows to remove.
        QVariantList folderRows;
        QVariantList noteRows;
        QStringList hidden;
        // The number of files that are not valid items.
        int skipped = 0;
    };
    // The read of the open folder, or nothing when no read is running.
    QFutureWatcher<ScanPart> *reading = nullptr;
    // The read has shown rows, so the views have the library.
    bool started = false;
    // The read showed the cached library, so it checks the folder without progress.
    bool checking = false;

    // What a sync read.
    struct SyncResult {
        // Why the sync failed, or an empty string. A failed sync has nothing else.
        QString problem;
        ScanPart part;
        bool canWrite = false;
        // The searchBodiesReady entries of the notes with new or changed files.
        QVariantMap bodies;
    };
    // The running sync, or nothing.
    QFutureWatcher<SyncResult> *syncing = nullptr;
    // The items that Faristol wrote while `reading` or `syncing` runs. The worker may have read an
    // older version of them.
    QSet<QString> writtenDuringScan;

    // What the search body worker has read and the GUI thread has not emitted yet. The worker
    // adds to it and the GUI thread takes it, both under `mutex`.
    struct BodyBatches {
        QMutex mutex;
        QVariantMap bodies;
        // Notes whose file is gone, and notes whose file could not be read.
        QStringList removed;
        QStringList failed;
    };
    // The search body read, or nothing when none is running.
    QFutureWatcher<void> *searching = nullptr;
    // The notes whose bodies the last search body read could not read, for retrySearchLoad.
    QStringList searchFailed;
    // The notes that Faristol wrote, or that a sync brought, while the search body read runs.
    QSet<QString> writtenDuringSearch;
    // A note file as a worker read it. `stamp` is the file's stamp, or nothing when the file
    // changed during the read.
    struct NoteRead {
        std::optional<Item> item;
        std::optional<NoteCache::Stamp> stamp;
    };

    // Runs on a worker thread. Reads only `folder` and the cache file `cacheFile`, writes only the
    // cache file, and stops early when `promise` is canceled. Sends ScanPart results. Reports the
    // number of item files as its progress range and the files read as its value.
    static void scan(const QString &folder, bool canWrite, const QString &cacheFile, QPromise<ScanPart> &promise);
    // Runs on a worker thread, as scan does, for a library that has the files `known` and shows the
    // rows `shown`.
    static SyncResult scanAgain(const QString &folder,
                                bool canWrite,
                                const QString &cacheFile,
                                SyncFolderCache::Entries known,
                                const NotebookTree &shown,
                                QPromise<SyncResult> &promise);
    // Runs on a worker thread. What changes in a library that has the files `known` and shows the
    // rows with the IDs `shown`, when the files are `current`.
    static ScanPart difference(const SyncFolderCache::Entries &known, const SyncFolderCache::Entries &current, const QStringList &shown, bool canWrite);
    // Runs on the GUI thread. Keeps the items of a part, and drops from it what Faristol wrote since
    // the read started.
    void keep(ScanPart &part);
    // Runs on the GUI thread. Keeps the items of a part and shows its rows.
    void apply(ScanPart part);
    // Runs on the GUI thread. Applies what a sync read and returns the reason of its failure.
    QString applySync(SyncResult result);
    // Whether a file is a notebook or a note that shows: not in the trash and not a conflict copy.
    static bool listed(const SyncFolderCache::Entry &entry);
    // The row of the notebook with the item fields `fields`.
    static QVariantMap folderRow(QVariantMap fields);
    // The rows of the listed notebooks in `items`, by title.
    static QVariantList folderRows(const SyncFolderCache::Entries &items);
    // The rows of the listed notes in `items`, newest first, for a folder that `canWrite` or not.
    static QVariantList noteRows(const SyncFolderCache::Entries &items, bool canWrite);
    // The searchBodiesReady entry of the note with the item fields `fields`, or an empty map when it
    // has no readable body or is in the trash.
    static QVariantMap bodyEntry(const QVariantMap &fields, const QString &stamp);
    // Reads the bodies of the notes `ids` on a worker thread for search, and drops a read that
    // is still running. Emits searchBodiesReady in batches, searchNotesReconciled for notes whose
    // file is gone, and searchLoadFinished last.
    void readSearchBodies(const QStringList &ids);
    // Runs on a worker thread. Reads only `folder` and stops early when `promise` is canceled.
    // Skips the notes that `known`, the search index's stamps, holds unchanged.
    static void
    readBodies(const QString &folder, const QStringList &ids, const std::shared_ptr<const IndexStamps> &known, BodyBatches &batches, QPromise<void> &promise);
    void emitSearchBatch(BodyBatches &batches);
    // The file of the note `id` and its stamp, or nothing when `id` is not an item ID or the file
    // is not a regular file.
    std::optional<NoteCache::Stamp> noteFile(const QString &id, QFileInfo &info) const;
    static NoteCache::Stamp stamp(const QFileInfo &info);
    // The search index stamp of a note file: its size and modification time.
    static QString indexStamp(const QFileInfo &info);
    // Reads the item file `id` again, so an opened note shows its current content, and calls
    // `done` with the note for the reader, or nothing, after control returns to the event loop.
    void readNote(const QString &id, std::function<void(std::optional<QVariantMap>)> done);
    // Runs on a worker thread.
    static NoteRead readNoteFile(const QFileInfo &file, const QString &id);
    QVariantMap forReader(QVariantMap note) const;
    // A resourceLoaded entry for the resource `id`, or {title, reason} when it cannot be read.
    QVariantMap readResource(const QString &id) const;
    // The resourceLoaded entry for a video or another file: the path of `blob`, which Library copies.
    static QVariantMap attachmentFile(const QString &id, const QVariantMap &fields, const QFileInfo &blob, const QString &title);
    // An item file as the save preflight read it.
    struct ItemFile {
        QFileInfo file;
        QByteArray content;
        Item item;
    };
    std::optional<ItemFile> readTarget(const QString &id) const;
    bool writableNotebook(const QString &id, bool notebookWrite = false) const;
    WriteResult updateNote(const NoteWrite &write);
    WriteResult createNote(const QString &folder, const QString &title, const QString &body);
    WriteResult storePlannedItem(const PlannedCreate &plan);
    WriteResult storePlannedResource(const PlannedCreate &plan, bool confirmOnly) const;
    // Keeps an item that Faristol wrote, or found as it wants to write it, in the file `file`.
    WriteResult acceptStoredItem(const QFileInfo &file, const QString &id, const Item &item);
    // Checks the preflight bytes again before replacing the file, then verifies the saved bytes.
    WriteResult commitNote(const QString &id, const QByteArray &content, const QFileInfo &previous, const QByteArray &before);
    WriteResult commitItem(const QString &id, const QByteArray &content, const QFileInfo &previous, const QByteArray &before, int type);
    // Writes `content` as the file `name`, a path in the folder, through temp/ in one rename. When
    // the file exists, `previous` describes it: the new file keeps its permissions and gets a later
    // mtime. Returns false, and removes the temporary file, when a step fails.
    bool replaceFile(const QString &name, QIODevice &content, const QFileInfo &previous, std::function<bool()> unchanged) const;
    bool replaceFile(const QString &name, const QByteArray &content, const QFileInfo &previous, std::function<bool()> unchanged = {}) const;
    // Stores a new resource and returns {id, title, mime}, or {reason} when it fails.
    QVariantMap writeResource(const QByteArray &data, const QVariantMap &file) const;
    // The resource deletes whose check runs on a worker thread. close cancels them.
    QList<QFutureWatcher<bool> *> deleting;
    // Runs on a worker thread. Deletes the resource `id` from `folder` unless one of the notes
    // `noteIds` links it or cannot be read, or one of the unconfirmed notes `unconfirmedNotes`
    // exists. Stops without removing a file when `promise` is canceled. Returns whether both of
    // its files are gone.
    static bool removeResource(const QString &folder,
                               bool canWrite,
                               const QString &id,
                               const QStringList &unconfirmedNotes,
                               const QStringList &noteIds,
                               const QPromise<bool> &promise);
};
