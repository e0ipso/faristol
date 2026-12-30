#pragma once
#include "FixtureSource.h"
#include "JoplinServerCredentials.h"
#include "JoplinServerSource.h"
#include "LibraryOperations.h"
#include "LibraryRows.h"
#include "ScratchpadSource.h"
#include "ShelfRows.h"
#include "SidebarRows.h"
#include "SyncFolderSource.h"
#include <QFile>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>
#include <functional>
#include <memory>

class Api;

// The desktop host for the shared library operations. It chooses the source and presents
// sorted rows, shelf and sidebar models, and attachments to QML.
class Library : public LibraryOperations
{
    Q_OBJECT
    // The kind of the active source, or None while no source is active. A sync folder that is
    // still opening is not active yet. QML compares it with LibrarySource.Folder and so on.
    Q_PROPERTY(LibrarySource::Kind sourceKind READ sourceKind NOTIFY sourceChanged)
    // What Faristol may offer for the shown library, as its source declares it (see
    // LibrarySource::Capabilities). The shown library is the active source or, like for
    // syncFolderReadOnly, the sync folder while it opens. All are false with no library.
    Q_PROPERTY(bool canSaveNotes READ canSaveNotes NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canCreateNotebooks READ canCreateNotebooks NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canTrashNotebooks READ canTrashNotebooks NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canOpenInJoplin READ canOpenInJoplin NOTIFY capabilitiesChanged)
    // Items in a share (a non-empty share_id) are not read-only, because the source enforces share
    // permissions itself (LibrarySource::Capabilities::sourceEnforcesShares).
    Q_PROPERTY(bool canEditShared READ canEditShared NOTIFY capabilitiesChanged)
    // The open sync folder uses end-to-end encryption, so Faristol must not write to it.
    Q_PROPERTY(bool syncFolderReadOnly READ syncFolderReadOnly NOTIFY syncFolderChanged)
    // The open Joplin Server library shows its offline cache because the server cannot be reached
    // (see JoplinServerSource::offline). It stays true until a request to the server succeeds.
    Q_PROPERTY(bool serverOffline READ serverOffline NOTIFY serverOfflineChanged)
    // Faristol can move items of the open library to the trash: a writable sync folder or the
    // service. False for the fixture, Scratchpad, a read-only sync folder and no library.
    Q_PROPERTY(bool canTrash READ canTrash NOTIFY canTrashChanged)
    // A source is reading its library in the background (the sync folder, JOPL-0155). It stays
    // true until that library is ready or another library replaces it.
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    // How many items the read has done, and of how many; itemCount is 0 while it is not known.
    Q_PROPERTY(int loadedItems READ loadedItems NOTIFY loadingChanged)
    Q_PROPERTY(int itemCount READ itemCount NOTIFY loadingChanged)
    // The open library can load outside changes (sync), and a sync runs.
    Q_PROPERTY(bool canSync READ canSync NOTIFY canSyncChanged)
    Q_PROPERTY(bool syncing READ syncing NOTIFY syncingChanged)
    // The open library's rows, in the source's order.
    Q_PROPERTY(LibraryModel *notes READ notes CONSTANT)
    Q_PROPERTY(LibraryModel *notebooks READ notebooks CONSTANT)
    // Every note and every notebook, sorted.
    Q_PROPERTY(LibraryRows *noteRows READ noteRows CONSTANT)
    Q_PROPERTY(LibraryRows *notebookRows READ notebookRows CONSTANT)
    // The notebooks on the shelf of the shown notebook (`parentId`, or "" for the top shelf).
    Q_PROPERTY(LibraryRows *shelfRows READ shelfRows CONSTANT)
    // The notes of the shown notebook (`parentId`; none for "").
    Q_PROPERTY(LibraryRows *contentRows READ contentRows CONSTANT)
    // The sidebar: shelfRows and contentRows under their headings.
    Q_PROPERTY(SidebarRows *sidebarRows READ sidebarRows CONSTANT)
    // The shelf: shelfRows in lines of covers, then the "Notes" heading and contentRows (JOPL-0214).
    Q_PROPERTY(ShelfRows *shelfLines READ shelfLines CONSTANT)
    // The search preview of a notebook: its child notebooks, one per line, then its notes, with
    // no heading (JOPL-0215). Its parentId is the previewed notebook.
    Q_PROPERTY(ShelfRows *previewLines READ previewLines CONSTANT)
    // The full-text search of the open library's notes (JOPL-0209).
    Q_PROPERTY(SearchIndex *searchIndex READ searchIndex CONSTANT)
    Q_PROPERTY(Library *scratchpad READ scratchpad CONSTANT)
public:
    // `indexDirectory` holds the search index of each library, and its "library" folder the sync
    // folders' metadata caches (JOPL-0211). Empty uses Faristol's cache folder. Tests supply a
    // disposable directory that also isolates imported covers.
    explicit Library(Api *service, QObject *parent = nullptr, const QString &indexDirectory = QString());

