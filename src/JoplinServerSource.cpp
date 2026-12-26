#include "JoplinServerSource.h"
#include "JoplinServerCredentials.h"
#include "JoplinServerRequests.h"
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
using JoplinItemCodec::folderType;
using JoplinItemCodec::Item;
using JoplinItemCodec::itemId;
using JoplinItemCodec::noteType;
using JoplinItemCodec::parseItem;
using JoplinItemCodec::resourceType;
using JoplinServerRequests::contentPath;
using JoplinServerRequests::flag;
using JoplinServerRequests::maxItemSize;
using CredentialResult = JoplinServerCredentials::Result;
using CredentialStatus = JoplinServerCredentials::Status;
using CredentialStorage = JoplinServerCredentials::Storage;

// The item downloads of a walk that run at once. The other request place stays free for a note
// that the person opens.
constexpr int downloadsAtOnce = JoplinServerSource::maxRequests - 1;
// A request that receives nothing for this long fails.
constexpr int transferTimeout = 30000;
// The delta `type` of a deleted item; the client reads no other value
// (docs/research/joplin-server-sync.md, "Delta").
constexpr int deletedType = 3;
// Encrypted data that Faristol cannot read. It never reaches QML.
const auto cipherText = u"encryption_cipher_text"_s;
// During a walk, the cache gets the whole library at most this often, and at the end of the walk.
// A first walk of a large library takes minutes, and each write holds every row, so a short
// interval writes the same rows many times; a walk that stops goes on from the last write.
constexpr qint64 snapshotInterval = 30000;

// The only delta names that are notebooks and notes. locks/, temp/, .resource/ and info.json are not.
const QRegularExpression &deltaItemName()
{
    static const QRegularExpression pattern(u"^[0-9a-fA-F]{32}\\.md$"_s);
    return pattern;
}

// The search index stamp of a note version.
QString bodyStamp(qint64 updatedTime)
{
    return u"server:"_s + QString::number(updatedTime);
}

qint64 stampTime(const QVariantMap &entry)
{
    return entry.value(u"stamp"_s).toString().mid(7).toLongLong();
}

// A search entry with no body. It takes the note out of the search index (SearchIndex::write).
QVariantMap entryWithoutBody(qint64 updatedTime)
{
    return {{u"stamp"_s, bodyStamp(updatedTime)}};
}
}

QString JoplinServerRequests::infoProblemReason(SyncTarget::InfoProblem problem, const QString &url)
{
    switch (problem) {
    case SyncTarget::InfoProblem::None:
        break;
    case SyncTarget::InfoProblem::Invalid:
        return JoplinServerSource::tr(
                   "The info.json file of the Joplin Server account at %1 is not valid Joplin sync data. Sync the account with Joplin Desktop, then try again.")
            .arg(url);
    case SyncTarget::InfoProblem::Older:
        return JoplinServerSource::
            tr("The Joplin Server account at %1 uses an older Joplin sync format. Sync it once with a current Joplin Desktop to upgrade it, then try again.")
                .arg(url);
    case SyncTarget::InfoProblem::Newer:
        return JoplinServerSource::tr(
                   "The Joplin Server account at %1 uses a newer Joplin sync format than Faristol supports. Update Faristol, then try again.")
            .arg(url);
    case SyncTarget::InfoProblem::NewerJoplin:
        return JoplinServerSource::tr(
                   "The Joplin Server account at %1 needs a Joplin version newer than %2, the latest Faristol supports. Update Faristol, then try again.")
            .arg(url, QLatin1StringView(SyncTarget::validatedJoplinVersion));
    }
    return {};
}

struct JoplinServerSource::Walk {
    // The number of the walk since open (see walksStarted).
    quint64 serial = 0;
    // The walk that lists the library: the first walk of the account, or the walk that goes on
    // after it stopped. It starts the library, reports its progress and ends with libraryListed.
    bool initial = false;
    // A walk from the start, without a cursor, while the library may show rows already. The delta
    // then lists every item that exists, and the rows of the other items leave at the end.
    bool removesUnseen = false;
    // The cursor of the next page; empty asks for the first page.
    QString cursor;
    // The IDs that the delta of this walk lists as present.
    QSet<QString> seen;
    int loaded = 0;
    // Items that are not valid Joplin items.
    int skipped = 0;
};

struct JoplinServerSource::Page {
    // The IDs that the page lists, in the order of their first entry. The last entry of an ID
    // gives its state.
    QStringList order;
    QHash<QString, bool> deleted;
    QHash<QString, qint64> updated;
    // The items to download that have not started yet, and the downloads running.
    QStringList downloads;
    int running = 0;
    QHash<QString, Item> items;
    // The raw note items for the cache, by ID.
    QHash<QString, QByteArray> raw;
    // Downloaded IDs that the server no longer has, and the ones that are not valid items.
    QSet<QString> missing;
    QSet<QString> invalid;
    QString next;
    bool more = false;
};

// A file that a request writes as its answer arrives (see streamDownload).
struct JoplinServerSource::Download {
    std::unique_ptr<QTemporaryFile> file = std::make_unique<QTemporaryFile>(QDir::tempPath() + u"/faristol-download-XXXXXX"_s);
    // The first bytes of the file: an encrypted blob starts with Joplin's encryption header.
    QByteArray head;
    // The file could not be opened or written, so the request stopped.
    bool writeFailed = false;

    // Adds `chunk` to the file. Returns false when the file does not take it.
    bool add(const QByteArray &chunk)
    {
        if (head.size() < 5)
            head.append(chunk.left(5 - head.size()));
        writeFailed = writeFailed || file->write(chunk) != chunk.size();
        return !writeFailed;
    }

    // Adds what the reply holds at its end and flushes the file.
    bool finish(const QByteArray &rest)
    {
        return add(rest) && file->flush();
    }

    bool encrypted() const
    {
        return head.startsWith("JED01");
    }
};

// The manager uses the application's proxy settings. Qt sends a request to this computer
// directly, so a server on localhost never goes through a proxy.
JoplinServerSource::JoplinServerSource(QObject *parent)
    : LibrarySource(parent)
{
}

// The queue and the manager drop the replies that run; their callbacks never run.
JoplinServerSource::~JoplinServerSource() = default;

void JoplinServerSource::setCredentialStore(JoplinServerCredentials *credentials)
{
    store = credentials;
}

void JoplinServerSource::setCacheDirectory(const QString &directory)
{
    cache.setRoot(directory);
}

QString JoplinServerSource::cacheDirectory() const
{
    return cache.directory();
}

void JoplinServerSource::removeCachedAccount(const QByteArray &digest)
{
    if (!digest.isEmpty() && digest == accountDigest())
        close();
    cache.removeAccount(digest);
}

bool JoplinServerSource::offline() const
{
    return isOffline;
}

void JoplinServerSource::setOffline(bool value)
{
    if (std::exchange(isOffline, value) != value)
        Q_EMIT offlineChanged();
}

bool JoplinServerSource::goOffline(const Problem &problem)
{
    if (!listed || !cache.enabled() || !problem.unreachable)
        return false;
    setOffline(true);
    return true;
}

QString JoplinServerSource::accountProblem(const QString &serverUrl, const QString &email)
{
    if (const auto problem = joplinServerUrlProblem(serverUrl); !problem.isEmpty())
        return problem;
    return email.trimmed().isEmpty() ? tr("Enter the email address of your Joplin Server account.") : QString();
}

