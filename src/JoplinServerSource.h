#pragma once
#include "JoplinItemCodec.h"
#include "JoplinServerCache.h"
#include "LibrarySource.h"
#include "RequestQueue.h"
#include <QElapsedTimer>
#include <QHash>
#include <QNetworkAccessManager>
#include <functional>
#include <memory>
#include <optional>

class JoplinServerCredentials;

// A self-hosted Joplin Server account, read as a library over HTTPS.
// docs/research/joplin-server-sync.md is the protocol contract. The server stores the same items
// as a sync folder, so JoplinItemCodec reads them and the rows have the sync folder's fields.
//
// open signs in with POST api/sessions, or uses the session that the credential store keeps, then
// reads info.json and walks the delta feed from its start, as Joplin's first sync does. It
// downloads each notebook and note item that the delta lists. libraryStarted shows the rows of the
// first delta page, libraryChanged adds the rows of each later page, loadProgress reports the
// read, and libraryListed follows the last page. refresh walks the delta again from the cursor of
// the last walk and applies the creates, updates and deletes. A note body and an attachment's file
// are read from the server when the reader opens them.
//
// With a cache folder (setCacheDirectory), JoplinServerCache keeps the library of each account:
// the metadata and the cursor, the raw note items, and the resources that the reader loaded. The
// walks write it after each delta page, and the notes and resources that the reader opens go into
// it too. open shows the cached library (libraryStarted, then libraryListed), gives the search
// index the cached bodies that it does not hold, then walks the delta from the cached cursor.
// With the kept session, the cached library shows at once. With a password, it shows only once
// the server accepts the password, or cannot be reached: a refused password shows none of it.
// While the server cannot be reached (no answer, or 5xx), a listed library with a cache stays
// open: offline turns true, and notes, resources and search read from the cache, instead of
// connectionFailed and failed. The first request that succeeds turns offline false; refresh tries
// to reach the server again. Without a cache, an unreachable server fails as before.
//
// Every request sends X-API-MIN-VERSION and, after the sign-in, the session in X-API-AUTH. When
// the server refuses the session (401 or 403), the source signs in again once with the password
// that the store keeps, then repeats the request. Without a kept password it reports
// AuthenticationRequired and passwordRequired. At most maxRequests requests run at once.
//
// Every write goes through one routine (writeItem in JoplinServerWrites.cpp). It reads info.json
// and refuses a target that a sync folder would refuse, reads the item as the server has it now and
// compares it with the version that Faristol loaded, uploads the new item, then reads it back and
// compares the parsed item with the one it uploaded. Only then does the write answer Confirmed, and
// the library and the cache take the item. The server has no conditional upload, so another client
// can still write between that read and the upload, as with Joplin itself. A write never waits for
// the server: while it cannot be reached, the write fails with BackendUnavailable and nothing is
// kept to send later. capabilities() declares note saves; notebook writes and the Trash wait for
// the API writes (supportsApiWrites), which this version does not offer.
// Nothing here logs the password or the session, no message contains either, and the cache
// stores neither.
class JoplinServerSource : public LibrarySource
{
    Q_OBJECT
public:
    explicit JoplinServerSource(QObject *parent = nullptr);
    ~JoplinServerSource() override;

    // The store of the Joplin Server sign-ins. The source does not own it. It must outlive the
    // source, or be replaced first. Without a store, open needs a password and saves nothing.
    void setCredentialStore(JoplinServerCredentials *store);
    // The folder of the offline caches (JoplinServerCache), one subfolder for each account. An
    // empty folder, the default, turns the cache off. Takes effect at the next open.
    void setCacheDirectory(const QString &directory);
    // The cache folder of the open account, or an empty string while no account is open or the
    // cache is off.
    QString cacheDirectory() const;
    // Deletes the offline cache of the account `digest` (see accountDigest), as when the person
    // signs out of it (JoplinServerCache::removeAccount). Closes the account first when it is the
    // open one.
    void removeCachedAccount(const QByteArray &digest);