    LibrarySource::Kind sourceKind() const;
    bool canSaveNotes() const;
    bool canCreateNotebooks() const;
    bool canTrashNotebooks() const;
    bool canOpenInJoplin() const;
    bool canEditShared() const;
    bool syncFolderReadOnly() const;
    bool serverOffline() const;
    bool canTrash() const;
    LibraryRows *noteRows();
    LibraryRows *notebookRows();
    LibraryRows *shelfRows();
    LibraryRows *contentRows();
    SidebarRows *sidebarRows();
    ShelfRows *shelfLines();
    ShelfRows *previewLines();
    Library *scratchpad();
    Q_INVOKABLE QString openScratchpad();
    Q_INVOKABLE QString deleteScratchNote(const QVariantMap &note);
    Q_INVOKABLE QStringList importedCovers() const;
    Q_INVOKABLE QUrl coverImageUrl(const QString &id) const;
    Q_INVOKABLE QVariantMap importCoverImage(const QUrl &file);
    // Deletes the imported cover `id` ("image:<uuid>") from the cover folder. Only an ID that
    // coverImageUrl accepts names a file, so no other path is touched. Returns why it failed, or "".
    Q_INVOKABLE QString removeCoverImage(const QString &id);

    // Closes the shown library: no source is active and no rows show. A window that opens calls
    // it, so it never shows the rows of a library that an earlier window opened.
    Q_INVOKABLE void close();
    Q_INVOKABLE void connectService(QString secret, int port, QString draftFolder = QString(), QString draftNote = QString());
    Q_INVOKABLE void disconnectService();
    // The port the service answered on when it last became ready.
    Q_INVOKABLE int servicePort() const;
    // Opens the in-memory fixture library with these rows, which only tests pass. Edits stay in memory.
    Q_INVOKABLE void openFixture(const QVariantList &folders, const QVariantList &notes);
    // Validates the sync folder and, if it passes, makes it the open folder and reads its
    // notebooks and notes on a worker thread. They arrive after control returns to the event loop.
    // Returns why Faristol cannot open it, or an empty string. The folder is checked again before
    // every save.
    Q_INVOKABLE QString openSyncFolder(const QString &path);
    // Makes the empty folder a new Joplin sync target, then opens it like openSyncFolder. Returns
    // why Faristol cannot create or open it, or an empty string.
    Q_INVOKABLE QString createSyncFolder(const QString &path);
    // Opens the Joplin Server account `email` on `serverUrl` (see JoplinServerSource::open). With a
    // password, it signs in and stores the session and password; without one, it uses the stored
    // session. Returns why Faristol refuses the address or the email, and the open library stays.
    // Otherwise it closes the open library; the rows or serverConnectionFailed follow.
    Q_INVOKABLE QString connectServer(const QString &serverUrl, const QString &email, const QString &password = QString());
    // Signs in again to the account that connectServer last opened and keeps its rows, so the open
    // note and a draft stay (see JoplinServerSource::signInAgain). serverSignedIn or
    // serverConnectionFailed follows. Returns false, and does nothing, for another account, when no
    // library of the account shows, or with no password: then use connectServer.
    Q_INVOKABLE bool reauthenticateServer(const QString &serverUrl, const QString &email, const QString &password);
    // Removes the stored session and password of the account, closes its library if connectServer
    // last opened it, and deletes its offline cache and search index. An invalid address changes
    // nothing. When the store cannot remove the sign-in, serverSignOutFailed follows.
    Q_INVOKABLE void signOutServer(const QString &serverUrl, const QString &email);
    // Replaces the store of Joplin Server sign-ins. Without a call, the first connectServer makes
    // the default store (the OS keyring and the app data folder).
    void setServerCredentials(std::unique_ptr<JoplinServerCredentials> store);