QString JoplinServerSource::open(const QString &serverUrl, const QString &email, const QString &password)
{
    if (const auto problem = accountProblem(serverUrl, email); !problem.isEmpty())
        return problem;
    close();
    // The password stays in memory only until the store says where it keeps it.
    account = {normalizedJoplinServerUrl(serverUrl), email.trimmed(), {}, password};
    cache.setAccount(accountDigest());
    // With the kept session, the cached library shows before any request, and the walk then goes
    // on from its cursor. A password goes to the server first, so a refused one shows nothing.
    if (password.isEmpty()) {
        showCache([this]() {
            connectAccount();
        });
    } else {
        connectAccount();
    }
    return {};
}

void JoplinServerSource::showCache(std::function<void()> then)
{
    if (!cache.enabled() || started) {
        then();
        return;
    }
    cache.readLibrary(
        [canWrite = writable()](const JoplinServerCache::Library &library, QVariantList &folderRows, QVariantList &noteRows) {
            folderRows = shownFolders(library.folders);
            noteRows = shownNotes(library.notes, canWrite && !library.encrypted);
        },
        [this, expected = generation, then = std::move(then)](std::optional<JoplinServerCache::Library> library,
                                                              QVariantList folderRows,
                                                              QVariantList noteRows) {
            if (expected != generation)
                return;
            if (library)
                showCachedLibrary(std::move(*library), std::move(folderRows), std::move(noteRows));
            if (expected == generation)
                then();
        });
}

void JoplinServerSource::connectAccount()
{
    connecting = true;
    if (!account.password.isEmpty()) {
        signIn(
            account.password,
            [this]() {
                saveSession();
                // The server accepted the password, so the cached library may show.
                showCache([this]() {
                    loadInfo();
                });
            },
            [this](const Problem &problem) {
                const auto fail = [this, problem]() {
                    // A password that never reached the server stays for the next try while the
                    // cached library is open.
                    if (!listed || !cache.enabled() || !problem.unreachable)
                        account.password.clear();
                    failLoad(problem);
                };
                // A server that cannot be reached did not refuse the password: the cached library
                // shows offline. A refused password shows nothing.
                if (problem.unreachable)
                    showCache(fail);
                else
                    fail();
            });
        return;
    }
    if (!store) {
        later([this]() {
            failLoad(passwordProblem());
        });
        return;
    }
    QPointer<JoplinServerSource> self(this);
    store->load(account.serverUrl, account.email, [self, expected = generation](const CredentialResult &result) {
        if (!self || self->generation != expected)
            return;
        if (result.status != CredentialStatus::Ok || result.credentials.sessionToken.isEmpty()) {
            self->failLoad(self->passwordProblem());
            return;
        }
        self->account.token = result.credentials.sessionToken;
        self->account.password = result.credentials.password;
        self->loadInfo();
    });
}

void JoplinServerSource::showCachedLibrary(JoplinServerCache::Library library, QVariantList folderRows, QVariantList noteRows)
{
    cursor = savedCursor = library.cursor;
    encrypted = library.encrypted;
    folders = std::move(library.folders);
    notes = std::move(library.notes);
    otherItems = std::move(library.otherItems);
    unreadable = std::move(library.unreadable);
    started = true;
    const auto expected = generation;
    Q_EMIT libraryStarted(folderRows, noteRows);
    if (expected != generation)
        return;
    listed = true;
    Q_EMIT libraryListed();
    if (expected == generation)
        loadCachedBodies();
}

void JoplinServerSource::loadCachedBodies()
{
    // Only notes with a readable body go to the index, as LibraryOperations::openIndex keeps them.
    QList<JoplinServerCache::BodyRequest> wanted;
    wanted.reserve(notes.size());
    for (auto note = notes.cbegin(); note != notes.cend(); ++note) {
        if (listedJoplinNote(*note) && !flag(*note, u"encryption_applied"_s) && !flag(*note, u"is_locked"_s))
            wanted.append({note.key(), bodyStamp(note->value(u"updated_time"_s).toLongLong())});
    }
    searchIncomplete = false;
    cache.readBodies(
        std::move(wanted),
        indexedStamps,
        [canWrite = writable() && !encrypted](const Item &item) {
            return bodyEntry(joplinNoteForReader(item.fields, canWrite));
        },
        [this, expected = generation](QVariantMap entries, const QStringList &missing, bool finished) {
            if (expected != generation)
                return;
            // A walk may have given a newer version, or removed the note, since the read began.
            entries.removeIf([this](const QVariantMap::iterator &entry) {
                const auto note = notes.constFind(entry.key());
                return note == notes.cend() || stampTime(entry->toMap()) < note->value(u"updated_time"_s).toLongLong();
            });
            searchIncomplete = searchIncomplete || !missing.isEmpty();
            if (!entries.isEmpty())
                Q_EMIT searchBodiesReady(entries);
            if (finished && expected == generation)
                Q_EMIT searchLoadFinished(!searchIncomplete);
        });
}

void JoplinServerSource::saveToCache(JoplinServerCache::Batch batch, bool final)
{
    if (!cache.enabled())
        return;
    const bool changed = unsaved || cursor != savedCursor;
    if (changed && (final || !lastSnapshot.isValid() || lastSnapshot.hasExpired(snapshotInterval))) {
        // The containers share their data with the copy until the next change here.
        batch.library = JoplinServerCache::Library{cursor, encrypted, folders, notes, otherItems, unreadable};
        savedCursor = cursor;
        unsaved = false;
        lastSnapshot.start();
    }
    if (batch.items.isEmpty() && batch.removed.isEmpty() && !batch.library)
        return;
    // A batch that the cache could not store in full leaves the library unsaved, so the next
    // snapshot writes it again. Until then the cache keeps the cursor that it has.
    cache.write(std::move(batch), [this, expected = generation](bool stored) {
        if (!stored && expected == generation)
            unsaved = true;
    });
}

void JoplinServerSource::close()
{
    // The rows applied since the last snapshot go to the cache, as when a walk fails, so the next
    // start without the server shows what this one showed.
    saveToCache({}, true);
    ++generation;
    requests.cancelAll();
    const bool loading = walking && walking->initial;
    walking.reset();
    account = {};
    session = 0;
    renewing = false;
    renewalWaiters.clear();
    needsPassword = false;
    reported = false;
    encrypted = false;
    started = false;
    listed = false;
    linked = false;
    connecting = false;
    searchIncomplete = false;
    cursor.clear();
    savedCursor.clear();
    unsaved = false;
    lastSnapshot.invalidate();
    refreshAgain = false;
    walksStarted = 0;
    folders.clear();
    notes.clear();
    otherItems.clear();
    unreadable.clear();
    bodies.clear();
    unconfirmedCreate.clear();
    abandonWrites();
    // The waiters answer after control returns to the event loop, as the writes do.
    for (auto &waiter : std::exchange(walkWaiters, {})) {
        QTimer::singleShot(0, this, [done = std::move(waiter.done)]() {
            const Problem changed{WriteStatus::LibraryChanged, tr("The library changed before Faristol could read it from the Joplin Server.")};
            done(&changed);
        });
    }
    // Jobs that run keep the folder of this account; their answers are dropped.
    cache.setAccount({});
    if (loading)
        Q_EMIT loadProgress(false, 0, 0);
    setOffline(false);
}