    // Why open refuses the account before it sends a request, or an empty string: the server URL
    // fails joplinServerUrlProblem (for example plain http:// to another computer), or the email
    // is empty.
    static QString accountProblem(const QString &serverUrl, const QString &email);
    // The account digest of the account `email` on the server `serverUrl`: the SHA-256 hex digest
    // of the normalized server URL and the trimmed email. It names the account's cache folder and
    // is part of mutationIdentity. Empty when joplinServerUrlProblem refuses the URL.
    static QByteArray accountDigest(const QString &serverUrl, const QString &email);
    // The mutationIdentity of the account with the digest `digest`, or empty for an empty digest.
    static QByteArray accountIdentity(const QByteArray &digest);

    // Closes the open account and opens the account `email` on the server `serverUrl`. With a
    // password, it signs in and gives the session and the password to the store. Without one, it
    // uses the session that the store keeps for the account. Returns accountProblem, and then
    // sends no request and emits nothing. Otherwise every signal comes after control returns to
    // the event loop: the library signals, or failed and connectionFailed.
    QString open(const QString &serverUrl, const QString &email, const QString &password = QString());
    // Walks the delta from the cursor of the last walk and applies the creates, updates and
    // deletes through libraryChanged and searchBodiesReady. When the server no longer knows the
    // cursor, it walks the delta from the start and removes the rows that are gone. Does nothing
    // until a library has started. A refresh during a walk runs when that walk ends.
    void refresh();
    // Forgets the account and the library, and drops the answers of every request. Emits
    // loadProgress(false) when it drops a load that has started.
    void close();

    // info.json says that end-to-end encryption is on. Faristol reads the plain items and never
    // writes to such a library.
    bool endToEndEncrypted() const;
    // The server refused the sign-in, or refused the session while no password is kept for the
    // account. Ask the person for the password and call open with it.
    bool passwordRequired() const;
    // The library shows the offline cache because the server cannot be reached.
    bool offline() const;

    void loadNote(QString id, int requestId) override;
    void previewNote(QString id, int requestId) override;
    void loadNotebook(QString id, int requestId) override;
    void retrySearchLoad() override;
    void saveNote(QString folder, QVariantMap original, QVariantMap edits) override;
    // Saves a note from the editor, or creates one when `write.original` is empty, as
    // SyncFolderSource does. A note that changed or moved on the server since Faristol loaded it
    // answers StaleRevision, and nothing is uploaded. A write from the API (`fromApi`) is refused
    // with ReadOnly: this version offers no API writes.
    void writeNote(NoteWrite write, StillCurrent current, WriteDone done) override;
    void readNoteForWrite(const QString &id, StillCurrent current, WriteDone done) override;
    void readNotebookForWrite(const QString &id, StillCurrent current, WriteDone done) override;
    void readTrashItem(bool notebook, const QString &id, StillCurrent current, WriteDone done) override;
    // Sets the deleted time and the parent of a step, after its `before` proof matches the item on
    // the server, as SyncFolderSource does.
    void writeTrashItem(const TrashStep &step, StillCurrent current, WriteDone done) override;
    WriteStatus trashWriteStatus() const override;
    // Renames or moves a notebook whose revision (noteETag of its fields) is still `ifMatch`.
    void writeNotebook(const QString &id, const QVariantMap &edits, const QByteArray &ifMatch, StillCurrent current, WriteDone done) override;
    // Creates a planned notebook or note, or confirms the one that an earlier try stored. Refuses an
    // attachment: this version uploads files only through createResource.
    void writePlannedCreate(PlannedCreate plan, bool confirmOnly, StillCurrent current, WriteDone done) override;
    Kind kind() const override;
    // Note saves, unless the library uses end-to-end encryption. The notes carry real Joplin IDs,
    // so Joplin Desktop can open them.
    Capabilities capabilities() const override;
    // "joplin-server:" and a SHA-256 digest of the normalized server URL and the email, or empty
    // while no account is open. It stays the same for the same account across sessions.
    QByteArray mutationIdentity() const override;
    void discardCreateDraft() override;
    QString unconfirmedNote() const override;
    bool editable(const QVariantMap &note) const override;
    // Reads the resource item <id>.md, then its file .resource/<id>.
    void loadResource(QString id) override;
    // Uploads the file as .resource/<id>, then the resource item <id>.md, as Joplin does, and reads
    // both back. A failure deletes what the upload stored, the item first.
    void createResource(QByteArray data, QVariantMap file, int requestId) override;
    // Keeps the resource: answers false. This version never deletes from the server.
    void deleteUnlinkedResource(QString id, QString earlierNote) override;

