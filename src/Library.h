#pragma once
#include "FixtureSource.h"
#include "LibraryModel.h"
#include "LibraryRows.h"
#include "ScratchpadSource.h"
#include "SearchIndex.h"
#include "ShelfRows.h"
#include "SidebarRows.h"
#include "SyncFolderSource.h"
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>
#include <memory>

class Api;

// The one object QML uses for the shown library. It routes every operation to the active
// source and passes on that source's signals. A source becomes active when it emits
// libraryReady. Failures from any source are passed on, so a failed connection is reported
// while the previous library stays open. The sync folder source also reports through failed
// how many files it skipped.
//
// Library also holds the open library's rows (JOPL-0210). The notes and notebooks models are the
// single source of rows for every view: Library fills them when a library is ready and updates
// single rows after a save, a reconcile or a notebook lookup. The row views sort and filter them
// for the window, which sets their `order` and `parentId`.
class Library : public QObject
{
    Q_OBJECT
    // "none", "folder", "service" or "fixture".
    Q_PROPERTY(QString source READ source NOTIFY sourceChanged)
    // The open sync folder uses end-to-end encryption, so Folio must not write to it.
    Q_PROPERTY(bool syncFolderReadOnly READ syncFolderReadOnly NOTIFY syncFolderChanged)
    // A source is reading its library in the background (the sync folder, JOPL-0155). It stays
    // true until that library is ready or another library replaces it.
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    // How many items the read has done, and of how many; itemCount is 0 while it is not known.
    Q_PROPERTY(int loadedItems READ loadedItems NOTIFY loadingChanged)
    Q_PROPERTY(int itemCount READ itemCount NOTIFY loadingChanged)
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
    // folders' metadata caches (JOPL-0211); empty means the "search" and "library" folders in
    // Folio's cache folder.
    explicit Library(Api *service, QObject *parent = nullptr, const QString &indexDirectory = QString());

    QString source() const;
    bool syncFolderReadOnly() const;
    bool loading() const;
    int loadedItems() const;
    int itemCount() const;
    LibraryModel *notes();
    LibraryModel *notebooks();
    LibraryRows *noteRows();
    LibraryRows *notebookRows();
    LibraryRows *shelfRows();
    LibraryRows *contentRows();
    SidebarRows *sidebarRows();
    ShelfRows *shelfLines();
    ShelfRows *previewLines();
    SearchIndex *searchIndex();
    Library *scratchpad();
    Q_INVOKABLE QString openScratchpad();
    Q_INVOKABLE QString deleteScratchNote(const QVariantMap &note);

    // Sets the title, parent and update time that a loaded note has, when its row differs.
    Q_INVOKABLE void updateNoteSummary(const QVariantMap &note);
    // Adds a notebook that a lookup found, after the others, unless the library has it.
    Q_INVOKABLE void addNotebook(const QVariantMap &notebook);
    // Puts a note that the window read, imported or saved into the search index, so search finds
    // what the reader shows. A note without a readable body, or in the trash, leaves the index.
    Q_INVOKABLE void recordNote(const QVariantMap &note);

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
    // Returns why Folio cannot open it, or an empty string. The folder is checked again before
    // every save.
    Q_INVOKABLE QString openSyncFolder(const QString &path);

    Q_INVOKABLE void loadNote(const QString &id, int requestId);
    Q_INVOKABLE void previewNote(const QString &id, int requestId);
    Q_INVOKABLE void loadNotebook(const QString &id, int requestId);
    Q_INVOKABLE void retrySearchLoad();
    Q_INVOKABLE void saveNote(const QString &folder, const QVariantMap &original, const QVariantMap &edits);
    Q_INVOKABLE void discardCreateDraft();
    // The ID of the open library's new note whose save was not confirmed, or an empty string.
    // Folio keeps it with a pending delete, so the retry checks that note again (JOPL-0201).
    Q_INVOKABLE QString unconfirmedNote() const;
    Q_INVOKABLE bool editable(const QVariantMap &note) const;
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
    // Attach file: stores the local file `file`, a dropped file:// URL, as a new resource of the
    // open library. Emits resourceCreated(requestId, {id, title, mime}) or resourceCreateFailed
    // with the same request ID, never before control returns to the event loop. A library that
    // Folio does not write to, a folder, and a file larger than maxResourceSize are refused.
    Q_INVOKABLE void attachFile(const QUrl &file, int requestId);
    // Delete unlinked resource: deletes the resource `id` that attachFile stored in the open library
    // since it opened, unless a note links it (see LibrarySource::deleteUnlinkedResource). Emits
    // resourceDeleted(id, deleted), never before control returns to the event loop. Any other
    // resource stays.
    Q_INVOKABLE void deleteUnlinkedResource(const QString &id);
    // Delete pending resource: deletes the resource `id` that attachFile stored in the open library
    // in an earlier session, or earlier in this one, and that Folio could not delete then
    // (JOPL-0196). The source applies the same guards as deleteUnlinkedResource, so a resource that
    // a note links stays. `note` is the unconfirmed note of the import that stored the resource, as
    // unconfirmedNote gave it then, or empty: while that note exists, the resource stays
    // (JOPL-0201). Emits resourceDeleted(id, deleted) the same way.
    Q_INVOKABLE void deletePendingResource(const QString &id, const QString &note);

Q_SIGNALS:
    void sourceChanged();
    void syncFolderChanged();
    void loadingChanged();
    void libraryReady(QVariantList folders, QVariantList notes);
    // The open library has every row now. A library that arrives in parts (JOPL-0211, JOPL-0213)
    // emits libraryReady with its first rows and this once the rest have arrived; any other
    // library emits it right after libraryReady.
    void libraryListed();
    // The bodies that the active source read for the search index (see LibrarySource). The
    // window does not keep them (JOPL-0209); a source skips the notes the index holds unchanged.
    void searchBodiesReady(QVariantMap bodies);
    void searchNotesReconciled(QVariantList updated, QStringList removed);
    void searchLoadFinished(bool complete);
    void noteReady(int requestId, QVariantMap note);
    void noteOpenFailed(int requestId, QString reason);
    void notePreviewReady(int requestId, QVariantMap note);
    void notePreviewFailed(int requestId, QString reason);
    void notebookResolved(int requestId, QVariantMap notebook, QString reason);
    void saved(QVariantMap note);
    void saveConflict(QString reason);
    void failed(QString reason);
    void resourceChanged(QString id);
    void resourceCreated(int requestId, QVariantMap resource);
    void resourceCreateFailed(int requestId, QString reason);
    void resourceDeleted(QString id, bool deleted);

private:
    explicit Library(const QString &scratchDirectory, QObject *parent);

