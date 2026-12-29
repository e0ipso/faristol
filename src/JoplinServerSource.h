#pragma once
#include "JoplinItemCodec.h"
#include "JoplinServerCache.h"
#include "LibrarySource.h"
#include "RequestQueue.h"
#include <QHash>
#include <QNetworkAccessManager>
#include <QSet>
#include <functional>
#include <memory>
#include <optional>

class JoplinServerCredentials;

// A self-hosted Joplin Server account, read as a library over HTTPS.
// docs/research/joplin-server-sync.md is the protocol contract. The server stores the same items
// as a sync folder, so JoplinItemCodec reads them.
//
// open signs in (or uses the session that the credential store keeps), reads info.json, then walks
// the delta feed and downloads each notebook and note item it lists; refresh walks on from the
// last cursor. Note bodies and attachment files are read when the reader opens them.
//
// With a cache folder, JoplinServerCache keeps each account's library. open shows the cached
// library first: at once with a kept session, and with a password only after the server accepts
// it or cannot be reached. While the server cannot be reached (no answer or 5xx), a listed library
// with a cache stays open and offline() is true, instead of connectionFailed.
//
// A refused session (401 or 403) signs in again once with the kept password and repeats the
// request; without one it reports AuthenticationRequired and passwordRequired.
//
// Every write goes through writeItem (JoplinServerWrites.cpp): check info.json, read the item and
// compare it with the loaded version, upload, read back and compare the parsed item. Only then is
// it Confirmed. The server has no conditional upload, so another client can still write between
// the read and the upload, as with Joplin itself. Writes never queue offline: they fail with
// BackendUnavailable.
//
// Nothing here logs the password or the session, no message contains either, and the cache
// stores neither.
class JoplinServerSource : public LibrarySource
{
    Q_OBJECT
public:
    explicit JoplinServerSource(QObject *parent = nullptr);
    ~JoplinServerSource() override;

    // Not owned: the store must outlive the source, or be replaced first. Without a store, open
    // needs a password and saves nothing.
    void setCredentialStore(JoplinServerCredentials *store);
    // One subfolder for each account. An empty folder, the default, turns the cache off. Takes
    // effect at the next open.
    void setCacheDirectory(const QString &directory);
    QString cacheDirectory() const;
    // Deletes the cache of the account `digest`, as when the person signs out of it. Closes the
    // account first when it is the open one.
    void removeCachedAccount(const QByteArray &digest);

    // Why open refuses the account before it sends a request, or an empty string.
    static QString accountProblem(const QString &serverUrl, const QString &email);
    // SHA-256 hex digest of the normalized server URL and the trimmed email, so the cache folder
    // and the API journal hold no email. Empty when joplinServerUrlProblem refuses the URL.
    static QByteArray accountDigest(const QString &serverUrl, const QString &email);
    // The mutationIdentity of the account `digest`, or empty for an empty digest.
    static QByteArray accountIdentity(const QByteArray &digest);

    // Closes the open account and opens this one. With a password, it signs in and gives the
    // session and the password to the store; without one, it uses the kept session. Returns
    // accountProblem, and then sends nothing and emits nothing. Otherwise every signal comes after
    // control returns to the event loop.
    QString open(const QString &serverUrl, const QString &email, const QString &password = QString());
    // Walks the delta from the last cursor; a cursor that the server no longer knows walks from the
    // start and removes the rows that are gone. Does nothing until a library has started. A refresh
    // during a walk runs when that walk ends.
    void refresh();
    // Signs in again with `password`, as open does, but keeps the library and its cursor. Returns
    // false, and sends nothing, while no library has started, while connecting, or for an empty
    // password.
    bool signInAgain(const QString &password);
    // Emits loadProgress(false) when it drops a load that has started.
    void close();

    // Faristol reads the plain items of such a library and never writes to it.
    bool endToEndEncrypted() const;
    // Ask the person for the password and call open with it.
    bool passwordRequired() const;
    bool offline() const;