    Q_INVOKABLE void saveNote(const QString &folder, const QVariantMap &original, const QVariantMap &edits, int requestId = 0) override;
    Q_INVOKABLE QString createChildNotebook(const QString &parentId, const QString &title, const QString &retryId);

    // Move to trash: moves the note or notebook `id` of the open library to the trash, with the
    // live contents of a notebook, through the shared trash pipeline. Restore from trash moves it
    // back to its original parent; `etag` is the etag of the trash result. A retry passes the
    // `retryKey` of the interrupted request; an empty key starts a new request. Each returns the
    // request ID (the key, or a new one) and emits trashFinished once with it, never before
    // control returns to the event loop. The result has `ok`, `restore`, `notebook`, `id`, `etag`
    // (the item's revision after the change), `title`, `changedCount` (when known), `status` (the
    // WriteStatus key), `reason` (empty on success) and `unconfirmed` (retry with the same key).
    // Before it sends a trash, moveToTrash emits trashRevisionRead with the item's revision. A retry
    // after a restart passes that `revision` back, because the journal ties the key to it.
    Q_INVOKABLE QString moveToTrash(bool notebook, const QString &id, const QString &retryKey, const QString &revision = QString());
    Q_INVOKABLE QString restoreFromTrash(bool notebook, const QString &id, const QString &etag, const QString &retryKey);
    // Inspect trash: reads what a trash of the note or notebook `id` would move. Returns a request
    // ID and emits trashInspected with it, never before control returns to the event loop. The
    // result has `notebooks` (the notebooks inside it), `notes`, and `blockedReason`: why Faristol
    // cannot move it, or empty.
    Q_INVOKABLE QString inspectTrash(bool notebook, const QString &id);
    // Why no notebook of the open library can move to the trash, or empty. A source that cannot
    // list every note of a notebook, such as the Web Clipper service, declares no notebook trash
    // (canTrashNotebooks), and the pipeline refuses notebook trash there.
    Q_INVOKABLE QString notebookTrashRefusal() const;
    // The text that tells the person why a trash or restore ended with `status`; empty for Confirmed.
    static QString trashReason(LibrarySource::WriteStatus status);

    // Move note: moves the note `noteId` of the open library to the notebook `notebookId` through
    // the journaled patch pipeline. Faristol moves notes where it can trash them (canTrash). A retry
    // passes the `retryKey` of an unconfirmed request; an empty key starts a new request. Returns
    // the request ID (the key, or a new one) and emits noteMoveFinished once with it, never before
    // control returns to the event loop. The result has `ok`, `id`, `title`, `notebookId`, `status`
    // (the WriteStatus key), `reason` (empty on success) and `unconfirmed` (retry with the same key).
    Q_INVOKABLE QString moveNote(const QString &noteId, const QString &notebookId, const QString &retryKey);
    // The text that tells the person why a move ended with `status`; empty for Confirmed.
    static QString moveReason(LibrarySource::WriteStatus status);

    // Rename notebook: gives the notebook `notebookId` of the open library the title `title`,
    // trimmed, through the journaled patch pipeline. Faristol renames notebooks where it can trash
    // them (canTrash). It refuses an empty title, a title with a line break, and an encrypted,
    // locked, shared or trashed notebook (a notebook in a share only without canEditShared). A
    // retry passes the `retryKey` of an unconfirmed request; an empty key starts a new request.
    // Returns the request ID (the key, or a new one) and emits
    // notebookRenameFinished once with it, never before control returns to the event loop. The
    // result has `ok`, `id`, `title` (the new title), `status` (the WriteStatus
    // key), `reason` (empty on success) and `unconfirmed` (retry with the same key).
    Q_INVOKABLE QString renameNotebook(const QString &notebookId, const QString &title, const QString &retryKey);
    // The text that tells the person why a rename ended with `status`; empty for Confirmed.
    static QString renameReason(LibrarySource::WriteStatus status);

