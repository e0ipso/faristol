#pragma once
#include "LibraryModel.h"
#include "LibrarySource.h"
#include "SearchIndex.h"
#include <QQueue>

class RemoteSearch;
class ApiCreateJournal;

// The active library's metadata, search and note operations. Hosts choose and open the
// source. All calls and source signals belong to the owning thread's event loop.
class LibraryOperations : public QObject
{
    Q_OBJECT

public:
    // The source and its optional remote search must outlive these operations. Attach before
    // opening the source. Use a distinct indexName for each local library in indexDirectory.
    LibraryOperations(LibrarySource &source,
                      const QString &indexDirectory,
                      const QString &indexName,
                      RemoteSearch *remote = nullptr,
                      QObject *parent = nullptr);
    ~LibraryOperations() override;

    LibrarySource *activeSource() const;
    LibraryModel *notes();
    LibraryModel *notebooks();
    SearchIndex *searchIndex();
    bool loading() const;
    int loadedItems() const;
    int itemCount() const;
    void close();
    // The active source can sync, and it has listed its library.
    bool canSync() const;
    bool syncing() const;
    // Loads the changes that other programs made since the library was read, and applies only the
    // differences to the rows and the search index. A call while a sync runs joins that sync.
    // syncFinished answers, never before control returns to the event loop, unless the library
    // closes or changes first; then nothing answers, and syncing is false at once. While canSync is
    // false, nothing answers either: the call only goes on with a first listing that stopped.
    Q_INVOKABLE void sync();

    // Sets the title, parent and update time that a loaded note has, when its row differs.
    Q_INVOKABLE void updateNoteSummary(const QVariantMap &note);
    // Adds a notebook that a lookup found, after the others, unless the library has it.
    Q_INVOKABLE void addNotebook(const QVariantMap &notebook);
    // Puts a note that the window read, imported or saved into the search index, so search finds
    // what the reader shows. A note without a readable body, or in the trash, leaves the index.
    Q_INVOKABLE void recordNote(const QVariantMap &note);

    Q_INVOKABLE void loadNote(const QString &id, int requestId);
    Q_INVOKABLE void previewNote(const QString &id, int requestId);
    Q_INVOKABLE void loadNotebook(const QString &id, int requestId);
    Q_INVOKABLE void retrySearchLoad();
    Q_INVOKABLE virtual void saveNote(const QString &folder, const QVariantMap &original, const QVariantMap &edits, int requestId = 0);

    struct ApiWriteResult {
        quint64 operationId;
        LibrarySource::WriteStatus status;
        QVariantMap note;
        QByteArray etag;
        QString reason;
        QVariantMap notebookPath{};
        QString sourceParent{};
    };
    using ApiWriteDone = std::function<void(ApiWriteResult)>;
    // Capture the active library before authorizing a request. Pass that identity back when
    // submitting it. The callback receives exactly one result, once the backend has settled.
    // Edits use Joplin field names. The API's notebookId is passed as parent_id.
    quint64 mutationLibraryId() const;
    bool apiMetadataReady() const;
    quint64 updateNoteFromApi(quint64 libraryId,
                              const QString &id,
                              const QByteArray &ifMatch,
                              const QVariantMap &edits,
                              ApiWriteDone done,
                              LibrarySource::NoteAuthorization authorize = {});

    using SnapshotNotePath = std::function<QVariantMap(const QVariantMap &)>;
    using VerifyNoteParents = std::function<void(const QStringList &, std::function<void(LibrarySource::WriteStatus)>)>;
    struct ApiPatchRequest {
        bool notebook;
        QString id;
        QVariantMap edits;
        QByteArray ifMatch;
        LibrarySource::NoteAuthorization authorize;
        QString unlinkResource{};
    };
    void patchFromApi(quint64 libraryId,
                      const QString &clientId,
                      const QByteArray &key,
                      ApiPatchRequest write,
                      VerifyNoteParents verifyParents,
                      SnapshotNotePath snapshotPath,
                      ApiWriteDone done);

    struct TrashRequest {
        bool notebook;
        bool restore;
        QString id;
        std::optional<QString> parent;
        QByteArray ifMatch;
    };
    struct TrashAccess {
        LibrarySource::WriteStatus status;
        QString root;
        bool writable;
    };
    using TrashAuthorization = std::function<TrashAccess()>;
    void changeTrashFromApi(quint64 libraryId,
                            const QString &clientId,
                            const QByteArray &key,
                            TrashRequest request,
                            TrashAuthorization authorize,
                            ApiWriteDone done);
    enum class TrashIntersection {
        Note,
        Notebook,
        Contents,
        Roots,
        ScopedList,
        WriteTree
    };
    LibrarySource::WriteStatus pendingTrash(const QString &root, const QString &id, TrashIntersection intersection) const;