    void loadNote(QString id, int requestId) override;
    void previewNote(QString id, int requestId) override;
    void loadNotebook(QString id, int requestId) override;
    void retrySearchLoad() override;
    void saveNote(QString folder, QVariantMap original, QVariantMap edits) override;
    // A note that changed or moved on the server since Faristol loaded it answers StaleRevision.
    // A write from the API checks `write.ifMatch` instead, and may move the note.
    void writeNote(NoteWrite write, StillCurrent current, WriteDone done) override;
    void readNoteForWrite(const QString &id, StillCurrent current, WriteDone done) override;
    void readNotebookForWrite(const QString &id, StillCurrent current, WriteDone done) override;
    // Answer after a delta walk that starts after the call. While the library holds an item that
    // the walks could not read, both answer BackendUnavailable, as a sync folder does.
    void readNotebookTree(StillCurrent current, NotebookTreeDone done) override;
    void readTrashTree(StillCurrent current, NotebookTreeDone done) override;
    // Answers after a delta walk that starts after the call. An item that the walk cannot read gives
    // the reason too, and the walk still applies the others.
    void syncLibrary(ShownRows shown, StillCurrent current, SyncDone done) override;
    void resumeListing() override;
    void readTrashItem(bool notebook, const QString &id, StillCurrent current, WriteDone done) override;
    // readTrashItem, with ReadOnly for an encrypted or locked item.
    void readTrashMember(bool notebook, const QString &id, StillCurrent current, WriteDone done) override;
    void writeTrashItem(const TrashStep &step, StillCurrent current, WriteDone done) override;
    WriteStatus trashWriteStatus() const override;
    void writeNotebook(const QString &id, const QVariantMap &edits, const QByteArray &ifMatch, StillCurrent current, WriteDone done) override;
    // An attachment uploads .resource/<id>, then <id>.md, as createResource does. A file or an item
    // that the server holds already must match the plan. `confirmOnly` uploads nothing.
    void writePlannedCreate(PlannedCreate plan, bool confirmOnly, StillCurrent current, WriteDone done) override;
    void verifyApiNotebookPath(NotebookPath path, StillCurrent current, PathVerified done) override;
    // An encrypted or locked resource is ItemNotFound, as in a sync folder.
    void readApiAttachment(const QString &id, bool download, StillCurrent current, AttachmentDone done) override;
    bool supportsApiWrites() const override;
    Kind kind() const override;
    Capabilities capabilities() const override;
    QByteArray mutationIdentity() const override;
    void discardCreateDraft() override;
    QString unconfirmedNote() const override;
    bool editable(const QVariantMap &note) const override;
    void loadResource(QString id) override;
    // A planned attachment with a new ID (see writePlannedCreate).
    void createResource(QByteArray data, QVariantMap file, int requestId) override;
    // Always answers false: showing that no note links the resource would need every note body.
    void deleteUnlinkedResource(QString id, QString earlierNote) override;

    static constexpr int maxRequests = 4;

Q_SIGNALS:
    // `status` is AuthenticationRequired for a refused sign-in or session (see passwordRequired),
    // BackendUnavailable for a server that cannot be reached or fails, and InvalidRequest for an
    // unsupported sync target. The request that met the problem also reports it.
    void connectionFailed(LibrarySource::WriteStatus status, QString reason);
    void offlineChanged();
    // The server accepted the sign-in and info.json shows a supported sync target. Comes again
    // after each new connection, as when a refresh ends the offline state.
    void signedIn();

protected:
    static QVariantList shownFolders(const QHash<QString, QVariantMap> &folders);
    static QVariantList shownNotes(const QHash<QString, QVariantMap> &notes, bool canWrite, bool sharesEnforced);
    // The search entry of a reader row, with its stamp, or empty without a body or in the trash.
    static QVariantMap bodyEntry(const QVariantMap &row);

private:
    struct Account {
        // Normalized, with no trailing slash.
        QString serverUrl;
        QString email;
        // The session id from POST api/sessions, sent as X-API-AUTH.
        QString token;
        // Set only while the store keeps the password too, so an expired session can renew once.
        QString password;
    };
    struct Request;
    struct Reply;
    struct Problem;
    struct Walk;
    struct Page;
    struct PendingWrite;
    struct ItemWrite;
    struct Download;
    using ReplyDone = std::function<void(const Reply &)>;
    using ProblemDone = std::function<void(const Problem &)>;
    // Goes on with a write when it gets nothing, or ends it with the answer it gets.
    using WriteNext = std::function<void(std::optional<WriteResult>)>;

    void send(const Request &request, bool withSession, ReplyDone finished);
    // Sends `request` with the session and renews a refused session once. `done` gets a 2xx reply,
    // `failed` anything else. Neither runs after close or open.
    void call(Request request, ReplyDone done, ProblemDone failed);
    QNetworkRequest networkRequest(const Request &request, bool withSession) const;
    void sessionRefused(Request request, ReplyDone done, ProblemDone failed);
    void signIn(const QString &password, std::function<void()> signedIn, ProblemDone failed);
    // Only a password that the store keeps in the keyring stays in memory to renew a session.
    void saveSession();
    Problem problemFor(const Reply &reply) const;
    Problem sessionProblem();
    Problem passwordProblem();
    // Emits connectionFailed once until a request succeeds again.
    void connectionProblem(const Problem &problem);