    // The most requests that run at once.
    static constexpr int maxRequests = 4;

Q_SIGNALS:
    // The account cannot be used now. `status` is AuthenticationRequired when the server refused
    // the sign-in or the session (see passwordRequired), BackendUnavailable when the server cannot
    // be reached or fails, and InvalidRequest when the account is not a Joplin sync target that
    // Faristol supports. The same text also comes through failed, noteOpenFailed or resourceFailed
    // for the request that met the problem.
    void connectionFailed(LibrarySource::WriteStatus status, QString reason);
    // offline changed.
    void offlineChanged();
    // The server accepted the password or the kept session of the open account, and info.json
    // shows a sync target that Faristol reads. A library that showed from the cache, or that
    // opened offline, has no confirmed sign-in until then. Comes again after each new connection,
    // as when a refresh ends the offline state.
    void signedIn();

protected:
    void listFolders(RowsReady ready, Failure failure) override;
    void listNotes(RowsReady ready, Failure failure) override;
    // Emits the bodies that the last walk downloaded for the notes `notes`, drops the other
    // bodies it holds, then emits searchLoadFinished.
    void searchBodies(QVariantList notes) override;

    // The shown rows of these notebook items and note items, as listFolders and listNotes give them.
    static QVariantList shownFolders(const QHash<QString, QVariantMap> &folders);
    static QVariantList shownNotes(const QHash<QString, QVariantMap> &notes, bool canWrite);
    // The search entry of a note row as the reader gets it, with its stamp, or an empty map when
    // the row has no body or is in the trash.
    static QVariantMap bodyEntry(const QVariantMap &row);

private:
    struct Account {
        // The normalized server URL, with no trailing slash.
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
    using ReplyDone = std::function<void(const Reply &)>;
    using ProblemDone = std::function<void(const Problem &)>;
    // Goes on with a write when it gets nothing, or ends it with the answer it gets.
    using WriteNext = std::function<void(std::optional<WriteResult>)>;

    // Sends `request`, with the session when `withSession` is true. `finished` gets the answer,
    // unless close drops the request first.
    void send(const Request &request, bool withSession, std::function<void(const Reply &)> finished);
    // Sends `request` with the session. When the server refuses the session, renews it once (see
    // renewSession) and sends the request again. `done` gets a 2xx reply; `failed` gets any other
    // result. Neither runs after close or open.
    void call(Request request, ReplyDone done, ProblemDone failed);
    QNetworkRequest networkRequest(const Request &request, bool withSession) const;
    void sessionRefused(Request request, int sentSession, ReplyDone done, ProblemDone failed);
    // Signs in with the kept password, once for every request that waits, and saves the new
    // session to the store.
    void renewSession();
    void signIn(const QString &password, std::function<void()> signedIn, ProblemDone failed);
    // Gives the session and the password to the store. Only a password that the store keeps in
    // the keyring stays in memory to renew a session.
    void saveSession();
    Problem problemFor(const Reply &reply) const;
    Problem sessionProblem();
    Problem passwordProblem();
    // Emits connectionFailed for a problem with the account, once until a request succeeds again.
    void connectionProblem(const Problem &problem);

