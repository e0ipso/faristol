#include "JoplinServerSource.h"
#include "FaristolMcpOAuth.h"
#include "FaristolServer.h"
#include "JoplinServerCredentials.h"
#include "Library.h"
#include "LibraryOperations.h"
#include "SearchIndex.h"
#include "apihttpsclient.h"
#include "joplinserverfixture.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFuture>
#include <QHttpHeaders>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <memory>
#include <optional>
#include <sys/stat.h>

using namespace Qt::StringLiterals;
using FaristolTest::FixtureHttpsClient;
using FaristolTest::HttpsResponse;
using FaristolTest::JoplinServerFixture;
using Status = LibrarySource::WriteStatus;

namespace
{
const auto email = u"reader@faristol.test"_s;
const auto password = u"fixture-password"_s;
constexpr int timeout = 10000;

using KeyringEntries = std::shared_ptr<QHash<QString, QByteArray>>;

// A keyring in memory. An unavailable keyring refuses every call, so the store falls back to its
// owner-only file, which keeps no password.
class MemoryKeyring final : public JoplinServerCredentials::Keyring
{
public:
    MemoryKeyring(bool available, KeyringEntries entries)
        : m_available(available)
        , m_entries(std::move(entries))
    {
    }

    void read(const QString &key, Answer answer) override
    {
        if (!m_available)
            return answer(Outcome::Unavailable, {});
        const auto entry = m_entries->constFind(key);
        entry == m_entries->cend() ? answer(Outcome::NotFound, {}) : answer(Outcome::Ok, *entry);
    }

    void write(const QString &key, const QByteArray &secret, Answer answer) override
    {
        if (!m_available)
            return answer(Outcome::Unavailable, {});
        m_entries->insert(key, secret);
        answer(Outcome::Ok, {});
    }

    void remove(const QString &key, Answer answer) override
    {
        if (!m_available)
            return answer(Outcome::Unavailable, {});
        answer(m_entries->remove(key) ? Outcome::Ok : Outcome::NotFound, {});
    }

private:
    bool m_available;
    KeyringEntries m_entries;
};

// A store whose keyring keeps `entries`, so a later store with the same entries finds the sign-in,
// as the keyring keeps it across runs of the app.
std::unique_ptr<JoplinServerCredentials>
memoryStore(const QString &directory, bool keyring, KeyringEntries entries = std::make_shared<QHash<QString, QByteArray>>())
{
    return std::make_unique<JoplinServerCredentials>(directory, std::make_unique<MemoryKeyring>(keyring, std::move(entries)));
}

// Runs `call` with a callback and returns the first value that the callback gets, or nothing when
// none comes within the timeout.
template<typename T, typename Call>
std::optional<T> awaitValue(Call &&call)
{
    const auto result = std::make_shared<std::optional<T>>();
    call([result](T value) {
        if (!*result)
            *result = std::move(value);
    });
    if (!QTest::qWaitFor(
            [result]() {
                return result->has_value();
            },
            timeout))
        return std::nullopt;
    return *result;
}

std::optional<JoplinServerCredentials::Result> storedCredentials(JoplinServerCredentials &store, const QString &serverUrl)
{
    return awaitValue<JoplinServerCredentials::Result>([&](const auto &done) {
        store.load(serverUrl, email, done);
    });
}

// The permission bits of every file and folder under `root`, and of `root` itself, by path.
QHash<QString, mode_t> fileModes(const QString &root)
{
    QHash<QString, mode_t> modes;
    QStringList paths{root};
    QDirIterator entries(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (entries.hasNext())
        paths.append(entries.next());
    for (const auto &path : std::as_const(paths)) {
        struct stat info{};
        if (lstat(QFile::encodeName(path).constData(), &info) == 0)
            modes.insert(path, info.st_mode);
    }
    return modes;
}

// The note IDs that a search for `term` finds in the open library.
QStringList searchHits(Library &library, const QString &term)
{
    auto *index = library.searchIndex();
    QSignalSpy results(index, &SearchIndex::resultsReady);
    const auto generation = index->search(term, 10, 0);
    if (!QTest::qWaitFor(
            [&results]() {
                return !results.isEmpty();
            },
            timeout)
        || results.first().at(0).toInt() != generation)
        return {};
    QStringList ids;
    for (const auto &hit : results.first().at(2).toList())
        ids.append(hit.toMap().value(u"id"_s).toString());
    return ids;
}

// The note `id` as loadNote gives it, or an empty map.
template<typename Source>
QVariantMap loadedNote(Source &source, const QString &id)
{
    QSignalSpy ready(&source, &Source::noteReady);
    source.loadNote(id, 1);
    if (!QTest::qWaitFor(
            [&ready]() {
                return !ready.isEmpty();
            },
            timeout))
        return {};
    return ready.first().at(1).toMap();
}

QString itemName(const QString &id)
{
    return id + u".md"_s;
}

QString notePath(const QString &id)
{
    return u"/v1/notes/"_s + id;
}

// The field `name` of the item `id` as the fake server stores it, or "no item".
QString storedField(const JoplinServerFixture &server, const QString &id, const QString &name)
{
    const auto item = JoplinItemCodec::parseItem(server.content(itemName(id)).toUtf8(), id);
    return item ? item->fields.value(name).toString() : u"no item"_s;
}

// Puts the stored items `ids` in the share `shareId`, as the server does when a person shares
// their notebook.
void shareRemotely(JoplinServerFixture &server, const QStringList &ids, const QString &shareId)
{
    for (const auto &id : ids)
        server.editRemotely(itemName(id), server.content(itemName(id)).replace(u"\nshare_id: \n"_s, u"\nshare_id: "_s + shareId + u'\n'));
}

// Shares the fixture's notebook and its notes as "share-a", and adds the notebooks `sharedChild`
// and `sharedSibling` inside it (also "share-a") and the unshared top-level notebook `unshared`.
const auto sharedChild = u"c1000000000000000000000000000001"_s;
const auto sharedSibling = u"c1000000000000000000000000000002"_s;
const auto unshared = u"c1000000000000000000000000000003"_s;
void seedShares(JoplinServerFixture &server)
{
    const auto notebook = JoplinServerFixture::notebookId();
    shareRemotely(server, QStringList{notebook} + JoplinServerFixture::noteIds(), u"share-a"_s);
    const auto addFolder = [&server](const QString &id, const QString &parent, const QString &title, const QString &shareId) {
        server.editRemotely(itemName(id),
                            QString::fromUtf8(JoplinItemCodec::newFolderContent(id, parent, title, QDateTime::currentMSecsSinceEpoch(), shareId)));
    };
    addFolder(sharedChild, notebook, u"Shared child"_s, u"share-a"_s);
    addFolder(sharedSibling, notebook, u"Shared sibling"_s, u"share-a"_s);
    addFolder(unshared, {}, u"Unshared"_s, {});
}

Status connectionStatus(const QSignalSpy &spy)
{
    return spy.isEmpty() ? Status::Confirmed : spy.last().at(0).value<Status>();
}

// A server source with a credential store, and the rows its signals give, as Library keeps them.
struct Client {
    explicit Client(bool keyring = true)
    {
        store = memoryStore(directory.path(), keyring);
        source.setCredentialStore(store.get());
        QObject::connect(&source, &LibrarySource::libraryStarted, &source, [this](const QVariantList &, const QVariantList &noteList) {
            notes.clear();
            upsert(noteList);
        });
        QObject::connect(&source,
                         &LibrarySource::libraryChanged,
                         &source,
                         [this](const QVariantList &, const QVariantList &noteList, const QStringList &removed) {
                             upsert(noteList);
                             for (const auto &id : removed)
                                 notes.remove(id);
                         });
        QObject::connect(&source, &LibrarySource::searchBodiesReady, &source, [this](const QVariantMap &entries) {
            bodies.insert(entries);
        });
    }

    void upsert(const QVariantList &noteList)
    {
        for (const auto &row : noteList)
            notes.insert(row.toMap().value(u"id"_s).toString(), row.toMap());
    }

    // Opens the account with the password and waits until the library is listed.
    bool list(const QString &url)
    {
        const auto before = listed.count();
        return source.open(url, email, password).isEmpty()
            && QTest::qWaitFor(
                   [this, before]() {
                       return listed.count() > before;
                   },
                   timeout);
    }

    QTemporaryDir directory;
    std::unique_ptr<JoplinServerCredentials> store;
    JoplinServerSource source;
    QSignalSpy started{&source, &LibrarySource::libraryStarted};
    QSignalSpy listed{&source, &LibrarySource::libraryListed};
    QSignalSpy failures{&source, &LibrarySource::failed};
    QSignalSpy connection{&source, &JoplinServerSource::connectionFailed};
    QHash<QString, QVariantMap> notes;
    QVariantMap bodies;
};

// A Library on `directory` whose credential store keeps the sign-in in `keyring`, so a later
// library with the same directory and keyring starts as after a restart of the app.
struct ServerLibrary : Library {
    explicit ServerLibrary(const QTemporaryDir &directory, KeyringEntries keyring = std::make_shared<QHash<QString, QByteArray>>())
        : Library(nullptr, nullptr, directory.path())
    {
        setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true, std::move(keyring)));
    }