    void connectAccount();
    void loadInfo();
    void linkedWalk();
    // Shows the cached library, then calls `then` unless the account changes first. Calls `then`
    // at once when the cache is off or the library has started.
    void showCache(std::function<void()> then);
    void showCachedLibrary(JoplinServerCache::Library library, QVariantList folderRows, QVariantList noteRows);
    void loadCachedBodies();
    // Stores `batch` with the whole library.
    void saveToCache(JoplinServerCache::Batch batch);
    // Returns true when the problem turned offline on; then nothing else reports it.
    bool goOffline(const Problem &problem);
    void setOffline(bool value);
    QByteArray accountDigest() const;
    void startWalk(bool initial, bool fromStart);
    void walkPage(const std::shared_ptr<Walk> &walk);
    void downloadItems(const std::shared_ptr<Walk> &walk, const std::shared_ptr<Page> &page);
    void applyPage(const std::shared_ptr<Walk> &walk, const std::shared_ptr<Page> &page);
    // Applies one item and adds its row, or its ID when it no longer shows. `keepBody` keeps the
    // note's search entry in `bodies`; otherwise it comes from the cache later.
    void applyItem(const QString &id, const JoplinItemCodec::Item &item, bool keepBody, QVariantList &folderRows, QVariantList &noteRows, QStringList &removed);
    // Returns whether the item showed.
    bool forgetItem(const QString &id);
    void finishWalk(const std::shared_ptr<Walk> &walk);
    void walkFailed(const std::shared_ptr<Walk> &walk, const Problem &problem);
    void failLoad(const Problem &problem);
    // Calls `done` once a delta walk that starts after this call ends, with nothing, or with the
    // problem that stopped it. close answers LibraryChanged. A `sync` waiter reports the problem
    // itself, so failed does not, and it gets the items that the walk skipped as a problem too.
    void afterNextWalk(std::function<void(const Problem *)> done, bool sync = false);
    // Whether a sync waits for a walk up to `walk`.
    bool syncWaits(quint64 walk) const;
    // Answers every waiter with `problem`.
    void failWalkWaiters(const Problem &problem);
    // Answers the waiters of the walks up to `walk`. `skipped` tells a sync about the items that the
    // walk could not read, or is empty.
    void finishWalkWaiters(quint64 walk, const QString &skipped);
    void readServerTree(bool includeTrash, StillCurrent current, NotebookTreeDone done);
    qint64 knownTime(const QString &id) const;

    // `found` is false when the server has no item <id>.md. `item` is empty then, and when the
    // content is not a valid item. `content` is the raw item.
    using ItemDone = std::function<void(std::optional<JoplinItemCodec::Item> item, bool found, const QByteArray &content)>;
    void fetchItem(const QString &id, ItemDone done, ProblemDone failed);
    void readNote(const QString &id, std::function<void(QVariantMap)> loaded, std::function<void(QString)> failed);
    void fetchNote(const QString &id, std::function<void(QVariantMap)> loaded, std::function<void(QString)> failed, bool fromCache);
    void readCachedNote(const QString &id, std::function<void(QVariantMap)> loaded, std::function<void()> missing);
    void fetchResource(const QString &id, bool fromCache);
    void readBlob(const QString &id, const QVariantMap &fields, const QByteArray &item, bool fromCache);
    static std::shared_ptr<Download> streamDownload(Request &request);
    void downloadAttachment(const QString &id,
                            QVariantMap metadata,
                            qint64 limit,
                            StillCurrent current,
                            const std::shared_ptr<PendingWrite> &pending,
                            const std::shared_ptr<std::unique_ptr<QFile>> &file);
    void readCachedResource(const QString &id, std::function<void()> missing);
    // `fromCache` reads the cache when the server cannot be reached.
    void resourceProblem(const QString &id, const QString &title, const Problem &problem, bool fromCache);
    QVariantMap forReader(QVariantMap note) const;
    bool writable() const;