    // Move notebook: moves the notebook `notebookId` of the open library, with its notes and nested
    // notebooks, into the notebook `parentId` through the journaled patch pipeline. An empty
    // `parentId` is the top level. Faristol moves notebooks where it can trash notes (canTrash). It
    // refuses a move that breaks a rule of NotebookMove, a move to the current parent, and a move
    // while a trash batch on the notebook, its contents or the target is still running. A retry
    // passes the `retryKey` of an unconfirmed request; an empty key starts a new request. Returns the
    // request ID (the key, or a new one) and emits notebookMoveFinished once with it, never before
    // control returns to the event loop. The result has `ok`, `id`, `title`, `parentId`, `status`
    // (the WriteStatus key), `reason` (empty on success) and `unconfirmed` (retry with the same key).
    Q_INVOKABLE QString moveNotebook(const QString &notebookId, const QString &parentId, const QString &retryKey);
    // The text that tells the person why a notebook move ended with `status`; empty for Confirmed.
    // A refusal by one of the rules above can have a more exact `reason` than this text.
    static QString notebookMoveReason(LibrarySource::WriteStatus status);

    // The resource `id` of the open library: {state: "loading"}, {state: "ready", kind, title,
    // mime, source} or {state: "failed", title, reason}. `kind` is "image", "video" or "file". An
    // image's source is a data URL. A video or another file is copied, read-only, into a private
    // folder for the session (JOPL-0129). That copy never passes through memory and may be up to
    // LibrarySource::maxAttachmentSize bytes (JOPL-0184). Its source is the copy's file URL. Every
    // ready entry also has `size` in bytes, `sizeText`, `type` (the MIME type's description) and
    // `icon` (a theme icon name). Starts a load when needed and emits resourceChanged when it ends. Loaded
    // resources stay cached for the session; a failure is tried again after the next libraryReady.
    Q_INVOKABLE QVariantMap resource(const QString &id);
    // Hands the loaded resource `id` of the open library to the desktop's default application.
    // An image is written to a read-only session copy on its first Open (JOPL-0190). Returns
    // false, and opens nothing, while that resource is not loaded or when no copy can be made.
    Q_INVOKABLE bool openResource(const QString &id);
    // Whether the note `id` of the open library has a local file now: a sync folder note or a
    // Scratchpad note. Ask the library that shows the note, which is the Scratchpad library for
    // Scratchpad notes.
    Q_INVOKABLE bool noteHasFile(const QString &id) const;
    // Shows the local file `path`, an absolute path, in a file manager. Returns whether a request
    // started.
    using FileManagerOpener = std::function<bool(const QString &path)>;
    // Show in File Manager: hands the local file of the note `noteId` of the open library to the
    // file manager opener. Ask the library that shows the note, as for noteHasFile. Returns false,
    // and opens nothing, when the note has no local file; otherwise what the opener returns.
    Q_INVOKABLE bool showInFileManager(const QString &noteId) const;
    // Replaces the opener that showInFileManager uses, in this library and its Scratchpad library.
    // An empty opener restores the default. In the Flatpak sandbox it opens the file and gives the
    // descriptor to the OpenURI portal's OpenDirectory. On Linux it asks the FileManager1 service
    // to select the file. On macOS it runs `open -R`. When the D-Bus call fails, and on other
    // systems, it opens the file's folder with the default application.
    void setFileManagerOpener(FileManagerOpener opener);
    // Export as Markdown: writes `body` as UTF-8 to the local file `destination` and replaces
    // that file only when the write is complete. A destination in the open sync folder or the
    // Scratchpad folder is refused, so an export never replaces or adds a library file. Returns an
    // error message, or an empty string.
    Q_INVOKABLE QString exportNoteMarkdown(const QString &body, const QUrl &destination);
    // A file name for the Markdown export of a note titled `title`: characters that file names
    // cannot hold become "_", leading and trailing spaces and dots go, and ".md" follows.
    // An empty result falls back to "Note.md".
    Q_INVOKABLE static QString markdownFileName(const QString &title);
    // Attach file: stores the local file `file`, a dropped file:// URL, as a new resource of the
    // open library. Emits resourceCreated(requestId, {id, title, mime}) or resourceCreateFailed
    // with the same request ID, never before control returns to the event loop. A library that
    // Faristol does not write to, a folder, and a file larger than maxResourceSize are refused.
    // `container` is the note that will link the file, or for a note not saved yet its notebook
    // (see createResource).
    Q_INVOKABLE void attachFile(const QUrl &file, int requestId, const QString &container);
    // Gives the paths of the files that a drag with the FileTransfer portal key `key` carries, as
    // this process can read them, or none.
    using DroppedFileResolver = std::function<QStringList(const QString &key)>;
    // Resolve dropped files (issue #43): the URLs to attach for the URLs `urls` of a file drop and
    // the drag's application/vnd.portal.filetransfer key `key`, or an empty key. In the Flatpak
    // sandbox the dropped host paths do not exist, and the portal gives document-portal paths for
    // the same files. Returns `urls` when the key is empty, or outside the Flatpak when every file:
    // URL names an existing path, so a native drop keeps its host paths. Otherwise it asks the
    // resolver and returns the absolute paths it gives as file URLs, or `urls` when it gives none. The portal ends the transfer with
    // the drag, so the drop handler calls it before it returns.
    Q_INVOKABLE QList<QUrl> resolveDroppedFiles(const QList<QUrl> &urls, const QString &key) const;
    // Replaces the resolver that resolveDroppedFiles asks. An empty resolver restores the default,
    // which calls RetrieveFiles on the FileTransfer portal over the session bus, and gives no paths
    // on a build without D-Bus.
    void setDroppedFileResolver(DroppedFileResolver resolver);
    // Delete unlinked resource: deletes the resource `id` that attachFile stored in the open library
    // since it opened, unless a note links it (see LibrarySource::deleteUnlinkedResource). Emits
    // resourceDeleted(id, deleted), never before control returns to the event loop. Any other
    // resource stays.
    Q_INVOKABLE void deleteUnlinkedResource(const QString &id);
    // Delete pending resource: deletes the resource `id` that attachFile stored in the open library
    // in an earlier session, or earlier in this one, and that Faristol could not delete then
    // (JOPL-0196). The source applies the same guards as deleteUnlinkedResource, so a resource that
    // a note links stays. `note` is the unconfirmed note of the import that stored the resource, as
    // unconfirmedNote gave it then, or empty: while that note exists, the resource stays
    // (JOPL-0201). Emits resourceDeleted(id, deleted) the same way.
    Q_INVOKABLE void deletePendingResource(const QString &id, const QString &note);

Q_SIGNALS:
    void syncFolderChanged();
    // See JoplinServerSource::connectionFailed. `passwordRequired` asks the person for the password.
    void serverConnectionFailed(LibrarySource::WriteStatus status, QString reason, bool passwordRequired);
    // The server accepted the sign-in (see JoplinServerSource::signedIn). Rows from the offline
    // cache can come before it, or without it.
    void serverSignedIn();
    // signOutServer closed the account, but the credential store may still keep its sign-in.
    void serverSignOutFailed(QString reason);
    void serverOfflineChanged();
    void capabilitiesChanged();
    void canTrashChanged();
    void trashRevisionRead(QString requestId, QString revision);
    void trashFinished(QString requestId, QVariantMap result);
    void trashInspected(QString requestId, QVariantMap result);
    void noteMoveFinished(QString requestId, QVariantMap entry);
    void notebookRenameFinished(QString requestId, QVariantMap entry);
    void notebookMoveFinished(QString requestId, QVariantMap entry);
    void notebookCreateFinished(QString id, QString reason, bool unconfirmed);
    void resourceChanged(QString id);
    void resourceCreated(int requestId, QVariantMap resource);
    void resourceCreateFailed(int requestId, QString reason);
    void resourceDeleted(QString id, bool deleted);

private:
    explicit Library(const QString &scratchDirectory, QObject *parent);
    // The absolute path of the imported cover `id`: an "image:" prefix, a canonical UUID, and a
    // regular file in the cover folder that is not a symlink. Empty for any other ID.
    QString coverImagePath(const QString &id) const;
    // Whether the file `path` is in the open sync folder or the Scratchpad folder, or below one.
    bool insideLibraryFolder(const QString &path) const;