    // Signs in with the password and waits until the search index holds every body.
    bool load(const QString &url)
    {
        QSignalSpy finished(this, &LibraryOperations::searchLoadFinished);
        return connectServer(url, email, password).isEmpty()
            && QTest::qWaitFor(
                   [&finished]() {
                       return !finished.isEmpty();
                   },
                   timeout)
            && finished.first().at(0).toBool();
    }
};

// Saves `edits` to the note `original` from the editor and returns the status of the answer.
std::optional<Status> save(LibrarySource &source, const QVariantMap &original, const QVariantMap &edits)
{
    const auto result = awaitValue<LibrarySource::WriteResult>([&](const auto &done) {
        source.writeNote(
            {JoplinServerFixture::notebookId(), original.value(u"id"_s).toString(), original, edits, {}, false},
            [] {
                return true;
            },
            done);
    });
    return result ? std::optional(result->status) : std::nullopt;
}

// Moves the note `id` to `notebook` from the desktop and returns the noteMoveFinished entry, or an
// empty map.
QVariantMap moveNote(Library &library, const QString &id, const QString &notebook)
{
    QSignalSpy finished(&library, &Library::noteMoveFinished);
    const auto requestId = library.moveNote(id, notebook, {});
    if (!QTest::qWaitFor(
            [&finished]() {
                return !finished.isEmpty();
            },
            timeout))
        return {};
    return finished.first().at(0).toString() == requestId ? finished.first().at(1).toMap() : QVariantMap();
}

// Moves the notebook `id` into `parent` from the desktop and returns the notebookMoveFinished entry,
// or an empty map.
QVariantMap moveNotebook(Library &library, const QString &id, const QString &parent)
{
    QSignalSpy finished(&library, &Library::notebookMoveFinished);
    const auto requestId = library.moveNotebook(id, parent, {});
    if (!QTest::qWaitFor(
            [&finished]() {
                return !finished.isEmpty();
            },
            timeout))
        return {};
    return finished.first().at(0).toString() == requestId ? finished.first().at(1).toMap() : QVariantMap();
}

// Writes the planned item `plan` and returns the status of the answer.
std::optional<Status> writePlanned(LibrarySource &source, const LibrarySource::PlannedCreate &plan, bool confirmOnly = false)
{
    const auto result = awaitValue<LibrarySource::WriteResult>([&](const auto &done) {
        source.writePlannedCreate(
            plan,
            confirmOnly,
            [] {
                return true;
            },
            done);
    });
    return result ? std::optional(result->status) : std::nullopt;
}

// The HTTP status and the API error code of a response, such as "412 stale_revision".
QString errorCode(const HttpsResponse &response)
{
    return QString::number(response.status) + u' ' + response.body.value(u"code"_s).toString();
}