    // The writes (JoplinServerWrites.cpp).
    // close drops the requests of every write that runs, so it answers them itself
    // (abandonWrites): each write answers exactly once.
    std::shared_ptr<PendingWrite> startWrite(WriteDone done);
    void finishWrite(const std::shared_ptr<PendingWrite> &pending, WriteResult result);
    // Answers after control returns to the event loop: WriteUnconfirmed when an upload was sent,
    // LibraryChanged otherwise.
    void abandonWrites();
    std::optional<WriteResult> writeRefusal() const;
    void writeItem(const std::shared_ptr<ItemWrite> &write);
    void uploadItem(const std::shared_ptr<ItemWrite> &write, const QByteArray &content);
    void confirmItem(const std::shared_ptr<ItemWrite> &write, const JoplinItemCodec::Item &planned);
    WriteResult acceptItem(const QString &id, const JoplinItemCodec::Item &item, const QByteArray &content);
    void checkTarget(WriteNext next);
    // InvalidParent unless the notebook exists and takes new items. `notebookWrite` also refuses a
    // notebook with is_shared or is_locked set. When the check passes, `shareId` is the notebook's
    // share_id, which a new item in it takes.
    void checkParentShare(const QString &id, bool notebookWrite, std::shared_ptr<QString> shareId, WriteNext next);
    // A non-empty `shareId` goes in the share_id query. Only a resource blob sends it: the server
    // reads the share of an <id>.md item from its content, and a blob has no properties.
    void upload(const QString &name, const QByteArray &content, const QString &shareId, std::function<void()> stored, ProblemDone failed);
    void uploadBlob(const QString &name, const QByteArray &data, const QString &shareId, const QString &unconfirmed, WriteNext next);
    WriteResult readFailure(const Problem &problem);
    // A refused session is BackendSignInRequired: the account needs a new sign-in, and the caller
    // of the API has done nothing wrong.
    static WriteStatus resultStatus(const Problem &problem);
    void verifyPathFrom(NotebookPath path, StillCurrent current, const std::shared_ptr<PendingWrite> &pending);
    // The server stored nothing after a refusal; after no answer or a server failure, it may have.
    WriteResult uploadFailure(const Problem &problem, const QString &unconfirmed);
    void reportProblem(const Problem &problem);
    void readForWrite(const QString &id, int type, bool live, StillCurrent current, WriteDone done);
    void createNote(const QString &folder, const QString &title, const QString &body, StillCurrent current, WriteDone done);
    void updateNote(const NoteWrite &write, StillCurrent current, WriteDone done);
    void createPlannedResource(const PlannedCreate &plan, bool confirmOnly, StillCurrent current, WriteDone done);
    // Sets `shareId` to the share_id of the note or notebook `id`, which an attachment of a note in
    // it takes. An empty `id` leaves it empty. ItemNotFound when the server has no such note or notebook.
    void readContainerShare(const QString &id, std::shared_ptr<QString> shareId, WriteNext next);
    // A missing file is uploaded only when neither `confirmOnly` nor `itemFound` is set. `shareId`
    // is the share_id of the resource.
    void storePlannedBlob(const PlannedCreate &plan,
                          const QString &shareId,
                          bool confirmOnly,
                          bool itemFound,
                          const std::shared_ptr<PendingWrite> &pending,
                          WriteNext next);

    JoplinServerCache cache;
    QNetworkAccessManager network;
    RequestQueue requests{network, maxRequests};
    JoplinServerCredentials *store = nullptr;
    // Each open and close starts a new generation. Answers of an older one are dropped.
    quint64 generation = 0;
    Account account;
    bool needsPassword = false;
    // connectionFailed was emitted, and no request has succeeded since.
    bool reported = false;
    bool encrypted = false;
    // libraryStarted was emitted for this account.
    bool started = false;
    // libraryListed was emitted for this account, from the cache or after the first walk.
    bool listed = false;
    // The session works and info.json was checked since open; until then refresh connects again.
    bool linked = false;
    bool connecting = false;
    bool isOffline = false;
    // The cursor after the last delta page that the library applied.
    QString cursor;
    std::shared_ptr<Walk> walking;
    bool refreshAgain = false;
    quint64 walksStarted = 0;
    struct WalkWaiter {
        // The number of the walk that the waiter wants, or a later one.
        quint64 walk;
        std::function<void(const Problem *)> done;
        bool sync;
    };
    QList<WalkWaiter> walkWaiters;
    // Items that the walks found but could not read; their rows stay as they were.
    QSet<QString> unreadable;
    // Notebook rows and note metadata (no bodies), and the update time of every other item.
    QHash<QString, QVariantMap> folders;
    QHash<QString, QVariantMap> notes;
    QHash<QString, qint64> otherItems;
    // The search entries that the current walk downloaded and has not emitted yet.
    QVariantMap bodies;
    QList<std::shared_ptr<PendingWrite>> pendingWrites;
    // The ID of a new note whose save was not confirmed, so a retry writes the same note.
    QString unconfirmedCreate;
};