    struct ApiCreateRequest {
        LibrarySource::CreateKind kind;
        // Destination notebook on creates, or the note ID on an upload. Empty means root for a notebook.
        QString target;
        QString title;
        QString markdown;
        QByteArray ifMatch;
        QString mediaType;
        QByteArray fileBytes;
        LibrarySource::StagedResource stagedFile{};
    };
    struct ApiCreateResult {
        quint64 operationId;
        LibrarySource::WriteStatus status;
        QVariantMap item;
        QByteArray etag;
        QByteArray noteEtag;
        QString location;
        QString reason;
        QVariantMap notebookPath{};
    };
    // Use the registration ID returned by authenticateBearer. Authorization must check the
    // request and active grant each time it is called. On a successful replay it must also
    // check current access to the returned item (the resource is scoped through the upload note).
    // An empty item ID asks for authorization of the original request alone.
    using CreateAuthorization = std::function<bool(const QString &itemId)>;
    using CreateNoteAuthorization = std::function<bool(const QVariantMap &note, const QString &resourceId)>;
    using ApiCreateDone = std::function<void(ApiCreateResult)>;
    quint64 createFromApi(quint64 libraryId,
                          const QString &clientId,
                          const QByteArray &key,
                          ApiCreateRequest request,
                          CreateAuthorization authorize,
                          ApiCreateDone done,
                          CreateNoteAuthorization authorizeNote = {},
                          VerifyNoteParents verifyParents = {},
                          SnapshotNotePath snapshotPath = {});
    // Whether the API journal holds a create or patch under the client's idempotency key in the active library.
    // A request with that key replays or resumes it. nullopt when no writable library or journal can answer.
    std::optional<bool> apiKeyRecorded(const QString &clientId, const QByteArray &key);
    Q_INVOKABLE void discardCreateDraft();
    // The ID of the open library's new note whose save was not confirmed, or an empty string.
    // Faristol keeps it with a pending delete, so the retry checks that note again (JOPL-0201).
    Q_INVOKABLE QString unconfirmedNote() const;
    Q_INVOKABLE bool editable(const QVariantMap &note) const;

Q_SIGNALS:
    void sourceChanged();
    void loadingChanged();
    void libraryReady(QVariantList folders, QVariantList notes);
    // The open library has every row now. A library that arrives in parts (JOPL-0211, JOPL-0213)
    // emits libraryReady with its first rows and this once the rest have arrived; any other
    // library emits it right after libraryReady.
    void libraryListed();
    void canSyncChanged();
    void syncingChanged();
    // The sync ended; syncing is already false. `reason` is empty, or why the sync could not load
    // every change. The rows that it could not read again stay. failed does not report it. A
    // Joplin Server account can first report the same reason through Library::serverConnectionFailed,
    // which asks for the password when the session ended.
    void syncFinished(QString reason);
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
    void desktopSaveFinished(int requestId, QVariantMap note, QString reason, bool conflict);
    void apiNoteChanged(QVariantMap note);

protected:
    explicit LibraryOperations(const QString &indexDirectory, QObject *parent);
    // The desktop can watch more than one source. A source becomes active when it
    // begins delivering a library, so a failed connection leaves the previous one open.
    void attachSource(LibrarySource *source, std::function<QString()> indexName, RemoteSearch *remote = nullptr);
    void finishDesktopSave(int requestId, const LibrarySource::WriteResult &result);
    using MutationDone = std::function<void()>;
    using RunMutation = std::function<void(LibrarySource *, LibrarySource::StillCurrent, MutationDone)>;
    void enqueueMutation(quint64 libraryId, RunMutation run, MutationDone dropped);

private:
    class ApiCreate;
    class ApiPatch;
    class ApiTrash;
    std::unique_ptr<ApiCreateJournal> createJournal;
    LibraryModel noteModel{LibraryModel::Kind::Notes, this};
    LibraryModel notebookModel{LibraryModel::Kind::Notebooks, this};
    SearchIndex index;
    LibrarySource *active = nullptr;
    RemoteSearch *activeRemote = nullptr;
    quint64 libraryId = 0;
    QByteArray listedIdentity;
    // The active source has listed every row.
    bool listed = false;
    bool syncRunning = false;
    quint64 nextApiOperation = 0;
    struct Mutation {
        quint64 libraryId;
        RunMutation run;
        MutationDone dropped;
    };
    QQueue<Mutation> mutations;
    bool runningMutation = false;
    bool drainingMutations = false;
    struct LoadProgress {
        bool loading = false;
        int loaded = 0;
        int total = 0;
        bool operator==(const LoadProgress &) const = default;
    } load;

    void activate(LibrarySource *source, RemoteSearch *remote = nullptr);
    void start(LibrarySource *source, RemoteSearch *remote, const QVariantList &folders, const QVariantList &notes);
    // A library that is not listed, or no longer, also ends its sync.
    void setListed(bool value);
    void setSyncing(bool value);
    void reconcileNotes(const QVariantList &updated, const QStringList &removed);
    void openIndex(LibrarySource *source, const QString &name, RemoteSearch *remote, const QVariantList &notes);
    void indexBodies(const QVariantMap &bodies);
    void drainMutations();
    void reconcileSavedNote(const QVariantMap &note, bool fromApi = false);
    void queueNoteWrite(quint64 libraryId, LibrarySource::NoteWrite write, LibrarySource::WriteDone done);
    static QVariantMap indexEntry(const QVariantMap &note);
    template<typename... Args>
    void relay(LibrarySource *source, void (LibrarySource::*from)(Args...), void (LibraryOperations::*to)(Args...));
};
