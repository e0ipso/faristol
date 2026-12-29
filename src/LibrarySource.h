#pragma once
#include <QFile>
#include <QObject>
#include <QStringList>
#include <QTemporaryFile>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <memory>

class IndexStamps;

// One source of notebooks and notes: the Web Clipper service, the in-memory sample library or,
// later, a sync folder. Every operation answers through the signals below.
class LibrarySource : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    // What kind of library a source reads. Library::sourceKind is None while no source is active.
    // QML reads the values as LibrarySource.Folder and so on (see Library.cpp).
    enum class Kind {
        None,
        // A Joplin File system sync target (SyncFolderSource).
        Folder,
        // The Web Clipper service of Joplin Desktop (Api).
        Service,
        // A Joplin Server or Joplin Cloud account.
        Server,
        // The in-memory rows that only tests inject (FixtureSource).
        Fixture,
        // Faristol's own local notes (ScratchpadSource).
        Scratchpad,
    };
    Q_ENUM(Kind)
    virtual Kind kind() const = 0;
    // What Faristol may offer for the open library. Each source declares its own values; a
    // capability that a source does not declare stays off.
    struct Capabilities {
        // Edit notes and create notes.
        bool saveNotes = false;
        // Create notebooks.
        bool createNotebooks = false;
        // Move notebooks to the Trash. A source that cannot list every note of a notebook refuses.
        bool trashNotebooks = false;
        // Hand a note ID to Joplin Desktop through a joplin:// link. The notes carry real Joplin IDs.
        bool openInJoplin = false;
        // The source enforces share permissions itself: its server decides whether a share member
        // may write. So an item in a share (a non-empty share_id) is not read-only here.
        bool sourceEnforcesShares = false;
        // Load the changes that other programs made since the library was read (syncLibrary).
        bool sync = false;
    };
    virtual Capabilities capabilities() const;

    // Load note: emits noteReady or noteOpenFailed with the same request ID.
    // A note without a readable body has no `body` key.
    Q_INVOKABLE virtual void loadNote(QString id, int requestId) = 0;
    // Like loadNote for the search preview, which also hides the body of a trashed note.
    Q_INVOKABLE virtual void previewNote(QString id, int requestId) = 0;
    Q_INVOKABLE virtual void loadNotebook(QString id, int requestId) = 0;
    // Search bodies again for the notes whose bodies could not be read.
    Q_INVOKABLE virtual void retrySearchLoad() = 0;
    // Save: updates the note `original` with `edits`, or creates a note in `folder` when `original`
    // is empty. Runs the save preflight first. Emits saved or failed.
    Q_INVOKABLE virtual void saveNote(QString folder, QVariantMap original, QVariantMap edits) = 0;
    enum class WriteStatus {
        Confirmed,
        StaleRevision,
        PreconditionRequired,
        InvalidRequest,
        ItemNotFound,
        ReadOnly,
        InvalidParent,
        BackendUnavailable,
        WriteUnconfirmed,
        LibraryChanged,
        PermissionDenied,
        IdempotencyKeyReused,
        OperationInProgress,
        RecoveryRequired,
        PayloadTooLarge,
        AuthenticationRequired,
        AttachmentTooLarge,
        RestoreParentUnavailable,
        InvalidState,
        // The library's backend needs the owner to sign in again in Faristol, for example after a
        // Joplin Server session ended. AuthenticationRequired is about the API client instead.
        // Append new values: the create journal stores the numbers.
        BackendSignInRequired,
    };
    Q_ENUM(WriteStatus)
    struct WriteResult {
        WriteStatus status;
        QVariantMap note;
        QString reason;
        QByteArray etag{};
    };
    using NoteAuthorization = std::function<WriteStatus(const QVariantMap &)>;
    struct NoteWrite {
        QString notebook;
        QString id;
        QVariantMap original;
        QVariantMap edits;
        QByteArray ifMatch;
        bool fromApi = false;
        NoteAuthorization authorize = {};
    };
    using WriteDone = std::function<void(WriteResult)>;
    using StillCurrent = std::function<bool()>;
    using NotebookPath = QList<QPair<QString, QString>>;
    // Confirmed, ItemNotFound for a moved or missing notebook, or the status of a backend failure.
    using PathVerified = std::function<void(WriteStatus)>;
    struct NotebookTree {
        QVariantList folders;
        QVariantList notes;
        bool completeTrashInventory = false;
    };
    using NotebookTreeDone = std::function<void(WriteStatus, NotebookTree)>;
    virtual void writeNote(NoteWrite write, StillCurrent current, WriteDone done);
    virtual void readNotebookForWrite(const QString &id, StillCurrent current, WriteDone done);
    virtual void readNotebookTree(StillCurrent current, NotebookTreeDone done);
    virtual void readTrashTree(StillCurrent current, NotebookTreeDone done);
    // Gives an empty reason, or why the sync could not load every change.
    using SyncDone = std::function<void(QString)>;
    // Copies the rows that the open library shows when it is called, so a source that keeps no list
    // can compare with them. Call it only while `current` is true.
    using ShownRows = std::function<NotebookTree()>;
    // Sync: reads the library again and applies only the differences, through libraryChanged and
    // searchBodiesReady. LibraryOperations calls it only for a listed library whose source declares
    // Capabilities::sync, and never again before `done`. Calls `done` once, after the last of those
    // signals; an answer after `current` became false is dropped. A sync emits none of libraryReady,
    // libraryStarted, libraryListed, loadProgress and failed.
    virtual void syncLibrary(ShownRows shown, StillCurrent current, SyncDone done);
    // Goes on with a first listing that stopped before libraryListed. Does nothing while the listing
    // runs, or in a source that cannot go on.
    virtual void resumeListing();
    struct TrashStep {
        bool notebook;
        QString id;
        QString originalParent;
        QString parent;
        qint64 deletedTime;
        qint64 updatedTime;
        qint64 previousTime;
        QByteArray before;
        QByteArray after;
        QByteArray confirmed;
    };
    virtual void readTrashItem(bool notebook, const QString &id, StillCurrent current, WriteDone done);
    virtual void readTrashMember(bool notebook, const QString &id, StillCurrent current, WriteDone done);
    virtual void writeTrashItem(const TrashStep &step, StillCurrent current, WriteDone done);
    virtual WriteStatus trashWriteStatus() const;
    virtual QByteArray trashProof(QVariantMap item, bool notebook) const;
    QByteArray plannedTrashProof(QVariantMap item, const TrashStep &step) const;
    bool matchesTrashStep(const QVariantMap &item, const TrashStep &step) const;
    virtual void writeNotebook(const QString &id, const QVariantMap &edits, const QByteArray &ifMatch, StillCurrent current, WriteDone done);
    virtual bool supportsApiWrites() const;
    // The local file that holds the note `id`, or an empty string. Only a source that keeps each
    // note in its own local file answers, and only while that file exists.
    virtual QString noteFilePath(const QString &id) const;
    // The persistent backend identity complements the in-process library generation.
    virtual QByteArray mutationIdentity() const;
    enum class CreateKind {
        Note,
        Notebook,
        Attachment
    };
    struct StagedResource {
        std::shared_ptr<QTemporaryFile> file;
        QByteArray digest;
    };
    struct PlannedCreate {
        CreateKind kind;
        QString id;
        QString parent;
        QString title;
        QString body;
        QString mime;
        QString extension;
        QByteArray data;
        StagedResource staged{};
        qint64 dataSize() const;
        QByteArray dataDigest() const;
    };
    virtual void writePlannedCreate(PlannedCreate plan, bool confirmOnly, StillCurrent current, WriteDone done);
    virtual void readNoteForWrite(const QString &id, StillCurrent current, WriteDone done);
    // A non-null file is open at offset zero and owned by the recipient. Metadata reads
    // return the same fields without fetching the contents.
    using AttachmentDone = std::function<void(WriteStatus, QVariantMap, std::unique_ptr<QFile>)>;
    virtual void readApiAttachment(const QString &id, bool download, StillCurrent current, AttachmentDone done);
    // Verify the known notebook/parent pairs against the backend. A moved or
    // missing notebook invalidates the authorization based on that path.
    virtual void verifyApiNotebookPath(NotebookPath path, StillCurrent current, PathVerified done);
    // The sample library and Scratchpad complete their legacy saves synchronously.
    bool collectingLocalSave() const;
    static QByteArray noteETag(const QVariantMap &note);
    // Forgets a new note whose save was not confirmed, so the next save creates a new one.
    Q_INVOKABLE virtual void discardCreateDraft() = 0;
    // The ID of the new note whose save was not confirmed, or an empty string. Joplin may have
    // stored that note, so it may link the resources of its import (JOPL-0201).
    virtual QString unconfirmedNote() const = 0;
    // Whether Faristol may edit this note, as loaded by loadNote or returned by saved.
    Q_INVOKABLE virtual bool editable(const QVariantMap &note) const = 0;
    // Load resource: reads the metadata and bytes of the resource `id`, a 32-digit hex ID, and
    // emits resourceLoaded (see resourceEntry and resourceFileEntry) or resourceFailed with the
    // same ID. Only an image's bytes are read into memory (see readsIntoMemory).
    virtual void loadResource(QString id) = 0;
    // Create resource: stores `data` as a new Joplin resource. `file` names the file for Joplin:
    // {title, mime, extension}, and `container` is the note that will link it or, for a note not
    // saved yet, its notebook, so a source can put the resource in that share. Emits
    // resourceCreated or resourceCreateFailed with the same request ID, never before control
    // returns to the event loop.
    virtual void createResource(QByteArray data, QVariantMap file, int requestId) = 0;
    // Delete unlinked resource: deletes the resource `id` that createResource stored, unless a
    // note links it or may link it: a saved note, the new note whose save is not confirmed now, or
    // `earlierNote`, an unconfirmed note of an earlier session or wizard that still exists
    // (JOPL-0201). `earlierNote` is a valid item ID or empty. Emits resourceDeleted with the same
    // ID, never before control returns to the event loop.
    virtual void deleteUnlinkedResource(QString id, QString earlierNote) = 0;

    // Why Faristol cannot edit a note, or an empty string when it can. Reader rows carry it as
    // `read_only_reason`: "encrypted" for an encrypted or locked note, "format" for markup that
    // Faristol cannot show, then "trash", "shared" and "html".
    static QString readOnlyReason(bool locked, qint64 markup, bool trashed, bool shared);
    // Whether moving `item` into the notebook `destinationId` (empty for the root) changes its
    // share. `destination` is that notebook's row, or empty for the root. The root, an empty and a
    // missing share_id are all no share. An item that stays in its parent does not move. Faristol
    // refuses such a move instead of rewriting the share_id of the item and its descendants.
    static bool movesAcrossShares(const QVariantMap &item, const QString &destinationId, const QVariantMap &destination);
    // The refusal text for such a move.
    static QString crossShareReason();