// The HTTPS API and MCP over a server source on the fake server, with one client that may write
// in the fixture's notebook through REST and MCP.
struct ServerApi {
    ServerApi()
        : store(memoryStore(directory.filePath(u"sign-in"_s), false))
        , library(source, directory.filePath(u"index"_s), u"server-api"_s)
        // MCP with OAuth, so a registered client gets an MCP token with client_credentials.
        , listener({},
                   FaristolMcpOAuth::Configuration{{u"faristol-server-fixture"_s, u"Server fixture"_s, QUrl(u"http://127.0.0.1:49152/callback"_s)},
                                                   [](const FaristolMcpOAuth::ConsentRequest &) {
                                                       return QtFuture::makeReadyValueFuture(std::optional<FaristolMcpOAuth::Grant>());
                                                   }})
        , server(library,
                 listener,
                 {},
                 {directory.filePath(u"api/clients.json"_s), directory.filePath(u"api/cert.pem"_s), directory.filePath(u"api/key.pem"_s)})
    {
        source.setCredentialStore(store.get());
    }

    // Opens the account, starts the listener and signs both clients in. Returns why it could not.
    QString start()
    {
        if (!directory.isValid() || !joplin.start())
            return u"The fake server did not start."_s;
        if (const auto problem = source.open(joplin.url().toString(), email, password); !problem.isEmpty())
            return problem;
        if (!QTest::qWaitFor(
                [this]() {
                    return library.apiMetadataReady();
                },
                timeout))
            return u"The library was not listed."_s;
        QString error;
        const auto writer =
            server.clientCredentials().createClient(u"Server API fixture"_s, {source.mutationIdentity(), JoplinServerFixture::notebookId(), true, true}, error);
        if (writer.isEmpty())
            return error;
        if (error = server.start(); !error.isEmpty())
            return error;
        rest = std::make_unique<FixtureHttpsClient>(listener.connectionSettings());
        mcp = std::make_unique<FixtureHttpsClient>(listener.connectionSettings());
        rest->timeout = mcp->timeout = timeout;
        if (const auto signedIn = FaristolTest::signIn(*rest, writer); signedIn != 200)
            return u"The REST sign-in answered %1."_s.arg(signedIn);
        if (const auto signedIn = FaristolTest::signIn(*mcp, writer, listener.mcpUrl()); signedIn != 200)
            return u"The MCP sign-in answered %1."_s.arg(signedIn);
        return {};
    }

    HttpsResponse patch(const QString &id, const QString &body, const QByteArray &revision)
    {
        return rest->send("PATCH",
                          notePath(id),
                          {},
                          QJsonDocument(QJsonObject{{u"body"_s, body}}).toJson(QJsonDocument::Compact),
                          QCryptographicHash::hash(body.toUtf8(), QCryptographicHash::Sha1).toHex(),
                          revision);
    }

    // The structured result of an MCP tool call, or its error text for a tool error.
    QJsonValue tool(const QString &name, const QJsonObject &arguments)
    {
        const auto protocol = u"2026-07-28"_s;
        QHttpHeaders headers;
        headers.append(QHttpHeaders::WellKnownHeader::Accept, "application/json, text/event-stream");
        headers.append("Mcp-Protocol-Version", protocol.toLatin1());
        headers.append("Mcp-Method", "tools/call");
        headers.append("Mcp-Name", name.toLatin1());
        const QJsonObject meta{{u"io.modelcontextprotocol/protocolVersion"_s, protocol}, {u"io.modelcontextprotocol/clientCapabilities"_s, QJsonObject{}}};
        const QJsonObject call{{u"jsonrpc"_s, u"2.0"_s},
                               {u"id"_s, 1},
                               {u"method"_s, u"tools/call"_s},
                               {u"params"_s, QJsonObject{{u"name"_s, name}, {u"arguments"_s, arguments}, {u"_meta"_s, meta}}}};
        const auto result =
            mcp->send("POST", u"/mcp"_s, {}, QJsonDocument(call).toJson(QJsonDocument::Compact), {}, {}, {}, headers).body.value(u"result"_s).toObject();
        if (result.value(u"isError"_s).toBool())
            return result.value(u"content"_s).toArray().at(0).toObject().value(u"text"_s);
        return result.value(u"structuredContent"_s);
    }

    JoplinServerFixture joplin;
    QTemporaryDir directory;
    std::unique_ptr<JoplinServerCredentials> store;
    JoplinServerSource source;
    LibraryOperations library;
    FaristolHttpsListener listener;
    FaristolServer server;
    std::unique_ptr<FixtureHttpsClient> rest;
    std::unique_ptr<FixtureHttpsClient> mcp;
};
}

// The Joplin Server library source against the loopback fake server (tests/joplinserverfixture.h).
class JoplinServerSourceTest : public QObject
{
    Q_OBJECT