    // Signs in with the password that open got, or uses the session that the store keeps, then
    // reads info.json and walks the delta.
    void connectAccount();
    void loadInfo();
    // The session works and info.json is checked: walks the delta.
    void linkedWalk();
    // Reads the cached library of the account and shows it, then calls `then`, unless the account
    // changes first. Calls `then` at once when the cache is off or the library has started.
    void showCache(std::function<void()> then);
    void showCachedLibrary(JoplinServerCache::Library library, QVariantList folderRows, QVariantList noteRows);
    // Gives the search index the cached bodies of the listed notes that it does not hold, then
    // emits searchLoadFinished.
    void loadCachedBodies();
    // Stores `batch` in the cache, with the library when it changed and `final` is true or the
    // last library write is older than the snapshot interval.
    void saveToCache(JoplinServerCache::Batch batch, bool final);
    // Turns offline on when the library is listed from a cache and `problem` is an unreachable
    // server. Returns whether it did; then nothing reports the problem.
    bool goOffline(const Problem &problem);
    void setOffline(bool value);
    // The account digest of the open account (see the static accountDigest), or empty while no
    // account is open.
    QByteArray accountDigest() const;
    void startWalk(bool initial, bool fromStart);
    void walkPage(const std::shared_ptr<Walk> &walk);
    void downloadItems(const std::shared_ptr<Walk> &walk, const std::shared_ptr<Page> &page);
    void applyPage(const std::shared_ptr<Walk> &walk, const std::shared_ptr<Page> &page);
    // Applies one downloaded item and adds its row, or its ID when it no longer shows.
    // `keepBody` keeps the note's search entry in `bodies`; otherwise it comes from the cache later.
    void applyItem(const QString &id, const JoplinItemCodec::Item &item, bool keepBody, QVariantList &folderRows, QVariantList &noteRows, QStringList &removed);
    // Forgets the item `id`, and adds its ID to `removed` when it showed.
    void forgetItem(const QString &id, QStringList &removed);
    void finishWalk(const std::shared_ptr<Walk> &walk);
    void walkFailed(const std::shared_ptr<Walk> &walk, const Problem &problem);
    void failLoad(const Problem &problem);
    // The `updated_time` of the item `id` as the library has it, or 0.
    qint64 knownTime(const QString &id) const;

    // Reads the item <id>.md and parses it. `found` is false when the server has no such item;
    // `item` is empty then, and when the content is not a valid item. `content` is the raw item.
    using ItemDone = std::function<void(std::optional<JoplinItemCodec::Item> item, bool found, const QByteArray &content)>;
    void fetchItem(const QString &id, ItemDone done, ProblemDone failed);
    // Reads the note `id`: from the cache first while offline, otherwise from the server, and from
    // the cache when the server cannot be reached.
    void readNote(const QString &id, std::function<void(QVariantMap)> loaded, std::function<void(QString)> failed);
    // `fromCache` reads the cache when the server cannot be reached.
    void fetchNote(const QString &id, std::function<void(QVariantMap)> loaded, std::function<void(QString)> failed, bool fromCache);
    // Reads the cached note `id`, or calls `missing` when the cache has no such note.
    void readCachedNote(const QString &id, std::function<void(QVariantMap)> loaded, std::function<void()> missing);
    void fetchResource(const QString &id, bool fromCache);
    void readBlob(const QString &id, const QVariantMap &fields, const QByteArray &item, bool fromCache);
    // Reads the cached resource `id`, or calls `missing` when the cache has no file for it.
    void readCachedResource(const QString &id, std::function<void()> missing);
    // The server could not be reached for the resource `id`: reads it from the cache.
    void resourceUnreachable(const QString &id, const Problem &problem);
    // A note item as the reader and the rows get it.
    QVariantMap forReader(QVariantMap note) const;
    // Whether Faristol may write to the library: an account is open. A library with end-to-end
    // encryption is read-only all the same (see endToEndEncrypted).
    bool writable() const;