    Api *service = nullptr;
    // Empty asks the FileTransfer portal.
    DroppedFileResolver droppedFileResolver;
    // Empty uses the default opener (see setFileManagerOpener).
    FileManagerOpener fileManagerOpener;
    LibraryRows allNotes{notes(), LibraryRows::Filter::None, this};
    LibraryRows allNotebooks{notebooks(), LibraryRows::Filter::None, this};
    LibraryRows shelf{notebooks(), LibraryRows::Filter::Shelf, this};
    LibraryRows contents{notes(), LibraryRows::Filter::Children, this};
    SidebarRows sidebar{&shelf, &contents, this};
    ShelfRows shelfLineRows{&shelf, &contents, this};
    LibraryRows previewShelf{notebooks(), LibraryRows::Filter::Shelf, this};
    LibraryRows previewContents{notes(), LibraryRows::Filter::Children, this};
    ShelfRows previewLineRows{&previewShelf, &previewContents, this};
    FixtureSource fixture;
    SyncFolderSource folder;
    // QtKeychain runs one job at a time in the process, so every server sign-in uses this one
    // store. It outlives `server`, which only points to it.
    std::unique_ptr<JoplinServerCredentials> serverStore;
    JoplinServerSource server;
    // The normalized server URL and the email that connectServer last opened, or empty.
    QString serverAccountUrl;
    QString serverAccountEmail;
    const QString scratchDirectory;
    const QString coverDirectory;
    std::unique_ptr<ScratchpadSource> scratchSource;
    std::unique_ptr<Library> scratchLibrary;
    QString syncFolder;
    bool syncFolderEncrypted = false;
    // Resource entries by resourceKey, and the keys of loads that have not ended.
    QHash<QString, QVariantMap> resources;
    QSet<QString> loadingResources;
    // The session copies of loaded videos and files, one numbered folder each. Removed on exit.
#ifdef Q_OS_LINUX
    QFile attachmentDirLock; // Keep the Flatpak directory locked until attachmentDir is removed.
#endif
    std::unique_ptr<QTemporaryDir> attachmentDir;
    int attachmentCount = 0;
    // Attach requests that the active source has not answered, by request ID.
    QHash<int, LibrarySource *> attaching;
    struct ResourceMutation {
        LibrarySource *source;
        quint64 library;
        std::optional<int> attachment;
        QString deletion;
        MutationDone settled;
    };
    std::optional<ResourceMutation> resourceMutation;
    void finishResourceCreate(LibrarySource *source, int requestId, const QVariantMap &resource, const QString &reason);
    // The resources that attachFile stored, by resourceKey. Only these may be deleted.
    QSet<QString> storedResources;
    // The revision that each moveToTrash request was sent with, by request ID, for this session.
    // The journal ties a key to its revision, and the trash changes the item, so a retry with the
    // same key sends the first revision again.
    QHash<QString, QByteArray> trashRevisions;
    // Why Faristol refuses a trash of `id` before it reads anything, or Confirmed.
    LibrarySource::WriteStatus trashRefusal(const QString &id) const;
    LibrarySource::StillCurrent stillCurrent(quint64 libraryId) const;
    void changeTrash(quint64 libraryId, const QString &requestId, TrashRequest request, const QString &title);
    void finishTrash(const QString &requestId, const TrashRequest &request, const QString &title, const ApiWriteResult &result);
    static QString incompleteInventoryRefusal();
    struct MoveRequest {
        QString id;
        QString notebookId;
        QString title;
    };
    // The note revision that each moveNote request was sent with, by request ID, for this session,
    // as in trashRevisions: the move changes the note's revision.
    QHash<QString, QByteArray> moveRevisions;
    // Why Faristol refuses a move before it reads anything, or Confirmed.
    LibrarySource::WriteStatus moveRefusal(const QString &noteId, const QString &notebookId) const;
    void changeParent(quint64 libraryId, const QString &requestId, MoveRequest request, const QByteArray &ifMatch);
    // Checks that each notebook in `notebookIds` and its ancestors are in the source as the rows show
    // them. Empty IDs are the root. Answers Confirmed or ItemNotFound, or LibraryChanged.
    void verifyNotebookPaths(quint64 libraryId, const QStringList &notebookIds, const std::function<void(LibrarySource::WriteStatus)> &done);
    void finishMove(const QString &requestId, const MoveRequest &request, LibrarySource::WriteStatus status, const QString &reason);
    struct RenameRequest {
        QString id;
        QString title;
    };
    // The notebook revision that each renameNotebook request was sent with, by request ID, for
    // this session, as in moveRevisions.
    QHash<QString, QByteArray> renameRevisions;
    // Why Faristol refuses a rename before it reads anything, or Confirmed.
    LibrarySource::WriteStatus renameRefusal(const QString &notebookId, const QString &title);
    void changeTitle(quint64 libraryId, const QString &requestId, RenameRequest request, const QByteArray &ifMatch);
    void finishRename(const QString &requestId, const RenameRequest &request, LibrarySource::WriteStatus status, const QString &reason);
    struct NotebookMoveRequest {
        QString id;
        // Empty is the top level.
        QString parentId;
        QString title;
    };
    // The notebook revision that each moveNotebook request was sent with, by request ID, for this
    // session, as in moveRevisions.
    QHash<QString, QByteArray> notebookMoveRevisions;
    // OperationInProgress while a trash batch that touches the notebook, its contents or the target is
    // not settled, or Confirmed.
    LibrarySource::WriteStatus notebookMovePending(const QString &notebookId, const QString &parentId) const;
    void changeNotebookParent(quint64 libraryId, const QString &requestId, const NotebookMoveRequest &request, const QByteArray &ifMatch);
    // Checks the paths of `notebookIds`, then the rules of the move on a fresh tree. Answers with the
    // status and the reason of a refusal, or an empty reason where notebookMoveReason applies.
    void verifyNotebookMove(quint64 libraryId,
                            const NotebookMoveRequest &request,
                            const QStringList &notebookIds,
                            const std::function<void(LibrarySource::WriteStatus, const QString &)> &done);
    void finishNotebookMove(const QString &requestId, const NotebookMoveRequest &request, LibrarySource::WriteStatus status, const QString &reason);
    static QVariantMap
    trashInspection(LibrarySource::WriteStatus status, const LibrarySource::NotebookTree &rows, bool notebook, const QString &id, bool sharesEnforced);