Q_SIGNALS:
    // The whole library: every notebook and note row.
    void libraryReady(QVariantList folders, QVariantList notes);
    // A library that arrives in parts (JOPL-0211, JOPL-0213) starts with libraryStarted and the
    // rows known so far, which may be none, instead of libraryReady. libraryChanged then adds or
    // replaces rows by ID and removes the rows with the IDs `removed`, and libraryListed follows
    // once the source has listed every row, before it reads the search bodies.
    void libraryStarted(QVariantList folders, QVariantList notes);
    void libraryChanged(QVariantList folders, QVariantList notes, QStringList removed);
    void libraryListed();
    // A source that reads its library in the background reports the read: `loading` is true until
    // just before libraryReady or until the read is dropped. `total` is the number of items, or
    // 0 while it is not known; `loaded` is the number read so far.
    void loadProgress(bool loading, int loaded, int total);
    // Maps each note ID to {body, markup_language, stamp}, so excerpts read HTML notes as HTML.
    // `stamp` changes when the note's file does; a source without files leaves it out.
    void searchBodiesReady(QVariantMap bodies);
    // Notes whose details no longer match the library list: moved or renamed rows, and IDs the source no longer has.
    void searchNotesReconciled(QVariantList updated, QStringList removed);
    void searchLoadFinished(bool complete);
    void noteReady(int requestId, QVariantMap note);
    void noteOpenFailed(int requestId, QString reason);
    void notePreviewReady(int requestId, QVariantMap note);
    void notePreviewFailed(int requestId, QString reason);
    void notebookResolved(int requestId, QVariantMap notebook, QString reason);
    void saved(QVariantMap note);
    // The save preflight found a newer version of the note, so nothing was written. The draft
    // stays open, and loadNote reads the current version for a reload.
    void saveConflict(QString reason);
    void failed(QString reason);
    void resourceLoaded(QString id, QVariantMap resource);
    // `title` is the resource's title or file name, or empty when the source does not know it.
    void resourceFailed(QString id, QString title, QString reason);
    // A resource that createResource stored: {id, title, mime}.
    void resourceCreated(int requestId, QVariantMap resource);
    void resourceCreateFailed(int requestId, QString reason);
    // `deleted` is false when the resource stays: a note links it, or the delete failed.
    void resourceDeleted(QString id, bool deleted);