    // The writes (JoplinServerWrites.cpp).
    // Keeps `done` until finishWrite answers it. close drops the requests of every write that runs,
    // so it answers those writes itself (abandonWrites): each write answers exactly once.
    std::shared_ptr<PendingWrite> startWrite(WriteDone done);
    void finishWrite(const std::shared_ptr<PendingWrite> &pending, WriteResult result);
    // Answers every write that runs, after control returns to the event loop: WriteUnconfirmed
    // when an upload was sent, LibraryChanged otherwise.
    void abandonWrites();
    // Why no write may start now (no account, or end-to-end encryption), or nothing.
    std::optional<WriteResult> writeRefusal() const;
    // The write routine: checks the target, runs `before`, reads the item, plans the upload, uploads
    // it, reads it back and accepts it. Every write of an item goes through it.
    void writeItem(const std::shared_ptr<ItemWrite> &write);
    void uploadItem(const std::shared_ptr<ItemWrite> &write, const QByteArray &content);
    void confirmItem(const std::shared_ptr<ItemWrite> &write, const JoplinItemCodec::Item &planned);
    // The library and the cache take an item that the server confirmed. Returns the answer.
    WriteResult acceptItem(const QString &id, const JoplinItemCodec::Item &item, const QByteArray &content);
    // Reads info.json, as SyncTarget::writeProblem checks a sync folder before each write.
    void checkTarget(WriteNext next);
    // The notebook `id` exists and takes new items (InvalidParent otherwise). `notebookWrite`
    // also refuses a shared or locked notebook.
    void checkParent(const QString &id, bool notebookWrite, WriteNext next);
    // PUT of `content` as the item `name`.
    void upload(const QString &name, const QByteArray &content, std::function<void()> stored, ProblemDone failed);
    // Uploads `data` as the item `name` and reads it back.
    void uploadBlob(const QString &name, const QByteArray &data, const QString &unconfirmed, WriteNext next);
    // DELETE of the item `name`. `then` runs once the item is gone, also when it was missing.
    void removeItem(const QString &name, std::function<void()> then);
    // The answer to a request that failed before an upload, or that read a result back.
    WriteResult readFailure(const Problem &problem);
    // The answer to an upload that failed. The server stored nothing after a refusal; after no
    // answer or a server failure, it may have.
    WriteResult uploadFailure(const Problem &problem, const QString &unconfirmed);
    // Reports a problem with the account, as the reads do: offline or connectionFailed.
    void reportProblem(const Problem &problem);
    void readForWrite(const QString &id, int type, bool live, StillCurrent current, WriteDone done);
    void createNote(const QString &folder, const QString &title, const QString &body, StillCurrent current, WriteDone done);
    void updateNote(const NoteWrite &write, StillCurrent current, WriteDone done);
    // Runs `call` after control returns to the event loop, unless the account changes first.
    void later(std::function<void()> call);

    JoplinServerCache cache;
    QNetworkAccessManager network;
    RequestQueue requests{network, maxRequests};
    JoplinServerCredentials *store = nullptr;
    // Each open and close starts a new generation. Answers of an older one are dropped.
    quint64 generation = 0;
    Account account;
    // Counts the sessions of the account, so a refused request knows whether a newer one exists.
    int session = 0;
    bool renewing = false;
    QList<std::function<void(const Problem *)>> renewalWaiters;
    bool needsPassword = false;
    // connectionFailed was emitted, and no request has succeeded since.
    bool reported = false;
    bool encrypted = false;
    // The library has started: libraryStarted was emitted for this account.
    bool started = false;
    // libraryListed was emitted for this account, from the cache or after the first walk.
    bool listed = false;
    // The session works and info.json was checked since open; until then refresh connects again.
    bool linked = false;
    // connectAccount runs.
    bool connecting = false;
    bool isOffline = false;
    // A cached body read found notes with no cached item.
    bool searchIncomplete = false;
    // The cursor of the library that the cache last got, whether the rows changed since then, and
    // when that write was.
    QString savedCursor;
    bool unsaved = false;
    QElapsedTimer lastSnapshot;
    // The cursor after the last delta page that the library applied; empty before the first.
    QString cursor;
    std::shared_ptr<Walk> walking;
    bool refreshAgain = false;
    // Notebook rows and note metadata (no bodies) by ID, and the update time of every other item.
    QHash<QString, QVariantMap> folders;
    QHash<QString, QVariantMap> notes;
    QHash<QString, qint64> otherItems;
    // The search entries of the notes that the current walk downloaded, until they are emitted.
    QVariantMap bodies;
    // The writes that have not answered yet.
    QList<std::shared_ptr<PendingWrite>> pendingWrites;
    // The ID of a new note whose save was not confirmed. The next save of the draft writes the
    // same note again, so a retry never makes a second note.
    QString unconfirmedCreate;
};