void JoplinServerSource::refresh()
{
    if (!started)
        return;
    if (walking) {
        refreshAgain = true;
        return;
    }
    // A library that opened from the cache without the server signs in and checks info.json first.
    if (!linked) {
        if (!connecting)
            connectAccount();
        return;
    }
    // A first walk that stopped goes on from its last page, and still lists the library.
    startWalk(!listed, cursor.isEmpty());
}

bool JoplinServerSource::signInAgain(const QString &password)
{
    if (!started || connecting || password.isEmpty())
        return false;
    connecting = true;
    signIn(
        password,
        [this, password]() {
            // The password stays in memory only until the store says where it keeps it.
            account.password = password;
            saveSession();
            loadInfo();
        },
        [this](const Problem &problem) {
            connecting = false;
            // The person who typed the password waits for this answer, also after an earlier report.
            reported = true;
            Q_EMIT connectionFailed(problem.status, problem.reason);
        });
    return true;
}

bool JoplinServerSource::endToEndEncrypted() const
{
    return encrypted;
}

bool JoplinServerSource::passwordRequired() const
{
    return needsPassword;
}

QNetworkRequest JoplinServerSource::networkRequest(const Request &request, bool withSession) const
{
    // The base URL may have a path prefix; the API path follows it (docs/research/joplin-server-sync.md, "Requests").
    QUrl url(account.serverUrl + u'/' + request.path);
    if (!request.cursor.isEmpty())
        url.setQuery(u"cursor="_s + QString::fromLatin1(QUrl::toPercentEncoding(request.cursor)), QUrl::StrictMode);
    QNetworkRequest result(url);
    result.setRawHeader("X-API-MIN-VERSION", "2.6.0");
    if (withSession && !account.token.isEmpty())
        result.setRawHeader("X-API-AUTH", account.token.toUtf8());
    if (!request.contentType.isEmpty())
        result.setHeader(QNetworkRequest::ContentTypeHeader, request.contentType);
    else if (!request.body.isEmpty())
        result.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    result.setTransferTimeout(transferTimeout);
    // A redirect could take the session to another server, so none is followed.
    result.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    return result;
}

void JoplinServerSource::send(const Request &request, bool withSession, std::function<void(const Reply &)> finished)
{
    auto tooLarge = std::make_shared<bool>(false);
    const auto limit = request.maxBytes;
    requests.send(
        networkRequest(request, withSession),
        request.method,
        request.body,
        [finished, tooLarge, limit](QNetworkReply *reply) {
            Reply answer{reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->error(), reply->readAll(), *tooLarge};
            answer.tooLarge = answer.tooLarge || answer.body.size() > limit;
            finished(answer);
        },
        [started = request.started, tooLarge, limit](QNetworkReply *reply) {
            // Stop a download that grows past the limit instead of holding it.
            connect(reply, &QNetworkReply::downloadProgress, reply, [reply, tooLarge, limit](qint64 received) {
                if (received > limit) {
                    *tooLarge = true;
                    reply->abort();
                }
            });
            if (started)
                started(reply);
        });
}

void JoplinServerSource::call(Request request, ReplyDone done, ProblemDone failed)
{
    const auto sentSession = session;
    send(request, true, [this, request, expected = generation, sentSession, done, failed](const Reply &reply) {
        if (expected != generation)
            return;
        if (reply.status == 401 || reply.status == 403) {
            // A read-only share refuses an upload with the code isReadOnly, which is not about the
            // session (docs/research/joplin-server-sync.md, "Writes and conflicts").
            if (const auto problem = problemFor(reply); problem.status == WriteStatus::ReadOnly)
                failed(problem);
            else
                sessionRefused(request, sentSession, done, failed);
            return;
        }
        if (reply.error == QNetworkReply::NoError && reply.status / 100 == 2 && !reply.tooLarge) {
            reported = false;
            setOffline(false);
            if (expected == generation)
                done(reply);
            return;
        }
        failed(problemFor(reply));
    });
}

void JoplinServerSource::sessionRefused(Request request, int sentSession, ReplyDone done, ProblemDone failed)
{
    // Joplin signs in again and repeats a refused request once (docs/research/joplin-server-sync.md, "Session").
    if (request.repeated) {
        failed(sessionProblem());
        return;
    }
    request.repeated = true;
    // Another request has signed in again since this one was sent.
    if (sentSession != session) {
        call(request, done, failed);
        return;
    }
    if (account.password.isEmpty()) {
        failed(sessionProblem());
        return;
    }
    renewalWaiters.append([this, request, done, failed](const Problem *problem) {
        if (problem)
            failed(*problem);
        else
            call(request, done, failed);
    });
    renewSession();
}

void JoplinServerSource::renewSession()
{
    if (renewing)
        return;
    renewing = true;
    const auto finish = [this](const Problem *problem) {
        renewing = false;
        for (const auto &waiter : std::exchange(renewalWaiters, {}))
            waiter(problem);
    };
    signIn(
        account.password,
        [this, finish]() {
            saveSession();
            finish(nullptr);
        },
        [finish](const Problem &problem) {
            finish(&problem);
        });
}

void JoplinServerSource::signIn(const QString &password, std::function<void()> signedIn, ProblemDone failed)
{
    Request request;
    request.method = "POST";
    request.path = u"api/sessions"_s;
    // Joplin also sends apiKey, platform, type and version. Client code cannot show that a server
    // needs them (docs/research/joplin-server-sync.md, "Session"), so only the account goes.
    request.body = QJsonDocument(QJsonObject{{u"email"_s, account.email}, {u"password"_s, password}}).toJson(QJsonDocument::Compact);
    send(request, false, [this, expected = generation, signedIn, failed](const Reply &reply) {
        if (expected != generation)
            return;
        const auto token = QJsonDocument::fromJson(reply.body).object().value(u"id"_s).toString();
        if (reply.error == QNetworkReply::NoError && reply.status / 100 == 2 && !token.isEmpty()) {
            account.token = token;
            ++session;
            needsPassword = false;
            reported = false;
            signedIn();
            return;
        }
        if (reply.status == 401 || reply.status == 403) {
            needsPassword = true;
            failed({WriteStatus::AuthenticationRequired, tr("Joplin Server refused the email or password. Check them and sign in again."), reply.status});
            return;
        }
        failed(problemFor(reply));
    });
}

void JoplinServerSource::saveSession()
{
    if (!store) {
        account.password.clear();
        return;
    }
    QPointer<JoplinServerSource> self(this);
    store->save({account.serverUrl, account.email, account.token, account.password}, [self, expected = generation](const CredentialResult &result) {
        if (!self || self->generation != expected)
            return;
        // Only a password in the keyring may renew a session. With the owner-only file, an expired
        // session asks for the password again (docs/research/joplin-server-sync.md, "Consequences
        // for Faristol").
        if (result.status != CredentialStatus::Ok || result.storage != CredentialStorage::Keyring)
            self->account.password.clear();
        if (result.status == CredentialStatus::Failed)
            Q_EMIT self->failed(result.problem);
    });
}