    QNetworkProxy previousProxy;

private Q_SLOTS:
    void initTestCase()
    {
        // The connected test harness sends unexpected requests to a proxy that refuses them. A
        // request to the server on this computer must not go through an application proxy.
        previousProxy = QNetworkProxy::applicationProxy();
        QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, u"127.0.0.1"_s, 9));
    }

    void cleanupTestCase()
    {
        QNetworkProxy::setApplicationProxy(previousProxy);
    }

    void signsInAndListsTheLibrary()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        const auto url = server.url().toString();
        QVERIFY(client.list(url));

        QCOMPARE(client.started.count(), 1);
        QCOMPARE(client.notes.size(), 3);
        for (int index = 0; index < 3; ++index) {
            const auto id = JoplinServerFixture::noteIds().at(index);
            QCOMPARE(client.notes.value(id).value(u"title"_s).toString(), u"Server note %1"_s.arg(index + 1));
            QCOMPARE(client.notes.value(id).value(u"parent_id"_s).toString(), JoplinServerFixture::notebookId());
            QCOMPARE(client.bodies.value(id).toMap().value(u"body"_s).toString(), u"Server body %1"_s.arg(index + 1));
        }
        QVERIFY(client.failures.isEmpty());
        QCOMPARE(server.signInCount(), 1);
        QCOMPARE(server.requestsWithoutMinVersion(), 0);
        QVERIFY(client.source.capabilities().saveNotes);

        // The keyring keeps the session and the password, so a session that ends can renew.
        const auto kept = storedCredentials(*client.store, url);
        QVERIFY(kept);
        QCOMPARE(kept->storage, JoplinServerCredentials::Storage::Keyring);
        QVERIFY(!kept->credentials.sessionToken.isEmpty());
        QVERIFY(!kept->passwordRequired());

        QCOMPARE(loadedNote(client.source, JoplinServerFixture::noteIds().first()).value(u"body"_s).toString(), u"Server body 1"_s);
    }

    void refreshAppliesRemoteChanges()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        QVERIFY(client.list(server.url().toString()));
        const auto ids = JoplinServerFixture::noteIds();

        QVERIFY(server.editNoteRemotely(ids.at(0), u"Edited title"_s, u"Edited body"_s));
        server.deleteRemotely(itemName(ids.at(1)));
        client.source.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(client.notes.value(ids.at(0)).value(u"title"_s).toString(), u"Edited title"_s, timeout);
        QTRY_VERIFY_WITH_TIMEOUT(!client.notes.contains(ids.at(1)), timeout);
        QCOMPARE(client.bodies.value(ids.at(0)).toMap().value(u"body"_s).toString(), u"Edited body"_s);
        QVERIFY(client.failures.isEmpty());
    }

    // Sync applies the changes of another client to the open library and answers once, with the
    // reason when it could not read everything. It never replaces the library.
    void syncAnswersOnceAndKeepsTheLibrary()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        QTemporaryDir directory;
        ServerLibrary library(directory);
        QVERIFY(!library.canSync());
        QVERIFY(library.load(server.url().toString()));
        QVERIFY(library.canSync());
        const auto ids = JoplinServerFixture::noteIds();
        const auto generation = library.mutationLibraryId();
        QSignalSpy finished(&library, &LibraryOperations::syncFinished);
        QSignalSpy ready(&library, &LibraryOperations::libraryReady);
        QSignalSpy listed(&library, &LibraryOperations::libraryListed);
        QSignalSpy failures(&library, &LibraryOperations::failed);
        QSignalSpy refused(&library, &Library::serverConnectionFailed);

        // Nothing changed, so one sync is one delta request. The second request joins the first.
        const auto requests = server.requestCount();
        library.sync();
        library.sync();
        QVERIFY(library.syncing());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
        QVERIFY(!library.syncing());
        QTest::qWait(100);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.takeFirst().first().toString(), QString());
        QCOMPARE(server.requestCount() - requests, 1);

        QVERIFY(server.editNoteRemotely(ids.at(0), u"Edited title"_s, u"Edited body"_s));
        server.deleteRemotely(itemName(ids.at(1)));
        library.sync();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
        QCOMPARE(finished.takeFirst().first().toString(), QString());
        QCOMPARE(library.notes()->get(ids.at(0)).toMap().value(u"title"_s).toString(), u"Edited title"_s);
        QVERIFY(!library.notes()->has(ids.at(1)));

        // An item that is not valid keeps its row, and the answer of the sync says so.
        server.editRemotely(itemName(ids.at(2)), u"Not a Joplin item"_s);
        library.sync();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
        QVERIFY(finished.takeFirst().first().toString().contains(u"skipped 1 item"_s));
        QVERIFY(library.notes()->has(ids.at(2)));

        server.setOnline(false);
        library.sync();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
        QVERIFY(finished.takeFirst().first().toString().contains(u"Cannot reach the Joplin Server"_s));
        QVERIFY(library.serverOffline());
        QVERIFY(!library.syncing());
        QVERIFY(library.canSync());
        QCOMPARE(library.notes()->count(), 2);

        QCOMPARE(library.mutationLibraryId(), generation);
        QVERIFY(ready.isEmpty());
        QVERIFY(listed.isEmpty());
        QVERIFY(failures.isEmpty());
        QVERIFY(refused.isEmpty());
    }

    // The answer of a sync belongs to the library that it started in, also when the same source
    // opens the next library.
    void syncEndsWithItsLibrary()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto url = server.url().toString();
        QTemporaryDir directory;
        ServerLibrary library(directory);
        QVERIFY(library.load(url));
        QSignalSpy finished(&library, &LibraryOperations::syncFinished);
        QSignalSpy listed(&library, &LibraryOperations::libraryListed);

        library.sync();
        bool syncing = true;
        // Runs once the source has started the sync, and before the server can answer.
        QTimer::singleShot(0, &library, [&]() {
            library.connectServer(url, email, password);
            syncing = library.syncing() || library.canSync();
        });
        QTRY_COMPARE_WITH_TIMEOUT(listed.count(), 1, timeout);
        QVERIFY(!syncing);
        QVERIFY(!library.syncing());
        QTest::qWait(100);
        QVERIFY(finished.isEmpty());

        library.sync();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
        QCOMPARE(finished.first().first().toString(), QString());

        library.sync();
        library.close();
        QVERIFY(!library.syncing());
        QTest::qWait(100);
        QCOMPARE(finished.count(), 1);
    }

    // An ended session asks for the password through serverConnectionFailed, as each other request
    // does, and the sync answers too.
    void syncReportsAnExpiredSession()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        QTemporaryDir directory;
        ServerLibrary library(directory);
        library.setServerCredentials(memoryStore(directory.filePath(u"file-store"_s), false));
        QVERIFY(library.load(server.url().toString()));
        QSignalSpy finished(&library, &LibraryOperations::syncFinished);
        QSignalSpy failures(&library, &LibraryOperations::failed);
        QSignalSpy refused(&library, &Library::serverConnectionFailed);

        server.expireSession();
        library.sync();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
        QCOMPARE(refused.count(), 1);
        QCOMPARE(refused.first().at(0).value<Status>(), Status::AuthenticationRequired);
        QVERIFY(refused.first().at(2).toBool());
        QCOMPARE(finished.first().first().toString(), refused.first().at(1).toString());
        QVERIFY(failures.isEmpty());
        QCOMPARE(library.notes()->count(), 3);
        QVERIFY(library.canSync());

        // The library stays, so it syncs again after the new sign-in.
        QSignalSpy signedIn(&library, &Library::serverSignedIn);
        QVERIFY(library.reauthenticateServer(server.url().toString(), email, password));
        QTRY_COMPARE_WITH_TIMEOUT(signedIn.count(), 1, timeout);
        library.sync();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, timeout);
        QCOMPARE(finished.last().first().toString(), QString());
    }

    // A sync that waits for a new sign-in ends when that sign-in fails.
    void syncEndsWhenTheSignInFails()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto url = server.url().toString();
        QTemporaryDir directory;
        auto keyring = std::make_shared<QHash<QString, QByteArray>>();
        QVERIFY(ServerLibrary(directory, keyring).load(url));
        server.setOnline(false);
        ServerLibrary library(directory, keyring);
        QCOMPARE(library.connectServer(url, email), QString());
        QTRY_VERIFY_WITH_TIMEOUT(library.serverOffline(), timeout);
        QVERIFY(library.canSync());

        QSignalSpy finished(&library, &LibraryOperations::syncFinished);
        QVERIFY(library.reauthenticateServer(url, email, password));
        library.sync();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
        QVERIFY(!finished.first().first().toString().isEmpty());
        QVERIFY(!library.syncing());
    }

    // A first listing that stopped is not a library to sync yet, but the same call goes on with it.
    void syncGoesOnWithAStoppedListing()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        QTemporaryDir directory;
        ServerLibrary library(directory);
        QSignalSpy finished(&library, &LibraryOperations::syncFinished);
        QSignalSpy listed(&library, &LibraryOperations::libraryListed);
        QSignalSpy refused(&library, &Library::serverConnectionFailed);
        const auto stop = connect(&library, &LibraryOperations::libraryReady, &server, [&server]() {
            server.setOnline(false);
        });
        QCOMPARE(library.connectServer(server.url().toString(), email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, timeout);
        disconnect(stop);
        QVERIFY(listed.isEmpty());
        QVERIFY(!library.canSync());

        server.setOnline(true);
        library.sync();
        QVERIFY(!library.syncing());
        QTRY_COMPARE_WITH_TIMEOUT(listed.count(), 1, timeout);
        QVERIFY(library.canSync());
        QCOMPARE(library.notes()->count(), 3);
        QVERIFY(finished.isEmpty());
    }

    // A library that opened online once opens from its cache while the server is gone: rows,
    // search and note bodies. The cache is owner-only and holds neither the password nor the session.
    void readsTheCacheOffline()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto url = server.url().toString();
        const auto id = JoplinServerFixture::noteIds().at(1);
        QTemporaryDir directory;
        auto keyring = std::make_shared<QHash<QString, QByteArray>>();
        QVERIFY(server.editNoteRemotely(id, u"Lighthouse note"_s, u"Offline lighthouse keeper"_s));
        QVERIFY(ServerLibrary(directory, keyring).load(url));
        const auto credentials = storedCredentials(*memoryStore(directory.filePath(u"sign-in"_s), true, keyring), url);
        QVERIFY(credentials && !credentials->credentials.sessionToken.isEmpty());

        // The search index starts empty, so the bodies come from the cache.
        server.setOnline(false);
        for (const auto &name : QDir(directory.path()).entryList({u"server-*"_s}, QDir::Files))
            QVERIFY(QFile::remove(directory.filePath(name)));
        ServerLibrary library(directory, keyring);
        QSignalSpy listed(&library, &LibraryOperations::libraryListed);
        QSignalSpy finished(&library, &LibraryOperations::searchLoadFinished);
        QSignalSpy refused(&library, &Library::serverConnectionFailed);
        QCOMPARE(library.connectServer(url, email), QString());
        QTRY_COMPARE_WITH_TIMEOUT(listed.count(), 1, timeout);
        QCOMPARE(library.notes()->count(), 3);
        QTRY_VERIFY_WITH_TIMEOUT(library.serverOffline(), timeout);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
        QCOMPARE(searchHits(library, u"lighthouse"_s), QStringList{id});
        QCOMPARE(loadedNote(library, id).value(u"body"_s).toString(), u"Offline lighthouse keeper"_s);
        QVERIFY(refused.isEmpty());

        const auto modes = fileModes(directory.filePath(u"joplin-server"_s));
        QVERIFY(modes.size() > 3);
        for (auto mode = modes.cbegin(); mode != modes.cend(); ++mode) {
            QVERIFY2((*mode & 07777) == (S_ISDIR(*mode) ? 0700 : 0600), qPrintable(mode.key()));
            QFile file(mode.key());
            if (S_ISREG(*mode) && file.open(QIODevice::ReadOnly)) {
                const auto content = file.readAll();
                QVERIFY2(!content.contains(password.toUtf8()) && !content.contains(credentials->credentials.sessionToken.toUtf8()), qPrintable(mode.key()));
            }
        }
    }

    // A save uploads the note only when the server still has the version that Faristol loaded.
    // An unreachable server fails the save and keeps nothing to send later.
    void savesNotesWithARevisionCheck()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        QVERIFY(client.list(server.url().toString()));
        const auto ids = JoplinServerFixture::noteIds();

        QCOMPARE(save(client.source, loadedNote(client.source, ids.at(0)), {{u"body"_s, u"Saved body"_s}}), Status::Confirmed);
        QVERIFY(server.content(itemName(ids.at(0))).contains(u"Saved body"_s));

        const auto second = loadedNote(client.source, ids.at(1));
        QVERIFY(server.editNoteRemotely(ids.at(1), u"Remote title"_s, u"Remote body"_s));
        QCOMPARE(save(client.source, second, {{u"body"_s, u"Mine"_s}}), Status::StaleRevision);
        QVERIFY(server.content(itemName(ids.at(1))).contains(u"Remote body"_s));

        const auto current = loadedNote(client.source, ids.at(1));
        server.setOnline(false);
        QCOMPARE(save(client.source, current, {{u"body"_s, u"Offline draft"_s}}), Status::BackendUnavailable);
        server.setOnline(true);
        QTest::qWait(200);
        QVERIFY(!server.content(itemName(ids.at(1))).contains(u"Offline draft"_s));
    }

    // An encrypted note is read-only: a save is refused and uploads nothing.
    void refusesToSaveAnEncryptedNote()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        QVERIFY(client.list(server.url().toString()));
        const auto id = JoplinServerFixture::noteIds().at(0);
        const auto original = loadedNote(client.source, id);
        server.editRemotely(itemName(id), server.content(itemName(id)).replace(u"encryption_applied: 0"_s, u"encryption_applied: 1"_s));
        const auto encrypted = server.content(itemName(id));

        QCOMPARE(save(client.source, original, {{u"body"_s, u"Mine"_s}}), Status::ReadOnly);
        QCOMPARE(server.content(itemName(id)), encrypted);
    }

    // A retry of a new note whose save was not confirmed accepts only the draft on the server, so
    // it never replaces another client's change.
    void retriesAnUnconfirmedNewNote()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        QVERIFY(client.list(server.url().toString()));
        const QVariantMap draft{{u"title"_s, u"New note"_s}, {u"body"_s, u"Draft"_s}};
        server.failReadAfterNextUpload();
        QCOMPARE(save(client.source, {}, draft), Status::WriteUnconfirmed);
        QCOMPARE(save(client.source, {}, draft), Status::Confirmed);

        const QVariantMap second{{u"title"_s, u"Second note"_s}, {u"body"_s, u"Draft"_s}};
        server.failReadAfterNextUpload();
        QCOMPARE(save(client.source, {}, second), Status::WriteUnconfirmed);
        client.source.refresh();
        const auto listedId = [&client]() {
            for (const auto &row : std::as_const(client.notes)) {
                if (row.value(u"title"_s).toString() == u"Second note"_s)
                    return row.value(u"id"_s).toString();
            }
            return QString();
        };
        QTRY_VERIFY_WITH_TIMEOUT(!listedId().isEmpty(), timeout);
        const auto id = listedId();
        QVERIFY(server.editNoteRemotely(id, u"Second note"_s, u"Remote body"_s));
        QCOMPARE(save(client.source, {}, second), Status::StaleRevision);
        QVERIFY(server.content(itemName(id)).contains(u"Remote body"_s));
    }

    // A new note or notebook takes its notebook's share_id, and a new attachment its note's. A
    // retry finds the item that it stored. Only the upload of a shared attachment's file sends the
    // share_id query (docs/research/joplin-server-sync.md, "info.json, encryption and shares").
    void newItemsTakeTheirContainersShare()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto notebook = JoplinServerFixture::notebookId();
        const auto sharedNote = JoplinServerFixture::noteIds().at(0);
        shareRemotely(server, {notebook, sharedNote}, u"share-a"_s);
        Client client;
        QVERIFY(client.list(server.url().toString()));
        const auto shareOf = [&server](const QString &id) {
            return storedField(server, id, u"share_id"_s);
        };
        using Kind = LibrarySource::CreateKind;

        const LibrarySource::PlannedCreate note{Kind::Note, u"a1000000000000000000000000000001"_s, notebook, u"Shared new note"_s, u"Body"_s, {}, {}, {}};
        QCOMPARE(writePlanned(client.source, note), Status::Confirmed);
        QCOMPARE(shareOf(note.id), u"share-a"_s);
        QCOMPARE(server.uploadQuery(itemName(note.id)), QString());
        QCOMPARE(writePlanned(client.source, note), Status::Confirmed);

        const LibrarySource::PlannedCreate child{Kind::Notebook, u"a1000000000000000000000000000002"_s, notebook, u"Shared child"_s, {}, {}, {}, {}};
        QCOMPARE(writePlanned(client.source, child), Status::Confirmed);
        QCOMPARE(shareOf(child.id), u"share-a"_s);
        QCOMPARE(writePlanned(client.source, child), Status::Confirmed);

        const LibrarySource::PlannedCreate top{Kind::Notebook, u"a1000000000000000000000000000003"_s, {}, u"Top notebook"_s, {}, {}, {}, {}};
        QCOMPARE(writePlanned(client.source, top), Status::Confirmed);
        QCOMPARE(shareOf(top.id), QString());

        const auto draft = awaitValue<LibrarySource::WriteResult>([&](const auto &done) {
            client.source.writeNote(
                {notebook, {}, {}, {{u"title"_s, u"Desktop note"_s}, {u"body"_s, u"Draft"_s}}, {}, false},
                [] {
                    return true;
                },
                done);
        });
        QVERIFY(draft && draft->status == Status::Confirmed);
        QCOMPARE(shareOf(draft->note.value(u"id"_s).toString()), u"share-a"_s);

        const LibrarySource::PlannedCreate attachment{Kind::Attachment,
                                                      u"a1000000000000000000000000000004"_s,
                                                      sharedNote,
                                                      u"shared.txt"_s,
                                                      {},
                                                      u"text/plain"_s,
                                                      u"txt"_s,
                                                      "A shared file, longer than the fixture's answer to a missing item"};
        QCOMPARE(writePlanned(client.source, attachment), Status::Confirmed);
        QCOMPARE(shareOf(attachment.id), u"share-a"_s);
        QCOMPARE(server.uploadQuery(u".resource/"_s + attachment.id), u"share_id=share-a"_s);
        QCOMPARE(server.uploadQuery(itemName(attachment.id)), QString());
        QCOMPARE(writePlanned(client.source, attachment, true), Status::Confirmed);

        // An attachment from the editor takes the share of the note's notebook; one at no notebook
        // has none.
        QSignalSpy created(&client.source, &LibrarySource::resourceCreated);
        const auto createFile = [&client](const QString &title, const QString &notebookId, int requestId) {
            client.source.createResource("A file from the editor, longer than the fixture's answer to a missing item",
                                         {{u"title"_s, title}, {u"mime"_s, u"text/plain"_s}, {u"extension"_s, u"txt"_s}, {u"container"_s, notebookId}},
                                         requestId);
        };
        createFile(u"editor.txt"_s, notebook, 1);
        QTRY_COMPARE_WITH_TIMEOUT(created.count(), 1, timeout);
        const auto editor = created.at(0).at(1).toMap().value(u"id"_s).toString();
        QCOMPARE(shareOf(editor), u"share-a"_s);
        QCOMPARE(server.uploadQuery(u".resource/"_s + editor), u"share_id=share-a"_s);
        createFile(u"plain.txt"_s, {}, 2);
        QTRY_COMPARE_WITH_TIMEOUT(created.count(), 2, timeout);
        const auto plain = created.at(1).at(1).toMap().value(u"id"_s).toString();
        QCOMPARE(shareOf(plain), QString());
        QCOMPARE(server.uploadQuery(u".resource/"_s + plain), QString());
    }

    // In a Joplin Server library, the server decides whether a share member may write, so a shared
    // note opens editable and its save keeps the share. A move out of the share is refused before
    // any upload, and a move inside the share lands.
    void editsAndMovesASharedNote()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        seedShares(server);
        QTemporaryDir directory;
        ServerLibrary library(directory);
        QVERIFY(library.load(server.url().toString()));
        const auto id = JoplinServerFixture::noteIds().at(0);

        const auto note = loadedNote(library, id);
        QCOMPARE(note.value(u"share_id"_s).toString(), u"share-a"_s);
        QVERIFY(note.value(u"editable"_s).toBool());
        QCOMPARE(note.value(u"read_only_reason"_s).toString(), QString());
        QVERIFY(library.editable(note));
        QSignalSpy saved(&library, &LibraryOperations::desktopSaveFinished);
        library.saveNote(JoplinServerFixture::notebookId(), note, {{u"body"_s, u"Shared edit"_s}}, 7);
        QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, timeout);
        QCOMPARE(saved.first().at(2).toString(), QString());
        QCOMPARE(storedField(server, id, u"body"_s), u"Shared edit"_s);
        QCOMPARE(storedField(server, id, u"share_id"_s), u"share-a"_s);
        const auto reread = loadedNote(library, id);
        QCOMPARE(reread.value(u"body"_s).toString(), u"Shared edit"_s);
        QCOMPARE(reread.value(u"share_id"_s).toString(), u"share-a"_s);

        const auto stored = server.content(itemName(id));
        const auto refused = moveNote(library, id, unshared);
        QCOMPARE(refused.value(u"status"_s).toString(), u"ReadOnly"_s);
        QCOMPARE(refused.value(u"reason"_s).toString(), LibrarySource::crossShareReason());
        QCOMPARE(server.content(itemName(id)), stored);

        const auto moved = moveNote(library, id, sharedChild);
        QVERIFY2(moved.value(u"ok"_s).toBool(), qPrintable(moved.value(u"reason"_s).toString()));
        QCOMPARE(storedField(server, id, u"parent_id"_s), sharedChild);
        QCOMPARE(storedField(server, id, u"share_id"_s), u"share-a"_s);
    }

    // The desktop refuses a notebook move out of its share, to another notebook or to the top level,
    // and a move of or into a notebook whose trash is not confirmed. A move inside the share lands.
    void movesASharedNotebookInsideItsShare()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        seedShares(server);
        QTemporaryDir directory;
        ServerLibrary library(directory);
        QVERIFY(library.load(server.url().toString()));

        auto stored = server.content(itemName(sharedSibling));
        for (const auto &parent : {unshared, QString()}) {
            const auto refused = moveNotebook(library, sharedSibling, parent);
            QCOMPARE(refused.value(u"status"_s).toString(), u"ReadOnly"_s);
            QCOMPARE(refused.value(u"reason"_s).toString(), LibrarySource::crossShareReason());
            QCOMPARE(server.content(itemName(sharedSibling)), stored);
        }

        for (const auto &parent : {sharedChild, JoplinServerFixture::notebookId()}) {
            const auto moved = moveNotebook(library, sharedSibling, parent);
            QVERIFY2(moved.value(u"ok"_s).toBool(), qPrintable(moved.value(u"reason"_s).toString()));
            QCOMPARE(storedField(server, sharedSibling, u"parent_id"_s), parent);
            QCOMPARE(storedField(server, sharedSibling, u"share_id"_s), u"share-a"_s);
        }

        QSignalSpy trashed(&library, &Library::trashFinished);
        server.failReadAfterNextUpload();
        library.moveToTrash(true, sharedChild, {});
        QTRY_COMPARE_WITH_TIMEOUT(trashed.count(), 1, timeout);
        QCOMPARE(trashed.first().at(1).toMap().value(u"status"_s).toString(), u"WriteUnconfirmed"_s);
        stored = server.content(itemName(sharedSibling));
        const auto trashedContent = server.content(itemName(sharedChild));
        // The server already has the source in the trash, but the rows still show it.
        for (const auto &[id, parent] : {std::pair{sharedSibling, sharedChild}, std::pair{sharedChild, sharedSibling}}) {
            const auto pending = moveNotebook(library, id, parent);
            QCOMPARE(pending.value(u"status"_s).toString(), u"OperationInProgress"_s);
            QCOMPARE(pending.value(u"reason"_s).toString(), Library::notebookMoveReason(Status::OperationInProgress));
        }
        QCOMPARE(server.content(itemName(sharedSibling)), stored);
        QCOMPARE(server.content(itemName(sharedChild)), trashedContent);
    }

    // The API refuses a note or notebook move out of its share before any upload, and the source
    // refuses one that reaches it. Moves inside the share land.
    void apiMovesStayInsideOneShare()
    {
        ServerApi api;
        seedShares(api.joplin);
        const auto started = api.start();
        QVERIFY2(started.isEmpty(), qPrintable(started));
        // The fixture client sees only the shared notebook, so this one gets the whole library.
        QString error;
        const auto whole = api.server.clientCredentials().createClient(u"Whole library"_s, {api.source.mutationIdentity(), {}, true, true}, error);
        QVERIFY2(!whole.isEmpty(), qPrintable(error));
        FixtureHttpsClient rest(api.listener.connectionSettings());
        rest.timeout = timeout;
        QCOMPARE(FaristolTest::signIn(rest, whole), 200);
        const auto move = [&rest](const QString &path, const QString &key, const QJsonObject &body) {
            return rest.send("PATCH", path, {}, QJsonDocument(body).toJson(QJsonDocument::Compact), key.toLatin1(), rest.send("GET", path).etag);
        };
        const auto ids = JoplinServerFixture::noteIds();

        const auto note = notePath(ids.at(1));
        auto stored = api.joplin.content(itemName(ids.at(1)));
        QCOMPARE(errorCode(move(note, u"note-out"_s, {{u"notebookId"_s, unshared}})), u"403 content_restricted"_s);
        QCOMPARE(api.joplin.content(itemName(ids.at(1))), stored);
        QCOMPARE(move(note, u"note-in"_s, {{u"notebookId"_s, sharedChild}}).status, 200);
        QCOMPARE(storedField(api.joplin, ids.at(1), u"parent_id"_s), sharedChild);
        QCOMPARE(storedField(api.joplin, ids.at(1), u"share_id"_s), u"share-a"_s);

        const auto notebook = u"/v1/notebooks/"_s + sharedSibling;
        stored = api.joplin.content(itemName(sharedSibling));
        QCOMPARE(errorCode(move(notebook, u"notebook-out"_s, {{u"parentId"_s, unshared}})), u"403 content_restricted"_s);
        QCOMPARE(api.joplin.content(itemName(sharedSibling)), stored);
        QCOMPARE(move(notebook, u"notebook-in"_s, {{u"parentId"_s, sharedChild}}).status, 200);
        QCOMPARE(storedField(api.joplin, sharedSibling, u"parent_id"_s), sharedChild);

        // The source checks the destination's share on the server too, as when the library rows
        // are behind it.
        const auto original = loadedNote(api.source, ids.at(2));
        stored = api.joplin.content(itemName(ids.at(2)));
        const auto refused = awaitValue<LibrarySource::WriteResult>([&](const auto &done) {
            api.source.writeNote(
                {{}, ids.at(2), original, {{u"parent_id"_s, unshared}}, LibrarySource::noteETag(original), true},
                [] {
                    return true;
                },
                done);
        });
        QVERIFY(refused);
        QCOMPARE(refused->status, Status::ReadOnly);
        QCOMPARE(refused->reason, LibrarySource::crossShareReason());
        QCOMPARE(api.joplin.content(itemName(ids.at(2))), stored);
    }

    // A session that ends renews with the password in the keyring. Without a keyring, the file
    // keeps the session but never the password, so the source asks for the password.
    void handlesAnExpiredSession()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto url = server.url().toString();
        Client withKeyring;
        QVERIFY(withKeyring.list(url));
        server.expireSession();
        QVERIFY(!loadedNote(withKeyring.source, JoplinServerFixture::noteIds().first()).isEmpty());
        QCOMPARE(server.signInCount(), 2);
        QVERIFY(withKeyring.connection.isEmpty());
        QVERIFY(!withKeyring.source.passwordRequired());

        Client client(false);
        QVERIFY(client.list(url));
        const auto kept = storedCredentials(*client.store, url);
        QVERIFY(kept);
        QCOMPARE(kept->storage, JoplinServerCredentials::Storage::File);
        QVERIFY(kept->passwordRequired());
        server.expireSession();
        QSignalSpy openFailed(&client.source, &LibrarySource::noteOpenFailed);
        client.source.loadNote(JoplinServerFixture::noteIds().first(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(openFailed.count(), 1, timeout);
        QCOMPARE(connectionStatus(client.connection), Status::AuthenticationRequired);
        QVERIFY(client.source.passwordRequired());
        QCOMPARE(server.signInCount(), 3);
        QVERIFY(!openFailed.first().at(1).toString().contains(kept->credentials.sessionToken));
    }

    // REST and MCP writes check the revision that a read gives, and a stale one changes nothing.
    void apiWritesNotesWithRevisions()
    {
        ServerApi api;
        const auto started = api.start();
        QVERIFY2(started.isEmpty(), qPrintable(started));
        const auto ids = JoplinServerFixture::noteIds();

        const auto read = api.rest->send("GET", notePath(ids.at(0)));
        QCOMPARE(read.status, 200);
        QVERIFY(!read.etag.isEmpty());
        const auto saved = api.patch(ids.at(0), u"Edited body"_s, read.etag);
        QCOMPARE(saved.status, 200);
        QVERIFY(saved.etag != read.etag);
        QVERIFY(api.joplin.content(itemName(ids.at(0))).contains(u"Edited body"_s));
        QCOMPARE(errorCode(api.patch(ids.at(0), u"Stale body"_s, read.etag)), u"412 stale_revision"_s);
        QVERIFY(!api.joplin.content(itemName(ids.at(0))).contains(u"Stale body"_s));

        const auto revision = api.tool(u"read_note"_s, {{u"noteId"_s, ids.at(2)}}).toObject().value(u"revision"_s).toString();
        QCOMPARE(revision.toLatin1(), api.rest->send("GET", notePath(ids.at(2))).etag);
        const auto update = [&](const QString &body) {
            return api.tool(u"update_note"_s, {{u"noteId"_s, ids.at(2)}, {u"revision"_s, revision}, {u"body"_s, body}});
        };
        QCOMPARE(update(u"Saved over MCP"_s).toObject().value(u"body"_s).toString(), u"Saved over MCP"_s);
        QCOMPARE(update(u"Stale over MCP"_s).toString(), u"stale_revision: Read the note again before making changes."_s);
        QVERIFY(!api.joplin.content(itemName(ids.at(2))).contains(u"Stale over MCP"_s));
    }

    // A refused password shows none of the cached library. Signing out an account that is not open
    // deletes its sign-in, its offline cache and its search index.
    void signOutRemovesTheAccountData()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto url = server.url().toString();
        QTemporaryDir directory;
        auto keyring = std::make_shared<QHash<QString, QByteArray>>();
        const auto digest = JoplinServerSource::accountDigest(url, email);
        const auto cache = QDir(directory.filePath(u"joplin-server"_s)).filePath(QString::fromLatin1(digest));
        const auto index = directory.filePath(u"server-%1.sqlite"_s.arg(
            QString::fromLatin1(QCryptographicHash::hash(JoplinServerSource::accountIdentity(digest), QCryptographicHash::Sha1).toHex())));
        {
            ServerLibrary library(directory, keyring);
            QVERIFY(library.load(url));
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(QDir(cache).filePath(u"library.cache"_s)), timeout);
            QVERIFY(QFileInfo::exists(index));
        }

        ServerLibrary library(directory, keyring);
        QSignalSpy refused(&library, &Library::serverConnectionFailed);
        QCOMPARE(library.connectServer(url, email, u"not-the-password"_s), QString());
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, timeout);
        QCOMPARE(refused.first().at(0).value<Status>(), Status::AuthenticationRequired);
        QCOMPARE(library.notes()->count(), 0);
        QCOMPARE(library.sourceKind(), LibrarySource::Kind::None);

        library.signOutServer(url, email);
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(cache), timeout);
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(index), timeout);
        const auto credentials = storedCredentials(*memoryStore(directory.filePath(u"sign-in"_s), true, keyring), url);
        QVERIFY(credentials);
        QCOMPARE(credentials->status, JoplinServerCredentials::Status::NotFound);
    }
};

QTEST_GUILESS_MAIN(JoplinServerSourceTest)
#include "joplinserversourcetest.moc"
