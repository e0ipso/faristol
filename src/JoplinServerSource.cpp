#include "JoplinServerSource.h"
#include "JoplinServerCredentials.h"
#include "SyncTarget.h"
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
using CredentialResult = JoplinServerCredentials::Result;
using CredentialStatus = JoplinServerCredentials::Status;
using CredentialStorage = JoplinServerCredentials::Storage;

// A larger item is not one that Faristol can show, as in a sync folder. A delta page or a session
// answer is far smaller.
constexpr qint64 maxItemSize = 32 * 1024 * 1024;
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

// The only delta names that are notebooks and notes. locks/, temp/, .resource/ and info.json are not.
const QRegularExpression &deltaItemName()
{
    static const QRegularExpression pattern(u"^[0-9a-fA-F]{32}\\.md$"_s);
    return pattern;
}

// The content route of the item `name` at the account root.
QString contentPath(const QString &name)
{
    return u"api/items/root:/"_s + name + u":/content"_s;
}

bool flag(const QVariantMap &item, const QString &key)
{
    return item.value(key).toLongLong() != 0;
}
}

struct JoplinServerSource::Request {
    QByteArray method = "GET";
    // The path under the server URL, without a leading slash.
    QString path;
    // The delta cursor. It is sent only when it is not empty.
    QString cursor;
    QByteArray body;
    // A reply that grows past this many bytes stops.
    qint64 maxBytes = maxItemSize;
    // Runs with each reply when it starts (see RequestQueue::Call::started).
    std::function<void(QNetworkReply *)> started;
    // The request was sent again after a new sign-in.
    bool repeated = false;
};

struct JoplinServerSource::Reply {
    int status = 0;
    QNetworkReply::NetworkError error = QNetworkReply::NoError;
    // What the reply holds at its end. A streamed reply has passed the rest on already.
    QByteArray body;
    bool tooLarge = false;
};

struct JoplinServerSource::Problem {
    WriteStatus status = WriteStatus::BackendUnavailable;
    QString reason;
    // The HTTP status, or 0 when no answer came.
    int httpStatus = 0;
    // The `code` of a JSON error answer, such as "resyncRequired".
    QString code{};
};

struct JoplinServerSource::Walk {
    // The first walk of the account: it starts the library and reports its progress.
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
    // Downloaded IDs that the server no longer has, and the ones that are not valid items.
    QSet<QString> missing;
    QSet<QString> invalid;
    QString next;
    bool more = false;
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
    account = {normalizedJoplinServerUrl(serverUrl), email.trimmed(), {}, {}};
    if (!password.isEmpty()) {
        // The password stays in memory only until the store says where it keeps it.
        account.password = password;
        signIn(
            password,
            [this]() {
                saveSession();
                loadInfo();
            },
            [this](const Problem &problem) {
                account.password.clear();
                failLoad(problem);
            });
        return {};
    }
    if (!store) {
        later([this]() {
            failLoad(passwordProblem());
        });
        return {};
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
    return {};
}

void JoplinServerSource::close()
{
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
    cursor.clear();
    refreshAgain = false;
    folders.clear();
    notes.clear();
    otherItems.clear();
    bodies.clear();
    if (loading)
        Q_EMIT loadProgress(false, 0, 0);
}

void JoplinServerSource::refresh()
{
    if (!started)
        return;
    if (walking) {
        refreshAgain = true;
        return;
    }
    startWalk(false, cursor.isEmpty());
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
    if (!request.body.isEmpty())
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
            sessionRefused(request, sentSession, done, failed);
            return;
        }
        if (reply.error == QNetworkReply::NoError && reply.status / 100 == 2 && !reply.tooLarge) {
            reported = false;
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
    if (reply.tooLarge) {
        problem.status = WriteStatus::PayloadTooLarge;
        problem.reason = tr("The Joplin Server sent more data than Faristol reads for one item.");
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
    const auto expected = generation;
    connectionProblem(problem);
    if (expected == generation)
        Q_EMIT failed(problem.reason);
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
            const auto &url = account.serverUrl;
            QString reason;
            switch (info.problem) {
            case SyncTarget::InfoProblem::None:
                break;
            case SyncTarget::InfoProblem::Invalid:
                reason = tr("The info.json file of the Joplin Server account at %1 is not valid Joplin sync data. Sync the account with Joplin Desktop, then "
                            "try again.")
                             .arg(url);
                break;
            case SyncTarget::InfoProblem::Older:
                reason = tr("The Joplin Server account at %1 uses an older Joplin sync format. Sync it once with a current Joplin Desktop to upgrade it, "
                            "then try again.")
                             .arg(url);
                break;
            case SyncTarget::InfoProblem::Newer:
                reason =
                    tr("The Joplin Server account at %1 uses a newer Joplin sync format than Faristol supports. Update Faristol, then try again.").arg(url);
                break;
            case SyncTarget::InfoProblem::NewerJoplin:
                reason = tr("The Joplin Server account at %1 needs a Joplin version newer than %2, the latest Faristol supports. Update Faristol, then "
                            "try again.")
                             .arg(url, QLatin1StringView(SyncTarget::validatedJoplinVersion));
                break;
            }
            if (!reason.isEmpty()) {
                failLoad({WriteStatus::InvalidRequest, reason, reply.status});
                return;
            }
            encrypted = info.encrypted;
            startWalk(true, true);
        },
        [this](const Problem &problem) {
            // A new account has no info.json until a Joplin client syncs to it. Faristol can read
            // such an account (docs/research/joplin-server-sync.md, "info.json, encryption and shares").
            if (problem.httpStatus == 404) {
                startWalk(true, true);
                return;
            }
            failLoad(problem);
        });
}