JoplinServerSource::Problem JoplinServerSource::problemFor(const Reply &reply) const
{
    Problem problem;
    problem.httpStatus = reply.status;
    problem.code = QJsonDocument::fromJson(reply.body).object().value(u"code"_s).toString();
    problem.unreachable = !reply.tooLarge && (reply.status / 100 == 5 || (reply.status == 0 && reply.error != QNetworkReply::SslHandshakeFailedError));
    if (reply.tooLarge) {
        problem.status = WriteStatus::PayloadTooLarge;
        problem.reason = tr("The Joplin Server sent more data than Faristol reads for one item.");
    } else if (problem.code == u"isReadOnly"_s) {
        problem.status = WriteStatus::ReadOnly;
        problem.reason = tr("The Joplin Server keeps this item read-only, for example in a notebook that someone shared with you read-only.");
    } else if (reply.status == 401 || reply.status == 403) {
        problem.status = WriteStatus::AuthenticationRequired;
        problem.reason = tr("Joplin Server refused the session. Sign in again.");
    } else if (reply.status == 404) {
        problem.status = WriteStatus::ItemNotFound;
        problem.reason = tr("Joplin Server has no such item.");
    } else if (reply.status / 100 == 3) {
        problem.reason = tr("The Joplin Server at %1 answered with a redirect. Enter the address that the server uses.").arg(account.serverUrl);
    } else if (reply.status / 100 == 2) {
        problem.reason = tr("Unexpected response from the Joplin Server.");
    } else if (reply.status) {
        problem.reason = tr("Joplin Server returned HTTP %1. Check the server and try again.").arg(reply.status);
    } else if (reply.error == QNetworkReply::SslHandshakeFailedError) {
        problem.reason = tr("Faristol cannot verify the security certificate of the Joplin Server at %1. Check the address and the server’s certificate.")
                             .arg(account.serverUrl);
    } else {
        problem.reason = tr("Cannot reach the Joplin Server at %1. Check the address and your network connection.").arg(account.serverUrl);
    }
    return problem;
}

JoplinServerSource::Problem JoplinServerSource::sessionProblem()
{
    needsPassword = account.password.isEmpty();
    if (needsPassword)
        return {WriteStatus::AuthenticationRequired, tr("Your Joplin Server session has ended. Enter your password to sign in again."), 403};
    return {WriteStatus::AuthenticationRequired, tr("Joplin Server refused the session. Sign in again."), 403};
}

JoplinServerSource::Problem JoplinServerSource::passwordProblem()
{
    needsPassword = true;
    return {WriteStatus::AuthenticationRequired, tr("Enter your Joplin Server password to sign in."), 0};
}

void JoplinServerSource::connectionProblem(const Problem &problem)
{
    if (problem.status != WriteStatus::AuthenticationRequired && problem.status != WriteStatus::BackendUnavailable
        && problem.status != WriteStatus::InvalidRequest)
        return;
    if (std::exchange(reported, true))
        return;
    Q_EMIT connectionFailed(problem.status, problem.reason);
}

void JoplinServerSource::failLoad(const Problem &problem)
{
    connecting = false;
    const auto expected = generation;
    // A library listed from the cache stays open while the server cannot be reached.
    if (!goOffline(problem)) {
        connectionProblem(problem);
        if (expected == generation)
            Q_EMIT failed(problem.reason);
    }
    // No walk follows the problem, so the waiters get it.
    if (expected == generation)
        answerWalkWaiters(&problem);
}

void JoplinServerSource::afterNextWalk(std::function<void(const Problem *)> done)
{
    // refresh starts the next walk now, or after the walk that runs (refreshAgain), or connects first.
    walkWaiters.append({walksStarted + 1, std::move(done)});
    refresh();
}

void JoplinServerSource::answerWalkWaiters(const Problem *problem, quint64 walk)
{
    QList<std::function<void(const Problem *)>> ready;
    for (auto waiter = walkWaiters.begin(); waiter != walkWaiters.end();) {
        if (problem || waiter->walk <= walk) {
            ready.append(std::move(waiter->done));
            waiter = walkWaiters.erase(waiter);
        } else {
            ++waiter;
        }
    }
    for (const auto &done : std::as_const(ready))
        done(problem);
}

void JoplinServerSource::readServerTree(bool includeTrash, StillCurrent current, NotebookTreeDone done)
{
    if (!current()) {
        done(WriteStatus::LibraryChanged, {});
        return;
    }
    if (!writable() || !started) {
        done(WriteStatus::BackendUnavailable, {});
        return;
    }
    afterNextWalk([this, includeTrash, current = std::move(current), done = std::move(done)](const Problem *problem) {
        if (!current() || (problem && problem->status == WriteStatus::LibraryChanged)) {
            done(WriteStatus::LibraryChanged, {});
            return;
        }
        if (problem) {
            done(resultStatus(*problem), {});
            return;
        }
        // An item that Faristol cannot read may be a note of any notebook.
        if (!unreadable.isEmpty()) {
            done(WriteStatus::BackendUnavailable, {});
            return;
        }
        NotebookTree tree;
        for (const auto &folder : std::as_const(folders)) {
            if (includeTrash || !flag(folder, u"deleted_time"_s))
                tree.folders.append(folder);
        }
        for (const auto &note : std::as_const(notes)) {
            if (includeTrash || !flag(note, u"deleted_time"_s))
                tree.notes.append(note);
        }
        // The library holds every notebook and note that the delta lists, trashed ones too.
        tree.completeTrashInventory = includeTrash;
        done(WriteStatus::Confirmed, std::move(tree));
    });
}

void JoplinServerSource::readNotebookTree(StillCurrent current, NotebookTreeDone done)
{
    readServerTree(false, std::move(current), std::move(done));
}

void JoplinServerSource::readTrashTree(StillCurrent current, NotebookTreeDone done)
{
    readServerTree(true, std::move(current), std::move(done));
}

void JoplinServerSource::loadInfo()
{
    Request request;
    request.path = contentPath(u"info.json"_s);
    request.maxBytes = SyncTarget::maxSyncInfoSize;
    call(
        request,
        [this](const Reply &reply) {
            const auto info = SyncTarget::checkInfo(reply.body);
            if (const auto reason = JoplinServerRequests::infoProblemReason(info.problem, account.serverUrl); !reason.isEmpty()) {
                failLoad({WriteStatus::InvalidRequest, reason, reply.status});
                return;
            }
            encrypted = info.encrypted;
            linkedWalk();
        },
        [this](const Problem &problem) {
            // A new account has no info.json until a Joplin client syncs to it. Faristol can read
            // such an account (docs/research/joplin-server-sync.md, "info.json, encryption and shares").
            if (problem.httpStatus == 404) {
                linkedWalk();
                return;
            }
            failLoad(problem);
        });
}

void JoplinServerSource::linkedWalk()
{
    linked = true;
    connecting = false;
    const auto expected = generation;
    Q_EMIT signedIn();
    if (expected != generation)
        return;
    // A library from the cache walks on from the cached cursor; a new one walks from the start.
    startWalk(!listed, !started || cursor.isEmpty());
}

void JoplinServerSource::startWalk(bool initial, bool fromStart)
{
    auto walk = std::make_shared<Walk>();
    walk->serial = ++walksStarted;
    walk->initial = initial;
    walk->removesUnseen = fromStart && started;
    walk->cursor = fromStart ? QString() : cursor;
    walking = walk;
    if (initial)
        Q_EMIT loadProgress(true, 0, 0);
    if (walking == walk)
        walkPage(walk);
}

qint64 JoplinServerSource::knownTime(const QString &id) const
{
    if (const auto folder = folders.constFind(id); folder != folders.cend())
        return folder->value(u"updated_time"_s).toLongLong();
    if (const auto note = notes.constFind(id); note != notes.cend())
        return note->value(u"updated_time"_s).toLongLong();
    return otherItems.value(id);
}