public:
    // The stamps of the notes in the search index of this library (JOPL-0209). Library sets them
    // before the source reads the search bodies; a source may skip the notes whose stamp matches.
    void setIndexedStamps(std::shared_ptr<const IndexStamps> stamps);

    // Faristol reads an image into memory and shows it as a data URL, so it refuses a larger one.
    static constexpr qint64 maxResourceSize = 32 * 1024 * 1024;
    // A video or another file never goes into memory: its bytes go to a read-only session copy in
    // the temporary folder (JOPL-0184). Faristol refuses a larger one, because the temporary folder
    // can be in memory (tmpfs) and every attachment the person opens stays there for the session.
    static constexpr qint64 maxAttachmentSize = qint64(2) * 1024 * 1024 * 1024;
    // Whether Faristol reads a resource of this MIME type into memory: only images.
    static bool readsIntoMemory(const QString &mime);
    // Whether `id` is a Joplin item ID: 32 hexadecimal digits.
    static bool validResourceId(const QString &id);
    // The title of an uploaded file: the last segment of its name, with each backslash read as a slash.
    static QString attachmentName(QString filename);
    // Whether an upload can use `filename`: it has no control characters, and its last segment is not empty,
    // "." or "..".
    static bool validAttachmentFilename(const QString &filename);

