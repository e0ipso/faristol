#pragma once
#include "JoplinItemCodec.h"
#include "LibrarySource.h"
#include "RequestQueue.h"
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
// Every request sends X-API-MIN-VERSION and, after the sign-in, the session in X-API-AUTH. When
// the server refuses the session (401 or 403), the source signs in again once with the password
// that the store keeps, then repeats the request. Without a kept password it reports
// AuthenticationRequired and passwordRequired. At most maxRequests requests run at once.
//
// This version only reads: capabilities() declares no writes, and every write is refused.
// Nothing here logs the password or the session, and no message contains either.
class JoplinServerSource : public LibrarySource
{
    Q_OBJECT
public:
    explicit JoplinServerSource(QObject *parent = nullptr);
    ~JoplinServerSource() override;

    // The store of the Joplin Server sign-ins. The source does not own it. It must outlive the
    // source, or be replaced first. Without a store, open needs a password and saves nothing.
    void setCredentialStore(JoplinServerCredentials *store);

    // Why open refuses the account before it sends a request, or an empty string: the server URL
    // fails joplinServerUrlProblem (for example plain http:// to another computer), or the email
    // is empty.
    static QString accountProblem(const QString &serverUrl, const QString &email);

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

    void loadNote(QString id, int requestId) override;
    void previewNote(QString id, int requestId) override;
    void loadNotebook(QString id, int requestId) override;
    void retrySearchLoad() override;
    void saveNote(QString folder, QVariantMap original, QVariantMap edits) override;
    // Refuses with ReadOnly: this version never writes to the server.
    void writeNote(NoteWrite write, StillCurrent current, WriteDone done) override;
    Kind kind() const override;
    // No writes. The notes carry real Joplin IDs, so Joplin Desktop can open them.
    Capabilities capabilities() const override;
    // "joplin-server:" and a SHA-256 digest of the normalized server URL and the email, or empty
    // while no account is open. It stays the same for the same account across sessions.
    QByteArray mutationIdentity() const override;
    void discardCreateDraft() override;
    QString unconfirmedNote() const override;
    bool editable(const QVariantMap &note) const override;
    // Reads the resource item <id>.md, then its file .resource/<id>.
    void loadResource(QString id) override;
    // Refuses: this version never writes to the server.
    void createResource(QByteArray data, QVariantMap file, int requestId) override;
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

protected:
    void listFolders(RowsReady ready, Failure failure) override;
    void listNotes(RowsReady ready, Failure failure) override;
    // Emits the bodies that the last walk downloaded for the notes `notes`, drops the other
    // bodies it holds, then emits searchLoadFinished.
    void searchBodies(QVariantList notes) override;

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
    using ReplyDone = std::function<void(const Reply &)>;
    using ProblemDone = std::function<void(const Problem &)>;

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

    void loadInfo();
    void startWalk(bool initial, bool fromStart);
    void walkPage(const std::shared_ptr<Walk> &walk);
    void downloadItems(const std::shared_ptr<Walk> &walk, const std::shared_ptr<Page> &page);
    void applyPage(const std::shared_ptr<Walk> &walk, const std::shared_ptr<Page> &page);
    // Applies one downloaded item and adds its row, or its ID when it no longer shows.
    void applyItem(const QString &id, const JoplinItemCodec::Item &item, QVariantList &folderRows, QVariantList &noteRows, QStringList &removed);
    // Forgets the item `id`, and adds its ID to `removed` when it showed.
    void forgetItem(const QString &id, QStringList &removed);
    void finishWalk(const std::shared_ptr<Walk> &walk);
    void walkFailed(const std::shared_ptr<Walk> &walk, const Problem &problem);
    void failLoad(const Problem &problem);
    // The `updated_time` of the item `id` as the library has it, or 0.
    qint64 knownTime(const QString &id) const;

    // Reads the item <id>.md and parses it. `found` is false when the server has no such item;
    // `item` is empty then, and when the content is not a valid item.
    using ItemDone = std::function<void(std::optional<JoplinItemCodec::Item> item, bool found)>;
    void fetchItem(const QString &id, ItemDone done, ProblemDone failed);
    void readNote(const QString &id, std::function<void(QVariantMap)> loaded, std::function<void(QString)> failed);
    void readBlob(const QString &id, const QVariantMap &fields);
    // A note item as the reader and the rows get it.
    QVariantMap forReader(QVariantMap note) const;
    // Whether Faristol may write to the library. Always false in this version.
    bool writable() const;
    // Runs `call` after control returns to the event loop, unless the account changes first.
    void later(std::function<void()> call);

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
};