void JoplinServerSource::walkPage(const std::shared_ptr<Walk> &walk)
{
    Request request;
    request.path = u"api/items/root:/:/delta"_s;
    request.cursor = walk->cursor;
    call(
        request,
        [this, walk](const Reply &reply) {
            if (walking != walk)
                return;
            const auto answer = QJsonDocument::fromJson(reply.body).object();
            const auto entries = answer.value(u"items"_s);
            const auto next = answer.value(u"cursor"_s);
            if (!entries.isArray() || !answer.value(u"has_more"_s).isBool() || !next.isString()) {
                walkFailed(walk, {WriteStatus::BackendUnavailable, tr("Unexpected response from the Joplin Server."), reply.status});
                return;
            }
            auto page = std::make_shared<Page>();
            page->next = next.toString();
            page->more = answer.value(u"has_more"_s).toBool();
            for (const auto &value : entries.toArray()) {
                const auto entry = value.toObject();
                const auto name = entry.value(u"item_name"_s).toString();
                if (!deltaItemName().match(name).hasMatch())
                    continue;
                const auto id = name.chopped(3);
                if (!page->deleted.contains(id))
                    page->order.append(id);
                page->deleted.insert(id, entry.value(u"type"_s).toInteger() == deletedType);
                page->updated.insert(id, entry.value(u"jop_updated_time"_s).toInteger());
            }
            for (const auto &id : std::as_const(page->order)) {
                // Joplin downloads an item only when its own update time differs from the one it
                // has (docs/research/joplin-server-sync.md, "Delta").
                const auto known = knownTime(id);
                if (!page->deleted.value(id) && (known == 0 || known != page->updated.value(id)))
                    page->downloads.append(id);
            }
            downloadItems(walk, page);
        },
        [this, walk](const Problem &problem) {
            if (walking != walk)
                return;
            // The server no longer knows the cursor: walk again from the start
            // (docs/research/joplin-server-sync.md, "Delta").
            if (problem.code == u"resyncRequired"_s && !walk->cursor.isEmpty()) {
                walk->removesUnseen = true;
                walk->cursor.clear();
                walk->seen.clear();
                walkPage(walk);
                return;
            }
            walkFailed(walk, problem);
        });
}

void JoplinServerSource::downloadItems(const std::shared_ptr<Walk> &walk, const std::shared_ptr<Page> &page)
{
    while (walking == walk && page->running < downloadsAtOnce && !page->downloads.isEmpty()) {
        const auto id = page->downloads.takeFirst();
        ++page->running;
        fetchItem(
            id,
            [this, walk, page, id](std::optional<Item> item, bool found, const QByteArray &content) {
                if (walking != walk)
                    return;
                --page->running;
                if (item && item->type == noteType && cache.enabled())
                    page->raw.insert(id, content);
                if (item)
                    page->items.insert(id, std::move(*item));
                else
                    (found ? page->invalid : page->missing).insert(id);
                downloadItems(walk, page);
            },
            [this, walk](const Problem &problem) {
                if (walking == walk)
                    walkFailed(walk, problem);
            });
    }
    if (walking == walk && page->running == 0 && page->downloads.isEmpty())
        applyPage(walk, page);
}

void JoplinServerSource::forgetItem(const QString &id, QStringList &removed)
{
    const bool shown = folders.remove(id) | notes.remove(id);
    otherItems.remove(id);
    unreadable.remove(id);
    bodies.remove(id);
    if (shown)
        removed.append(id);
}

void JoplinServerSource::applyItem(const QString &id, const Item &item, bool keepBody, QVariantList &folderRows, QVariantList &noteRows, QStringList &removed)
{
    unreadable.remove(id);
    if (item.type == folderType) {
        notes.remove(id);
        otherItems.remove(id);
        bodies.remove(id);
        auto row = item.fields;
        row.remove(cipherText);
        if (flag(row, u"encryption_applied"_s))
            row.insert(u"title"_s, tr("Encrypted notebook"));
        folders.insert(id, row);
        if (flag(row, u"deleted_time"_s))
            removed.append(id);
        else
            folderRows.append(row);
        return;
    }
    if (item.type == noteType) {
        folders.remove(id);
        otherItems.remove(id);
        auto row = forReader(item.fields);
        auto metadata = item.fields;
        metadata.remove(u"body"_s);
        metadata.remove(cipherText);
        notes.insert(id, metadata);
        const bool shown = listedJoplinNote(metadata);
        // The body goes to the search index once; the library keeps the metadata only (JOPL-0208).
        auto entry = keepBody && shown ? bodyEntry(row) : QVariantMap();
        // A shown note with no body to show now, such as a locked one, leaves the open index.
        // Before the library is listed, LibraryOperations::openIndex leaves such a note out.
        if (entry.isEmpty() && keepBody && shown && listed)
            entry = entryWithoutBody(row.value(u"updated_time"_s).toLongLong());
        if (entry.isEmpty())
            bodies.remove(id);
        else
            bodies.insert(id, entry);
        row.remove(u"body"_s);
        if (shown)
            noteRows.append(row);
        else
            removed.append(id);
        return;
    }
    // A resource or another item: no row, but the next walk knows its version.
    if (folders.remove(id) | notes.remove(id))
        removed.append(id);
    bodies.remove(id);
    otherItems.insert(id, item.fields.value(u"updated_time"_s).toLongLong());
}

void JoplinServerSource::applyPage(const std::shared_ptr<Walk> &walk, const std::shared_ptr<Page> &page)
{
    QVariantList folderRows;
    QVariantList noteRows;
    QStringList removed;
    // With a cache, the first walk holds no bodies: the cache gives them to the search index once
    // the library is listed.
    const bool keepBodies = !walk->initial || !cache.enabled();
    JoplinServerCache::Batch batch;
    for (const auto &id : std::as_const(page->order)) {
        if (page->deleted.value(id) || page->missing.contains(id)) {
            // A download that finds no item comes after a delete that the next delta lists.
            walk->seen.remove(id);
            forgetItem(id, removed);
            batch.removed.append(id);
            continue;
        }
        walk->seen.insert(id);
        if (page->invalid.contains(id)) {
            // An item that Faristol cannot read keeps the row it had, as in a sync folder. The body
            // of a note leaves the search index.
            ++walk->skipped;
            unreadable.insert(id);
            bodies.remove(id);
            if (const auto note = notes.constFind(id); keepBodies && listed && note != notes.cend())
                bodies.insert(id, entryWithoutBody(note->value(u"updated_time"_s).toLongLong()));
            continue;
        }
        const auto item = page->items.constFind(id);
        if (item == page->items.cend())
            continue;
        applyItem(id, *item, keepBodies, folderRows, noteRows, removed);
        if (item->type == noteType)
            batch.items.insert(id, page->raw.value(id));
        else if (item->type != folderType)
            // A changed resource may have a new file; the cached one goes.
            batch.removed.append(id);
    }
    walk->loaded += int(page->items.size());
    walk->cursor = page->next;
    // Joplin keeps the cursor after each page that it applies. A walk that removes the rows it does
    // not see keeps it at the end, once those rows have left.
    if (!walk->removesUnseen)
        cursor = page->next;
    unsaved = unsaved || !page->order.isEmpty();
    // The cache gets the page before any receiver can open another account.
    saveToCache(std::move(batch), false);

    if (walk->initial && !started) {
        started = true;
        Q_EMIT libraryStarted(folderRows, noteRows);
    } else if (!folderRows.isEmpty() || !noteRows.isEmpty() || !removed.isEmpty()) {
        Q_EMIT libraryChanged(folderRows, noteRows, removed);
    }
    // A receiver may open another account; then this walk is over.
    if (walking != walk)
        return;
    // Once the library is listed, its search index is open and takes the bodies of each page, so a
    // large delta never holds every body. A listing walk keeps them until libraryListed.
    if (!walk->initial && !bodies.isEmpty()) {
        Q_EMIT searchBodiesReady(std::exchange(bodies, {}));
        if (walking != walk)
            return;
    }
    if (!page->more) {
        finishWalk(walk);
        return;
    }
    if (walk->initial)
        Q_EMIT loadProgress(true, walk->loaded, 0);
    if (walking == walk)
        walkPage(walk);
}