    Api *service = nullptr;
    // Declared before the sources, so the views outlive the sources' signals.
    LibraryModel noteModel{LibraryModel::Kind::Notes, this};
    LibraryModel notebookModel{LibraryModel::Kind::Notebooks, this};
    LibraryRows allNotes{&noteModel, LibraryRows::Filter::None, this};
    LibraryRows allNotebooks{&notebookModel, LibraryRows::Filter::None, this};
    LibraryRows shelf{&notebookModel, LibraryRows::Filter::Shelf, this};
    LibraryRows contents{&noteModel, LibraryRows::Filter::Children, this};
    SidebarRows sidebar{&shelf, &contents, this};
    ShelfRows shelfLineRows{&shelf, &contents, this};
    LibraryRows previewShelf{&notebookModel, LibraryRows::Filter::Shelf, this};
    LibraryRows previewContents{&noteModel, LibraryRows::Filter::Children, this};
    ShelfRows previewLineRows{&previewShelf, &previewContents, this};
    SearchIndex index;
    FixtureSource fixture;
    SyncFolderSource folder;
    const QString scratchDirectory;
    std::unique_ptr<ScratchpadSource> scratchSource;
    std::unique_ptr<Library> scratchLibrary;
    LibrarySource *active = nullptr;
    QString syncFolder;
    bool syncFolderEncrypted = false;
    struct LoadProgress {
        bool loading = false;
        int loaded = 0;
        int total = 0;
        bool operator==(const LoadProgress &) const = default;
    } load;
    // Resource entries by resourceKey, and the keys of loads that have not ended.
    QHash<QString, QVariantMap> resources;
    QSet<QString> loadingResources;
    // The session copies of loaded videos and files, one numbered folder each. Removed on exit.
    std::unique_ptr<QTemporaryDir> attachmentDir;
    int attachmentCount = 0;
    // Attach requests that the active source has not answered, by request ID.
    QHash<int, LibrarySource *> attaching;
    // The resources that attachFile stored, by resourceKey. Only these may be deleted.
    QSet<QString> storedResources;

    void attach(LibrarySource *source);
    void activate(LibrarySource *source);
    // Makes `source` the active library with these rows.
    void start(LibrarySource *source, const QVariantList &folders, const QVariantList &notes);
    void setSyncFolder(const QString &path, bool encrypted);
    // Names the resource `id` of `source` with the library it belongs to, so two libraries that
    // use the same ID never share an entry.
    QString resourceKey(const LibrarySource *source, const QString &id) const;
    void refuseAttach(int requestId, const QString &reason);
    // Asks the active source to delete the resource `id`, or answers false when `allowed` is false
    // or Folio cannot write to the open library.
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
    // Applies a reconcile of the search load to the note rows, as the window did before.
    void reconcileNotes(const QVariantList &updated, const QStringList &removed);
    // Opens the search index of the library that `source` has just listed with `notes`.
    void openIndex(LibrarySource *source, const QVariantList &notes);
    // The name of the search index of `source`'s library.
    QString indexName(const LibrarySource *source) const;
    // Adds searchBodiesReady entries to the search index, with the titles of their rows.
    void indexBodies(const QVariantMap &bodies);
    // The search index entry of a note as the reader gets it, or an empty map when its body is not
    // readable.
    static QVariantMap indexEntry(const QVariantMap &note);
    template<typename... Args>
    void relay(LibrarySource *source, void (LibrarySource::*from)(Args...), void (Library::*to)(Args...));
};