void JoplinServerSource::startWalk(bool initial, bool fromStart)
{
    auto walk = std::make_shared<Walk>();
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
            [this, walk, page, id](std::optional<Item> item, bool found) {
                if (walking != walk)
                    return;
                --page->running;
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
    bodies.remove(id);
    if (shown)
        removed.append(id);
}

void JoplinServerSource::applyItem(const QString &id, const Item &item, QVariantList &folderRows, QVariantList &noteRows, QStringList &removed)
{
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
        // The body goes to the search index once; the library keeps the metadata only (JOPL-0208).
        if (row.contains(u"body"_s) && !flag(row, u"deleted_time"_s)) {
            auto entry = searchBodyEntry(row);
            entry.insert(u"stamp"_s, QString(u"server:"_s + QString::number(row.value(u"updated_time"_s).toLongLong())));
            bodies.insert(id, entry);
        } else {
            bodies.remove(id);
        }
        auto metadata = item.fields;
        metadata.remove(u"body"_s);
        metadata.remove(cipherText);
        notes.insert(id, metadata);
        row.remove(u"body"_s);
        if (listedJoplinNote(metadata))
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
    for (const auto &id : std::as_const(page->order)) {
        if (page->deleted.value(id) || page->missing.contains(id)) {
            // A download that finds no item comes after a delete that the next delta lists.
            walk->seen.remove(id);
            forgetItem(id, removed);
            continue;
        }
        walk->seen.insert(id);
        if (page->invalid.contains(id)) {
            // An item that Faristol cannot read keeps the row it had, as in a sync folder.
            ++walk->skipped;
            continue;
        }
        if (const auto item = page->items.constFind(id); item != page->items.cend())
            applyItem(id, *item, folderRows, noteRows, removed);
    }
    walk->loaded += int(page->items.size());
    walk->cursor = page->next;
    // Joplin keeps the cursor after each page that it applies. A walk that removes the rows it does
    // not see keeps it at the end, once those rows have left.
    if (!walk->removesUnseen)
        cursor = page->next;

    if (walk->initial && !started) {
        started = true;
        Q_EMIT libraryStarted(folderRows, noteRows);
    } else if (!folderRows.isEmpty() || !noteRows.isEmpty() || !removed.isEmpty()) {
        Q_EMIT libraryChanged(folderRows, noteRows, removed);
    }
    // A receiver may open another account; then this walk is over.
    if (walking != walk)
        return;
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
        QStringList ids = folders.keys() + notes.keys() + otherItems.keys();
        for (const auto &id : std::as_const(ids)) {
            if (!walk->seen.contains(id))
                forgetItem(id, gone);
        }
    }
    cursor = walk->cursor;
    walking.reset();
    const auto expected = generation;
    if (!gone.isEmpty())
        Q_EMIT libraryChanged({}, {}, gone);
    if (expected != generation)
        return;
    if (walk->initial) {
        Q_EMIT loadProgress(false, 0, 0);
        if (expected == generation)
            Q_EMIT libraryListed();
        // The search index opens when the library is listed, so the bodies follow.
        if (expected == generation && !bodies.isEmpty())
            Q_EMIT searchBodiesReady(std::exchange(bodies, {}));
        if (expected == generation)
            Q_EMIT searchLoadFinished(true);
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
}

void JoplinServerSource::walkFailed(const std::shared_ptr<Walk> &walk, const Problem &problem)
{
    walking.reset();
    refreshAgain = false;
    const auto expected = generation;
    if (walk->initial) {
        // The library was never listed, so the search index never takes these bodies.
        bodies.clear();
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
            done(parseItem(reply.body, id), true);
        },
        [done, failed](const Problem &problem) {
            if (problem.httpStatus == 404)
                done(std::nullopt, false);
            else if (problem.status == WriteStatus::PayloadTooLarge)
                done(std::nullopt, true);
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
    const auto missing = tr("Joplin Server has no note with this ID. It may have been deleted.");
    if (account.serverUrl.isEmpty() || !itemId().match(id).hasMatch()) {
        QTimer::singleShot(0, this, [failed, missing]() {
            failed(missing);
        });
        return;
    }
    fetchItem(
        id,
        [this, loaded, failed, missing](std::optional<Item> item, bool found) {
            if (!found || (item && item->type != noteType))
                failed(missing);
            else if (!item)
                failed(tr("Faristol cannot read this note on the Joplin Server. It is not a valid Joplin item."));
            else
                loaded(forReader(item->fields));
        },
        [this, failed](const Problem &problem) {
            connectionProblem(problem);
            failed(problem.reason);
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
    // A walk gives every body it downloads to the index, so nothing waits for a retry.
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

void JoplinServerSource::writeNote(NoteWrite, StillCurrent, WriteDone done)
{
    done({WriteStatus::ReadOnly, {}, tr("Faristol cannot save notes to a Joplin Server library yet. Edit them in Joplin.")});
}

LibrarySource::Kind JoplinServerSource::kind() const
{
    return Kind::Server;
}

LibrarySource::Capabilities JoplinServerSource::capabilities() const
{
    const bool writes = writable() && !encrypted;
    return {.saveNotes = writes, .createNotebooks = writes, .trashNotebooks = writes, .openInJoplin = true};
}

QByteArray JoplinServerSource::mutationIdentity() const
{
    if (account.serverUrl.isEmpty())
        return {};
    // A digest, so the API journal that keeps the identity holds no email.
    return "joplin-server:" + QCryptographicHash::hash((account.serverUrl + u'\n' + account.email).toUtf8(), QCryptographicHash::Sha256).toHex();
}

void JoplinServerSource::discardCreateDraft()
{
}

QString JoplinServerSource::unconfirmedNote() const
{
    return {};
}

bool JoplinServerSource::editable(const QVariantMap &note) const
{
    return writable() && forReader(note).value(u"editable"_s).toBool();
}

bool JoplinServerSource::writable() const
{
    return false;
}

QVariantMap JoplinServerSource::forReader(QVariantMap note) const
{
    return joplinNoteForReader(std::move(note), writable() && !encrypted);
}

void JoplinServerSource::loadResource(QString id)
{
    const auto fail = [this, id](const QString &title, const QString &reason) {
        Q_EMIT resourceFailed(id, title, reason);
    };
    const auto missing = tr("Joplin Server has no attachment with this ID.");
    if (account.serverUrl.isEmpty() || !validResourceId(id)) {
        QTimer::singleShot(0, this, [fail, missing]() {
            fail({}, missing);
        });
        return;
    }
    fetchItem(
        id,
        [this, id, fail, missing](std::optional<Item> item, bool) {
            if (!item || item->type != resourceType) {
                fail({}, missing);
                return;
            }
            if (flag(item->fields, u"encryption_applied"_s) || flag(item->fields, u"encryption_blob_encrypted"_s)) {
                fail(resourceEntry(id, item->fields, {}).value(u"title"_s).toString(), tr("This attachment is encrypted."));
                return;
            }
            readBlob(id, item->fields);
        },
        [this, fail](const Problem &problem) {
            connectionProblem(problem);
            fail({}, problem.reason);
        });
}

void JoplinServerSource::readBlob(const QString &id, const QVariantMap &fields)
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
    // The first bytes of the file: an encrypted blob starts with Joplin's encryption header.
    auto head = std::make_shared<QByteArray>();
    auto writeFailed = std::make_shared<bool>(false);
    std::shared_ptr<QTemporaryFile> download;
    if (!inMemory) {
        // The temporary file goes with the request unless Library takes it over.
        download = std::make_shared<QTemporaryFile>(QDir::tempPath() + u"/faristol-download-XXXXXX"_s);
        *writeFailed = !download->open();
        request.started = [download, head, writeFailed](QNetworkReply *reply) {
            // Qt's network thread stops reading from the socket while this much waits here.
            reply->setReadBufferSize(1024 * 1024);
            connect(reply, &QIODevice::readyRead, reply, [reply, download, head, writeFailed]() {
                // An answer that is not the file, such as a refused session, stays in the reply.
                if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() / 100 != 2)
                    return;
                const auto chunk = reply->readAll();
                if (head->size() < 5)
                    head->append(chunk.left(5 - head->size()));
                if (!*writeFailed && download->write(chunk) != chunk.size())
                    *writeFailed = true;
                if (*writeFailed)
                    reply->abort();
            });
        };
    }
    call(
        request,
        [this, id, fields, fail, download, head, writeFailed](const Reply &reply) {
            if (head->size() < 5)
                head->append(reply.body.left(5 - head->size()));
            if (head->startsWith("JED01")) {
                fail(tr("This attachment is encrypted."));
                return;
            }
            if (!download) {
                Q_EMIT resourceLoaded(id, resourceEntry(id, fields, reply.body));
                return;
            }
            if (*writeFailed || download->write(reply.body) != reply.body.size() || !download->flush()) {
                fail(tr("Faristol cannot make a copy of this attachment to show it."));
                return;
            }
            download->close();
            // Library takes the file over and removes it after the copy.
            download->setAutoRemove(false);
            Q_EMIT resourceLoaded(id, resourceFileEntry(id, fields, download->fileName(), true));
        },
        [this, fail, writeFailed](const Problem &problem) {
            if (*writeFailed)
                fail(tr("Faristol cannot make a copy of this attachment to show it."));
            else if (problem.status == WriteStatus::PayloadTooLarge)
                fail(tr("This attachment is too large to show."));
            else if (problem.httpStatus == 404)
                fail(tr("The Joplin Server does not have this attachment’s file yet."));
            else {
                connectionProblem(problem);
                fail(problem.reason);
            }
        });
}

void JoplinServerSource::createResource(QByteArray, QVariantMap, int requestId)
{
    QTimer::singleShot(0, this, [this, requestId]() {
        Q_EMIT resourceCreateFailed(requestId, tr("Faristol cannot add attachments to a Joplin Server library yet."));
    });
}

void JoplinServerSource::deleteUnlinkedResource(QString id, QString)
{
    QTimer::singleShot(0, this, [this, id]() {
        Q_EMIT resourceDeleted(id, false);
    });
}

void JoplinServerSource::listFolders(RowsReady ready, Failure)
{
    QVariantList rows;
    for (const auto &folder : std::as_const(folders)) {
        if (!flag(folder, u"deleted_time"_s))
            rows.append(folder);
    }
    ready(rows);
}

void JoplinServerSource::listNotes(RowsReady ready, Failure)
{
    QVariantList rows;
    for (const auto &note : std::as_const(notes)) {
        if (listedJoplinNote(note))
            rows.append(forReader(note));
    }
    ready(rows);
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