void JoplinServerSource::finishWalk(const std::shared_ptr<Walk> &walk)
{
    QStringList gone;
    if (walk->removesUnseen) {
        // A walk from the start lists every item that exists. The others are gone.
        QStringList ids = folders.keys() + notes.keys() + otherItems.keys() + unreadable.values();
        for (const auto &id : std::as_const(ids)) {
            if (!walk->seen.contains(id))
                forgetItem(id, gone);
        }
    }
    cursor = walk->cursor;
    walking.reset();
    unsaved = unsaved || !gone.isEmpty();
    saveToCache({{}, gone, std::nullopt}, true);
    const auto expected = generation;
    if (!gone.isEmpty())
        Q_EMIT libraryChanged({}, {}, gone);
    if (expected != generation)
        return;
    if (walk->initial) {
        Q_EMIT loadProgress(false, 0, 0);
        if (expected == generation) {
            listed = true;
            Q_EMIT libraryListed();
        }
        // The search index opens when the library is listed, so the bodies follow.
        if (expected == generation && cache.enabled()) {
            loadCachedBodies();
        } else {
            if (expected == generation && !bodies.isEmpty())
                Q_EMIT searchBodiesReady(std::exchange(bodies, {}));
            if (expected == generation)
                Q_EMIT searchLoadFinished(true);
        }
    } else if (!bodies.isEmpty()) {
        Q_EMIT searchBodiesReady(std::exchange(bodies, {}));
    }
    if (expected != generation)
        return;
    if (walk->skipped == 1)
        Q_EMIT failed(tr("Faristol skipped 1 item on the Joplin Server because it is not a valid Joplin item."));
    else if (walk->skipped > 1)
        Q_EMIT failed(tr("Faristol skipped %1 items on the Joplin Server because they are not valid Joplin items.").arg(walk->skipped));
    if (expected == generation && std::exchange(refreshAgain, false))
        refresh();
    if (expected == generation)
        answerWalkWaiters(nullptr, walk->serial);
}

void JoplinServerSource::walkFailed(const std::shared_ptr<Walk> &walk, const Problem &problem)
{
    walking.reset();
    refreshAgain = false;
    // The rows of the pages applied so far stay in the cache, and the next walk goes on after them.
    saveToCache({}, true);
    const auto expected = generation;
    if (walk->initial) {
        // The bodies wait for the walk that goes on from here and lists the library.
        Q_EMIT loadProgress(false, 0, 0);
    } else if (!bodies.isEmpty()) {
        // The rows of the pages applied so far stay, and the next refresh goes on after them.
        Q_EMIT searchBodiesReady(std::exchange(bodies, {}));
    }
    if (expected == generation)
        failLoad(problem);
}

void JoplinServerSource::fetchItem(const QString &id, ItemDone done, ProblemDone failed)
{
    Request request;
    request.path = contentPath(id + u".md"_s);
    call(
        request,
        [id, done](const Reply &reply) {
            done(parseItem(reply.body, id), true, reply.body);
        },
        [done, failed](const Problem &problem) {
            if (problem.httpStatus == 404)
                done(std::nullopt, false, {});
            else if (problem.status == WriteStatus::PayloadTooLarge)
                done(std::nullopt, true, {});
            else
                failed(problem);
        });
}

void JoplinServerSource::later(std::function<void()> call)
{
    QTimer::singleShot(0, this, [this, call = std::move(call), expected = generation]() {
        if (expected == generation)
            call();
    });
}

void JoplinServerSource::readNote(const QString &id, std::function<void(QVariantMap)> loaded, std::function<void(QString)> failed)
{
    if (account.serverUrl.isEmpty() || !itemId().match(id).hasMatch()) {
        QTimer::singleShot(0, this, [failed, missing = tr("Joplin Server has no note with this ID. It may have been deleted.")]() {
            failed(missing);
        });
        return;
    }
    // Offline, the cache answers first; a note that it does not have is asked from the server.
    if (isOffline && cache.enabled()) {
        readCachedNote(id, loaded, [this, id, loaded, failed]() {
            fetchNote(id, loaded, failed, false);
        });
        return;
    }
    fetchNote(id, loaded, failed, true);
}

void JoplinServerSource::fetchNote(const QString &id, std::function<void(QVariantMap)> loaded, std::function<void(QString)> failed, bool fromCache)
{
    fetchItem(
        id,
        [this, id, loaded, failed](std::optional<Item> item, bool found, const QByteArray &content) {
            if (!found || (item && item->type != noteType)) {
                failed(tr("Joplin Server has no note with this ID. It may have been deleted."));
            } else if (!item) {
                failed(tr("Faristol cannot read this note on the Joplin Server. It is not a valid Joplin item."));
            } else {
                // The cache keeps what the reader read, for the next time the server is gone.
                cache.write({{{id, content}}, {}, std::nullopt});
                loaded(forReader(item->fields));
            }
        },
        [this, id, loaded, failed, fromCache](const Problem &problem) {
            if (!goOffline(problem))
                connectionProblem(problem);
            if (!fromCache || !problem.unreachable || !cache.enabled()) {
                failed(problem.reason);
                return;
            }
            readCachedNote(id, loaded, [failed, reason = problem.reason]() {
                failed(reason);
            });
        });
}

void JoplinServerSource::readCachedNote(const QString &id, std::function<void(QVariantMap)> loaded, std::function<void()> missing)
{
    cache.readItem(id, [this, expected = generation, loaded, missing](std::optional<Item> item) {
        if (expected != generation)
            return;
        if (item && item->type == noteType)
            loaded(forReader(item->fields));
        else
            missing();
    });
}

void JoplinServerSource::loadNote(QString id, int requestId)
{
    readNote(
        id,
        [this, requestId](const QVariantMap &note) {
            Q_EMIT noteReady(requestId, note);
        },
        [this, requestId](const QString &reason) {
            Q_EMIT noteOpenFailed(requestId, reason);
        });
}

void JoplinServerSource::previewNote(QString id, int requestId)
{
    readNote(
        id,
        [this, requestId](QVariantMap note) {
            if (flag(note, u"deleted_time"_s))
                note.remove(u"body"_s);
            Q_EMIT notePreviewReady(requestId, note);
        },
        [this, requestId](const QString &reason) {
            Q_EMIT notePreviewFailed(requestId, reason);
        });
}

void JoplinServerSource::loadNotebook(QString id, int requestId)
{
    const auto found = folders.constFind(id);
    if (found == folders.cend() || flag(*found, u"deleted_time"_s)) {
        Q_EMIT notebookResolved(requestId, {}, tr("Could not load this note’s notebook from the Joplin Server."));
        return;
    }
    Q_EMIT notebookResolved(requestId, *found, {});
}