    void connectPresentation();
    void attach(LibrarySource *source, RemoteSearch *remote = nullptr);
    // The source of the shown library: the active source, or the sync folder while it opens.
    const LibrarySource *shownSource() const;
    LibrarySource::Capabilities capabilities() const;
    void setSyncFolder(const QString &path, bool encrypted);
    // Names the resource `id` of `source` with the library it belongs to, so two libraries that
    // use the same ID never share an entry.
    QString resourceKey(const LibrarySource *source, const QString &id) const;
    void refuseAttach(int requestId, const QString &reason);
    // Asks the active source to delete the resource `id`, or answers false when `allowed` is false
    // or Faristol cannot write to the open library.
    void deleteResource(const QString &id, const QString &earlierNote, bool allowed);
    void settleResource(LibrarySource *source, const QString &id, const QVariantMap &entry);
    // The resourceChanged entry for a resource loaded into memory.
    QVariantMap readyResource(const QString &id, const QVariantMap &resource);
    // Copies a resource that a source loaded as a file into a session copy on a worker thread,
    // then settles it (JOPL-0184).
    void copyAttachment(LibrarySource *source, const QString &id, const QVariantMap &resource);
    // Makes a new numbered folder for a session copy and returns the copy's path, or an empty string.
    QString attachmentPath(const QString &id, const QString &title, const QString &mime);
    // Writes `data` to a new session copy and returns its path, or an empty string.
    QString writeCopy(const QString &id, const QString &title, const QString &mime, const QByteArray &data);
    // The `type`, `icon`, `size` and `sizeText` of a resource entry.
    static QVariantMap fileDetails(const QString &mime, qint64 size);
    // Makes the session copy at `path` read-only and returns its ready entry.
    static QVariantMap attachmentEntry(const QString &path, const QString &title, const QString &mime);
    static QVariantMap copyFailure(const QString &title);
    // The name of the search index of `source`'s library.
    QString indexName(const LibrarySource *source) const;
};