protected:
    void emitSaveResult(const WriteResult &result);
    static bool matchesRevision(const NoteWrite &write, const QVariantMap &note);

    // The stamps that setIndexedStamps gave, or null.
    std::shared_ptr<const IndexStamps> indexedStamps;

    using RowsReady = std::function<void(QVariantList)>;
    using Failure = std::function<void(QString)>;
    using LibraryListed = std::function<void(QVariantList, QVariantList)>;

    // Hooks for a source that loads through listLibrary; the defaults do nothing. List folders and
    // list notes each call `ready` once with every row that is not in the trash, or `failure` once.
    // A note row has no body.
    virtual void listFolders(RowsReady, Failure)
    {
    }
    virtual void listNotes(RowsReady, Failure)
    {
    }
    // Search bodies: reads the bodies of these note rows and emits searchBodiesReady (see searchBodyEntry),
    // searchNotesReconciled and, last, searchLoadFinished.
    virtual void searchBodies(QVariantList)
    {
    }
    // Lists the folders, then the notes, and gives both lists to `listed`.
    void listLibrary(LibraryListed listed, Failure failure);
    // One searchBodiesReady entry for a note as the reader gets it, without a stamp.
    static QVariantMap searchBodyEntry(const QVariantMap &note);
    // A parsed Joplin note item (JoplinItemCodec) as the reader gets it from a source that stores
    // Joplin items. The encrypted text goes. An encrypted note shows as "Encrypted note", with no
    // content. A locked note and markup that Faristol cannot show have no body. `editable` and
    // `read_only_reason` follow readOnlyReason, and a library that Faristol must not write to
    // (`canWrite` false) is read-only as a whole, with the reason "library". A note in a share is
    // read-only with the reason "shared" unless `sharesEnforced` (Capabilities::sourceEnforcesShares).
    static QVariantMap joplinNoteForReader(QVariantMap note, bool canWrite, bool sharesEnforced = false);
    // Whether a Joplin note item shows in its notebook: trashed notes and conflict copies do not,
    // as in Joplin Desktop. Both can still be opened by ID.
    static bool listedJoplinNote(const QVariantMap &note);
    // One resourceLoaded entry: {id, title, mime, data}. `title` falls back to `filename`.
    static QVariantMap resourceEntry(const QString &id, const QVariantMap &metadata, const QByteArray &data);
    // A resourceLoaded entry whose bytes are in the local file `file`: {id, title, mime, file,
    // temporary}. Library copies the file. When `temporary` is true, the file is the source's own
    // download and Library takes it over and removes it.
    static QVariantMap resourceFileEntry(const QString &id, const QVariantMap &metadata, const QString &file, bool temporary);

private:
    bool collectingSave = false;
};