void JoplinServerSource::retrySearchLoad()
{
    // A cached library reads the bodies that the index does not hold again. Without a cache, a
    // walk gives every body it downloads to the index, so nothing waits for a retry.
    if (listed && cache.enabled())
        loadCachedBodies();
    else
        Q_EMIT searchLoadFinished(true);
}

void JoplinServerSource::saveNote(QString folder, QVariantMap original, QVariantMap edits)
{
    const auto id = original.value(u"id"_s).toString();
    writeNote(
        {std::move(folder), id, std::move(original), std::move(edits), {}, false},
        [] {
            return true;
        },
        [this](const WriteResult &result) {
            emitSaveResult(result);
        });
}

LibrarySource::Kind JoplinServerSource::kind() const
{
    return Kind::Server;
}

bool JoplinServerSource::supportsApiWrites() const
{
    // Each write refuses an encrypted library or a closed account itself (writeRefusal).
    return true;
}

LibrarySource::Capabilities JoplinServerSource::capabilities() const
{
    // Creating notebooks and the Trash run through the API pipeline (supportsApiWrites).
    const bool canWrite = writable() && !encrypted;
    return {.saveNotes = canWrite, .createNotebooks = canWrite, .trashNotebooks = canWrite, .openInJoplin = true};
}

QByteArray JoplinServerSource::accountDigest(const QString &serverUrl, const QString &email)
{
    const auto url = normalizedJoplinServerUrl(serverUrl);
    if (url.isEmpty())
        return {};
    // A digest, so the API journal and the cache folder name hold no email.
    return QCryptographicHash::hash((url + u'\n' + email.trimmed()).toUtf8(), QCryptographicHash::Sha256).toHex();
}

QByteArray JoplinServerSource::accountDigest() const
{
    return account.serverUrl.isEmpty() ? QByteArray() : accountDigest(account.serverUrl, account.email);
}

QByteArray JoplinServerSource::accountIdentity(const QByteArray &digest)
{
    return digest.isEmpty() ? QByteArray() : "joplin-server:" + digest;
}

QByteArray JoplinServerSource::mutationIdentity() const
{
    return accountIdentity(accountDigest());
}

void JoplinServerSource::discardCreateDraft()
{
    unconfirmedCreate.clear();
}

QString JoplinServerSource::unconfirmedNote() const
{
    return unconfirmedCreate;
}

bool JoplinServerSource::editable(const QVariantMap &note) const
{
    return writable() && forReader(note).value(u"editable"_s).toBool();
}

bool JoplinServerSource::writable() const
{
    return !account.serverUrl.isEmpty();
}

QVariantMap JoplinServerSource::forReader(QVariantMap note) const
{
    return joplinNoteForReader(std::move(note), writable() && !encrypted);
}

void JoplinServerSource::loadResource(QString id)
{
    if (account.serverUrl.isEmpty() || !validResourceId(id)) {
        QTimer::singleShot(0, this, [this, id]() {
            Q_EMIT resourceFailed(id, {}, tr("Joplin Server has no attachment with this ID."));
        });
        return;
    }
    // Offline, the cache answers first; a resource that it does not have is asked from the server.
    if (isOffline && cache.enabled()) {
        readCachedResource(id, [this, id]() {
            fetchResource(id, false);
        });
        return;
    }
    fetchResource(id, true);
}

void JoplinServerSource::fetchResource(const QString &id, bool fromCache)
{
    const auto fail = [this, id](const QString &title, const QString &reason) {
        Q_EMIT resourceFailed(id, title, reason);
    };
    fetchItem(
        id,
        [this, id, fail, fromCache](std::optional<Item> item, bool, const QByteArray &content) {
            if (!item || item->type != resourceType) {
                fail({}, tr("Joplin Server has no attachment with this ID."));
                return;
            }
            if (flag(item->fields, u"encryption_applied"_s) || flag(item->fields, u"encryption_blob_encrypted"_s)) {
                fail(resourceEntry(id, item->fields, {}).value(u"title"_s).toString(), tr("This attachment is encrypted."));
                return;
            }
            readBlob(id, item->fields, content, fromCache);
        },
        [this, id, fail, fromCache](const Problem &problem) {
            if (fromCache && problem.unreachable && cache.enabled()) {
                resourceUnreachable(id, problem);
                return;
            }
            if (!goOffline(problem))
                connectionProblem(problem);
            fail({}, problem.reason);
        });
}

void JoplinServerSource::resourceUnreachable(const QString &id, const Problem &problem)
{
    if (!goOffline(problem))
        connectionProblem(problem);
    readCachedResource(id, [this, id, reason = problem.reason]() {
        Q_EMIT resourceFailed(id, {}, reason);
    });
}

void JoplinServerSource::readCachedResource(const QString &id, std::function<void()> missing)
{
    cache.readResource(id, [this, id, missing, expected = generation](const JoplinServerCache::Resource &resource) {
        if (expected != generation)
            return;
        if (!resource.item || resource.item->type != resourceType || (resource.data.isEmpty() && resource.file.isEmpty())) {
            missing();
            return;
        }
        // The cache keeps only files that were not encrypted when the reader loaded them, and Library
        // copies a cached file without removing it.
        const auto &fields = resource.item->fields;
        if (resource.file.isEmpty())
            Q_EMIT resourceLoaded(id, resourceEntry(id, fields, resource.data));
        else
            Q_EMIT resourceLoaded(id, resourceFileEntry(id, fields, resource.file, false));
    });
}

void JoplinServerSource::readBlob(const QString &id, const QVariantMap &fields, const QByteArray &item, bool fromCache)
{
    const auto title = resourceEntry(id, fields, {}).value(u"title"_s).toString();
    const auto fail = [this, id, title](const QString &reason) {
        Q_EMIT resourceFailed(id, title, reason);
    };
    // An image is read into memory. A video or another file goes to a temporary file as it
    // arrives, and Library makes the session copy from it (JOPL-0184).
    const bool inMemory = readsIntoMemory(fields.value(u"mime"_s).toString());
    Request request;
    request.path = contentPath(u".resource/"_s + id);
    request.maxBytes = inMemory ? maxResourceSize : maxAttachmentSize;
    // The temporary file goes with the request unless Library takes it over.
    std::shared_ptr<Download> download;
    if (!inMemory)
        download = streamDownload(request);
    call(
        request,
        [this, id, fields, item, fail, download](const Reply &reply) {
            if (!download) {
                // An encrypted blob starts with Joplin's encryption header.
                if (reply.body.startsWith("JED01")) {
                    fail(tr("This attachment is encrypted."));
                    return;
                }
                cache.storeResource(id, item, reply.body);
                Q_EMIT resourceLoaded(id, resourceEntry(id, fields, reply.body));
                return;
            }
            const bool stored = download->finish(reply.body);
            if (download->encrypted()) {
                fail(tr("This attachment is encrypted."));
                return;
            }
            if (!stored) {
                fail(tr("Faristol cannot make a copy of this attachment to show it."));
                return;
            }
            download->file->close();
            const auto loaded = [this, id, fields, download]() {
                // Library takes the file over and removes it after the copy.
                download->file->setAutoRemove(false);
                Q_EMIT resourceLoaded(id, resourceFileEntry(id, fields, download->file->fileName(), true));
            };
            if (!cache.enabled()) {
                loaded();
                return;
            }
            // The cache copies the file before Library takes it over. When the account changes
            // first, the temporary file goes with the last copy of `loaded`.
            cache.storeResourceFile(id, item, download->file->fileName(), [this, loaded, expected = generation]() {
                if (expected == generation)
                    loaded();
            });
        },
        [this, id, fail, download, fromCache](const Problem &problem) {
            if (download && download->writeFailed)
                fail(tr("Faristol cannot make a copy of this attachment to show it."));
            else if (problem.status == WriteStatus::PayloadTooLarge)
                fail(tr("This attachment is too large to show."));
            else if (problem.httpStatus == 404)
                fail(tr("The Joplin Server does not have this attachment’s file yet."));
            else if (fromCache && problem.unreachable && cache.enabled())
                resourceUnreachable(id, problem);
            else {
                if (!goOffline(problem))
                    connectionProblem(problem);
                fail(problem.reason);
            }
        });
}

std::shared_ptr<JoplinServerSource::Download> JoplinServerSource::streamDownload(Request &request)
{
    auto download = std::make_shared<Download>();
    download->writeFailed = !download->file->open();
    request.started = [download](QNetworkReply *reply) {
        // Qt's network thread stops reading from the socket while this much waits here.
        reply->setReadBufferSize(1024 * 1024);
        connect(reply, &QIODevice::readyRead, reply, [reply, download]() {
            // An answer that is not the file, such as a refused session, stays in the reply.
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() / 100 != 2)
                return;
            if (!download->add(reply->readAll()))
                reply->abort();
        });
    };
    return download;
}

void JoplinServerSource::readApiAttachment(const QString &id, bool download, StillCurrent current, AttachmentDone done)
{
    // The pending write answers once, also when close drops the requests.
    const auto file = std::make_shared<std::unique_ptr<QFile>>();
    const auto pending = startWrite([done = std::move(done), file](WriteResult result) {
        done(result.status, std::move(result.note), result.status == WriteStatus::Confirmed ? std::move(*file) : nullptr);
    });
    if (!current()) {
        finishWrite(pending, {WriteStatus::LibraryChanged, {}, {}});
        return;
    }
    if (!writable() || !validResourceId(id)) {
        finishWrite(pending, {WriteStatus::ItemNotFound, {}, {}});
        return;
    }
    fetchItem(
        id,
        [this, id, download, current, pending, file](std::optional<Item> item, bool, const QByteArray &) {
            if (!current()) {
                finishWrite(pending, {WriteStatus::LibraryChanged, {}, {}});
                return;
            }
            if (!item || item->type != resourceType || flag(item->fields, u"encryption_applied"_s) || flag(item->fields, u"encryption_blob_encrypted"_s)
                || flag(item->fields, u"is_locked"_s)) {
                finishWrite(pending, {WriteStatus::ItemNotFound, {}, {}});
                return;
            }
            auto metadata = resourceEntry(id, item->fields, {});
            metadata.remove(u"data"_s);
            bool known = false;
            const auto size = item->fields.value(u"size"_s).toLongLong(&known);
            const auto limit = readsIntoMemory(metadata.value(u"mime"_s).toString().toLower()) ? maxResourceSize : maxAttachmentSize;
            if (!download) {
                // The metadata gives the size that Joplin recorded, as Web Clipper does.
                if (!known || size < 0) {
                    finishWrite(pending, {WriteStatus::BackendUnavailable, {}, {}});
                    return;
                }
                metadata.insert(u"size"_s, size);
                finishWrite(pending, {WriteStatus::Confirmed, std::move(metadata), {}});
                return;
            }
            if (known && size > limit) {
                finishWrite(pending, {WriteStatus::AttachmentTooLarge, {}, {}});
                return;
            }
            downloadAttachment(id, std::move(metadata), limit, current, pending, file);
        },
        [this, pending](const Problem &problem) {
            finishWrite(pending, readFailure(problem));
        });
}

void JoplinServerSource::downloadAttachment(const QString &id,
                                            QVariantMap metadata,
                                            qint64 limit,
                                            StillCurrent current,
                                            const std::shared_ptr<PendingWrite> &pending,
                                            const std::shared_ptr<std::unique_ptr<QFile>> &file)
{
    const WriteResult copyFailed{WriteStatus::BackendUnavailable, {}, tr("Faristol cannot make a copy of this attachment.")};
    Request request;
    request.path = contentPath(u".resource/"_s + id);
    request.maxBytes = limit;
    const auto download = streamDownload(request);
    if (download->writeFailed) {
        finishWrite(pending, copyFailed);
        return;
    }
    call(
        request,
        [this, metadata, current, pending, file, download, copyFailed](const Reply &reply) {
            if (!current()) {
                finishWrite(pending, {WriteStatus::LibraryChanged, {}, {}});
                return;
            }
            const bool stored = download->finish(reply.body);
            // An encrypted file is no attachment that Faristol can give, as in a sync folder.
            if (download->encrypted()) {
                finishWrite(pending, {WriteStatus::ItemNotFound, {}, {}});
                return;
            }
            if (!stored || !download->file->seek(0)) {
                finishWrite(pending, copyFailed);
                return;
            }
            auto answer = metadata;
            answer.insert(u"size"_s, download->file->size());
            *file = std::move(download->file);
            finishWrite(pending, {WriteStatus::Confirmed, std::move(answer), {}});
        },
        [this, pending, download, copyFailed](const Problem &problem) {
            if (download->writeFailed)
                finishWrite(pending, copyFailed);
            else if (problem.status == WriteStatus::PayloadTooLarge)
                finishWrite(pending, {WriteStatus::AttachmentTooLarge, {}, {}});
            else if (problem.httpStatus == 404)
                finishWrite(pending, {WriteStatus::ItemNotFound, {}, {}});
            else
                finishWrite(pending, readFailure(problem));
        });
}

void JoplinServerSource::deleteUnlinkedResource(QString id, QString)
{
    QTimer::singleShot(0, this, [this, id]() {
        Q_EMIT resourceDeleted(id, false);
    });
}

QVariantList JoplinServerSource::shownFolders(const QHash<QString, QVariantMap> &folders)
{
    QVariantList rows;
    for (const auto &folder : folders) {
        if (!flag(folder, u"deleted_time"_s))
            rows.append(folder);
    }
    return rows;
}

QVariantList JoplinServerSource::shownNotes(const QHash<QString, QVariantMap> &notes, bool canWrite)
{
    QVariantList rows;
    for (const auto &note : notes) {
        if (listedJoplinNote(note))
            rows.append(joplinNoteForReader(note, canWrite));
    }
    return rows;
}

QVariantMap JoplinServerSource::bodyEntry(const QVariantMap &row)
{
    if (!row.contains(u"body"_s) || flag(row, u"deleted_time"_s))
        return {};
    auto entry = searchBodyEntry(row);
    entry.insert(u"stamp"_s, bodyStamp(row.value(u"updated_time"_s).toLongLong()));
    return entry;
}

void JoplinServerSource::listFolders(RowsReady ready, Failure)
{
    ready(shownFolders(folders));
}

void JoplinServerSource::listNotes(RowsReady ready, Failure)
{
    ready(shownNotes(notes, writable() && !encrypted));
}

void JoplinServerSource::searchBodies(QVariantList rows)
{
    QVariantMap entries;
    for (const auto &row : std::as_const(rows)) {
        const auto id = row.toMap().value(u"id"_s).toString();
        if (const auto body = bodies.constFind(id); body != bodies.cend())
            entries.insert(id, *body);
    }
    bodies.clear();
    if (!entries.isEmpty())
        Q_EMIT searchBodiesReady(entries);
    Q_EMIT searchLoadFinished(true);
}
