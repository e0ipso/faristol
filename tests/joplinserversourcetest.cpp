#include "JoplinServerSource.h"
#include "JoplinItemCodec.h"
#include "JoplinServerCredentials.h"
#include "Library.h"
#include "SearchIndex.h"
#include "joplinserverfixture.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QNetworkProxy>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>
#include <optional>
#include <sys/stat.h>
#include <tuple>

using namespace Qt::StringLiterals;
using FaristolTest::JoplinServerFixture;
using Status = LibrarySource::WriteStatus;

namespace
{
const auto email = u"reader@faristol.test"_s;
const auto password = u"fixture-password"_s;
constexpr int timeout = 10000;

// A keyring in memory. An unavailable keyring refuses every call, so the store falls back to its
// owner-only file, which keeps no password.
class MemoryKeyring final : public JoplinServerCredentials::Keyring
{
public:
    MemoryKeyring(bool available, std::shared_ptr<QHash<QString, QByteArray>> entries)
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
    std::shared_ptr<QHash<QString, QByteArray>> m_entries;
};

using KeyringEntries = std::shared_ptr<QHash<QString, QByteArray>>;

// A store whose keyring keeps `entries`, so a later store with the same entries finds the sign-in,
// as the keyring keeps it across runs of the app.
std::unique_ptr<JoplinServerCredentials>
memoryStore(const QString &directory, bool keyring, KeyringEntries entries = std::make_shared<QHash<QString, QByteArray>>())
{
    return std::make_unique<JoplinServerCredentials>(directory, std::make_unique<MemoryKeyring>(keyring, std::move(entries)));
}

// The credentials that `store` keeps for the account, once the store answers.
std::optional<JoplinServerCredentials::Result> storedCredentials(JoplinServerCredentials &store, const QString &serverUrl, const QString &account = email)
{
    std::optional<JoplinServerCredentials::Result> result;
    store.load(serverUrl, account, [&result](const JoplinServerCredentials::Result &answer) {
        result = answer;
    });
    if (!QTest::qWaitFor(
            [&result]() {
                return result.has_value();
            },
            timeout))
        return std::nullopt;
    return result;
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

// Asks for the resource `id` and returns its entry once it is no longer loading.
QVariantMap loadedResource(Library &library, const QString &id)
{
    QVariantMap entry = library.resource(id);
    if (!QTest::qWaitFor(
            [&library, &entry, &id]() {
                entry = library.resource(id);
                return entry.value(u"state"_s) != u"loading"_s;
            },
            timeout))
        return {};
    return entry;
}

QString itemName(const QString &id)
{
    return id + u".md"_s;
}

// The item `content` with the properties `values` set.
QString withProperties(const QByteArray &content, const QList<std::pair<QString, QString>> &values)
{
    auto item = JoplinItemCodec::splitItem(content);
    if (!item)
        return {};
    for (const auto &[key, value] : values)
        JoplinItemCodec::setItemProperty(item->properties, key, value);
    return QString::fromUtf8(JoplinItemCodec::serializeItem(*item));
}

// A server source with a credential store, and the rows its signals give, as Library keeps them.
struct Client {
    explicit Client(bool keyring = true)
    {
        store = memoryStore(directory.path(), keyring);
        source.setCredentialStore(store.get());
        QObject::connect(&source, &LibrarySource::libraryStarted, &source, [this](const QVariantList &folderList, const QVariantList &noteList) {
            folders.clear();
            notes.clear();
            upsert(folderList, noteList);
        });
        QObject::connect(&source,
                         &LibrarySource::libraryChanged,
                         &source,
                         [this](const QVariantList &folderList, const QVariantList &noteList, const QStringList &removed) {
                             upsert(folderList, noteList);
                             for (const auto &id : removed) {
                                 folders.remove(id);
                                 notes.remove(id);
                             }
                         });
        QObject::connect(&source, &LibrarySource::searchBodiesReady, &source, [this](const QVariantMap &entries) {
            bodies.insert(entries);
        });
    }

    void upsert(const QVariantList &folderList, const QVariantList &noteList)
    {
        for (const auto &row : folderList)
            folders.insert(row.toMap().value(u"id"_s).toString(), row.toMap());
        for (const auto &row : noteList)
            notes.insert(row.toMap().value(u"id"_s).toString(), row.toMap());
    }

    // The credentials that the store keeps for the account, once the store answers.
    std::optional<JoplinServerCredentials::Result> stored(const QString &serverUrl, const QString &account = email)
    {
        return storedCredentials(*store, serverUrl, account);
    }

    QTemporaryDir directory;
    std::unique_ptr<JoplinServerCredentials> store;
    JoplinServerSource source;
    QSignalSpy started{&source, &LibrarySource::libraryStarted};
    QSignalSpy changed{&source, &LibrarySource::libraryChanged};
    QSignalSpy listed{&source, &LibrarySource::libraryListed};
    QSignalSpy progress{&source, &LibrarySource::loadProgress};
    QSignalSpy failures{&source, &LibrarySource::failed};
    QSignalSpy connection{&source, &JoplinServerSource::connectionFailed};
    QHash<QString, QVariantMap> folders;
    QHash<QString, QVariantMap> notes;
    QVariantMap bodies;
};

Status connectionStatus(const QSignalSpy &spy)
{
    return spy.isEmpty() ? Status::Confirmed : spy.last().at(0).value<Status>();
}

const LibrarySource::StillCurrent always = [] {
    return true;
};

// Runs one write call of a source with a WriteDone and returns its answer once it comes.
std::optional<LibrarySource::WriteResult> answer(const std::function<void(const LibrarySource::WriteDone &)> &call)
{
    std::optional<LibrarySource::WriteResult> result;
    call([&result](LibrarySource::WriteResult value) {
        result = std::move(value);
    });
    if (!QTest::qWaitFor(
            [&result]() {
                return result.has_value();
            },
            timeout))
        return std::nullopt;
    return result;
}

// Saves `edits` to the note `original` from the editor, or creates a note when `original` is empty.
std::optional<LibrarySource::WriteResult> save(LibrarySource &source, const QString &notebook, const QVariantMap &original, const QVariantMap &edits)
{
    return answer([&](const LibrarySource::WriteDone &done) {
        source.writeNote({notebook, original.value(u"id"_s).toString(), original, edits, {}, false}, always, done);
    });
}

// The note `id` as loadNote gives it, or an empty map.
QVariantMap loadedNote(LibrarySource &source, const QString &id)
{
    QSignalSpy ready(&source, &LibrarySource::noteReady);
    source.loadNote(id, 1);
    if (!QTest::qWaitFor(
            [&ready]() {
                return !ready.isEmpty();
            },
            timeout))
        return {};
    return ready.first().at(1).toMap();
}

// The item `id` as the server stores it, parsed.
std::optional<JoplinItemCodec::Item> serverItem(const JoplinServerFixture &server, const QString &id)
{
    return JoplinItemCodec::parseItem(server.rawContent(itemName(id)), id);
}

// Moves the item `id` to the Trash, or restores it, as LibraryTrash plans and writes one step.
std::pair<LibrarySource::TrashStep, std::optional<LibrarySource::WriteResult>> trashStep(LibrarySource &source, bool notebook, const QString &id, bool restore)
{
    const auto read = answer([&](const LibrarySource::WriteDone &done) {
        source.readTrashItem(notebook, id, always, done);
    });
    if (!read || read->status != Status::Confirmed)
        return {{}, read};
    const auto previous = read->note.value(u"updated_time"_s).toLongLong();
    const auto stamp = std::max(QDateTime::currentMSecsSinceEpoch(), std::max(previous, read->note.value(u"user_updated_time"_s).toLongLong()) + 1);
    const auto parent = read->note.value(u"parent_id"_s).toString();
    LibrarySource::TrashStep step{notebook, id, parent, parent, restore ? 0 : stamp, stamp, previous, LibrarySource::noteETag(read->note), {}, {}};
    step.after = source.plannedTrashProof(read->note, step);
    return {step, answer([&](const LibrarySource::WriteDone &done) {
                source.writeTrashItem(step, always, done);
            })};
}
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

        QCOMPARE(client.source.open(url, email, password), QString());
        QVERIFY(client.started.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(client.listed.count(), 1, timeout);

        // The fixture lists two delta entries per page, so the rows arrive in parts.
        QCOMPARE(client.started.count(), 1);
        QVERIFY(client.changed.count() >= 1);
        QCOMPARE(client.progress.first().at(0).toBool(), true);
        QCOMPARE(client.progress.last().at(0).toBool(), false);
        QCOMPARE(client.folders.keys(), QStringList{JoplinServerFixture::notebookId()});
        QCOMPARE(client.folders.value(JoplinServerFixture::notebookId()).value(u"title"_s).toString(), u"Server notebook"_s);
        QCOMPARE(client.notes.size(), 3);
        for (int index = 0; index < 3; ++index) {
            const auto id = JoplinServerFixture::noteIds().at(index);
            const auto row = client.notes.value(id);
            QCOMPARE(row.value(u"title"_s).toString(), u"Server note %1"_s.arg(index + 1));
            QCOMPARE(row.value(u"parent_id"_s).toString(), JoplinServerFixture::notebookId());
            QVERIFY(!row.contains(u"body"_s));
            QCOMPARE(row.value(u"editable"_s).toBool(), true);
            QCOMPARE(row.value(u"read_only_reason"_s).toString(), QString());
            QCOMPARE(client.bodies.value(id).toMap().value(u"body"_s).toString(), u"Server body %1"_s.arg(index + 1));
            QVERIFY(client.bodies.value(id).toMap().value(u"stamp"_s).toString().startsWith(u"server:"_s));
        }
        QVERIFY(!client.notes.contains(JoplinServerFixture::resourceId()));
        QVERIFY(client.failures.isEmpty());
        QVERIFY(client.connection.isEmpty());
        QCOMPARE(server.signInCount(), 1);
        QCOMPARE(server.requestsWithoutMinVersion(), 0);

        // The store keeps the session and the password, so a session that ends can renew.
        const auto kept = client.stored(url);
        QVERIFY(kept);
        QCOMPARE(kept->status, JoplinServerCredentials::Status::Ok);
        QCOMPARE(kept->storage, JoplinServerCredentials::Storage::Keyring);
        QVERIFY(!kept->credentials.sessionToken.isEmpty());
        QVERIFY(!kept->passwordRequired());

        QCOMPARE(client.source.kind(), LibrarySource::Kind::Server);
        // Notes can be saved. Notebook writes and the Trash go through the API pipeline, which this
        // source does not offer yet.
        const auto capabilities = client.source.capabilities();
        QVERIFY(capabilities.saveNotes);
        QVERIFY(!capabilities.createNotebooks && !capabilities.trashNotebooks);
        QVERIFY(capabilities.openInJoplin);
        QVERIFY(!client.source.supportsApiWrites());
        QVERIFY(!client.source.endToEndEncrypted());

        // A note body is read when the note opens.
        const auto firstNote = JoplinServerFixture::noteIds().first();
        QSignalSpy noteReady(&client.source, &LibrarySource::noteReady);
        client.source.loadNote(firstNote, 7);
        QTRY_COMPARE_WITH_TIMEOUT(noteReady.count(), 1, timeout);
        QCOMPARE(noteReady.first().at(0).toInt(), 7);
        const auto note = noteReady.first().at(1).toMap();
        QCOMPARE(note.value(u"body"_s).toString(), u"Server body 1"_s);
        QCOMPARE(note.value(u"editable"_s).toBool(), true);
        QVERIFY(client.source.editable(note));

        QSignalSpy previewReady(&client.source, &LibrarySource::notePreviewReady);
        client.source.previewNote(firstNote, 8);
        QTRY_COMPARE_WITH_TIMEOUT(previewReady.count(), 1, timeout);
        QCOMPARE(previewReady.first().at(1).toMap().value(u"body"_s).toString(), u"Server body 1"_s);

        QSignalSpy openFailed(&client.source, &LibrarySource::noteOpenFailed);
        client.source.loadNote(u"not-an-id"_s, 9);
        client.source.loadNote(u"f0000000000000000000000000000009"_s, 10);
        QTRY_COMPARE_WITH_TIMEOUT(openFailed.count(), 2, timeout);
        QVERIFY(client.connection.isEmpty());

        QSignalSpy notebook(&client.source, &LibrarySource::notebookResolved);
        client.source.loadNotebook(JoplinServerFixture::notebookId(), 11);
        client.source.loadNotebook(firstNote, 12);
        QTRY_COMPARE_WITH_TIMEOUT(notebook.count(), 2, timeout);
        QCOMPARE(notebook.at(0).at(1).toMap().value(u"title"_s).toString(), u"Server notebook"_s);
        QVERIFY(notebook.at(1).at(2).toString().size() > 0);

        // An attachment that is not an image arrives as a temporary file that Library takes over.
        QSignalSpy resourceLoaded(&client.source, &LibrarySource::resourceLoaded);
        client.source.loadResource(JoplinServerFixture::resourceId());
        QTRY_COMPARE_WITH_TIMEOUT(resourceLoaded.count(), 1, timeout);
        const auto resource = resourceLoaded.first().at(1).toMap();
        QCOMPARE(resource.value(u"title"_s).toString(), u"notes.txt"_s);
        QCOMPARE(resource.value(u"mime"_s).toString(), u"text/plain"_s);
        QVERIFY(resource.value(u"temporary"_s).toBool());
        QFile download(resource.value(u"file"_s).toString());
        QVERIFY(download.open(QIODevice::ReadOnly));
        QCOMPARE(download.readAll(), QByteArray("Fixture attachment text"));
        download.close();
        QVERIFY(download.remove());

        // API writes stay refused.
        const auto apiWrite = answer([&](const LibrarySource::WriteDone &done) {
            client.source.writeNote({{}, firstNote, {}, {{u"body"_s, u"Changed"_s}}, LibrarySource::noteETag(note), true}, always, done);
        });
        QVERIFY(apiWrite);
        QCOMPARE(apiWrite->status, Status::ReadOnly);
        QCOMPARE(server.content(itemName(firstNote)).contains(u"Changed"_s), false);
    }

    void refreshAppliesRemoteChanges()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        const auto url = server.url().toString();
        QCOMPARE(client.source.open(url, email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.listed.count(), 1, timeout);

        const auto ids = JoplinServerFixture::noteIds();
        const auto added = u"d0000000000000000000000000000001"_s;
        QVERIFY(server.editNoteRemotely(ids.at(0), u"Edited title"_s, u"Edited body"_s));
        server.deleteRemotely(itemName(ids.at(1)));
        server.editRemotely(
            itemName(added),
            QString::fromUtf8(
                JoplinItemCodec::newNoteContent(added, JoplinServerFixture::notebookId(), u"New note"_s, u"New body"_s, QDateTime::currentMSecsSinceEpoch())));
        const auto before = server.requestCount();
        client.source.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(client.notes.contains(added), timeout);
        QCOMPARE(client.notes.value(ids.at(0)).value(u"title"_s).toString(), u"Edited title"_s);
        QVERIFY(!client.notes.contains(ids.at(1)));
        QCOMPARE(client.notes.value(added).value(u"title"_s).toString(), u"New note"_s);
        QCOMPARE(client.bodies.value(ids.at(0)).toMap().value(u"body"_s).toString(), u"Edited body"_s);
        QCOMPARE(client.bodies.value(added).toMap().value(u"body"_s).toString(), u"New body"_s);
        // Two delta pages from the cursor, and one download for each changed item. The deleted note
        // and the unchanged items are not read again.
        QCOMPARE(server.requestCount() - before, 4);
        QCOMPARE(client.listed.count(), 1);
        QVERIFY(client.failures.isEmpty());

        // A cursor that the server no longer knows starts the walk again from the beginning. A
        // note that is gone by then leaves the library, and the other rows stay.
        server.deleteRemotely(itemName(ids.at(2)));
        server.invalidateCursors();
        client.source.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!client.notes.contains(ids.at(2)), timeout);
        QCOMPARE(client.notes.keys().size(), 2);
        QVERIFY(client.notes.contains(ids.at(0)) && client.notes.contains(added));
        QCOMPARE(client.folders.keys(), QStringList{JoplinServerFixture::notebookId()});
        QVERIFY(client.failures.isEmpty());
        QVERIFY(client.connection.isEmpty());
    }

    void renewsAnExpiredSessionWithTheKeptPassword()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        const auto url = server.url().toString();
        QCOMPARE(client.source.open(url, email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.listed.count(), 1, timeout);
        const auto kept = client.stored(url);
        QVERIFY(kept && !kept->passwordRequired());

        server.expireSession();
        QSignalSpy noteReady(&client.source, &LibrarySource::noteReady);
        client.source.loadNote(JoplinServerFixture::noteIds().first(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(noteReady.count(), 1, timeout);
        QCOMPARE(server.signInCount(), 2);
        QVERIFY(client.connection.isEmpty());
        QVERIFY(!client.source.passwordRequired());
        // The store gets the new session.
        const auto renewed = client.stored(url);
        QVERIFY(renewed && renewed->credentials.sessionToken != kept->credentials.sessionToken);

        // Without a password, open uses the kept session and does not sign in again.
        QCOMPARE(client.source.open(url, email), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.listed.count(), 2, timeout);
        QCOMPARE(server.signInCount(), 2);
        QCOMPARE(client.notes.size(), 3);
    }

    void asksForThePasswordWithoutAKeptOne()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        // With no keyring, the store keeps the session in a file but never the password.
        Client client(false);
        const auto url = server.url().toString();
        QCOMPARE(client.source.open(url, email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.listed.count(), 1, timeout);
        const auto kept = client.stored(url);
        QVERIFY(kept);
        QCOMPARE(kept->storage, JoplinServerCredentials::Storage::File);
        QVERIFY(kept->passwordRequired());

        server.expireSession();
        QSignalSpy openFailed(&client.source, &LibrarySource::noteOpenFailed);
        client.source.loadNote(JoplinServerFixture::noteIds().first(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(openFailed.count(), 1, timeout);
        QCOMPARE(connectionStatus(client.connection), Status::AuthenticationRequired);
        QVERIFY(client.source.passwordRequired());
        QCOMPARE(server.signInCount(), 1);
        QVERIFY(!openFailed.first().at(1).toString().contains(kept->credentials.sessionToken));

        // The kept session has ended too.
        client.connection.clear();
        QCOMPARE(client.source.open(url, email), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.connection.count(), 1, timeout);
        QCOMPARE(connectionStatus(client.connection), Status::AuthenticationRequired);
        QVERIFY(client.source.passwordRequired());
        QCOMPARE(client.listed.count(), 1);

        // An account with nothing kept needs the password before any request.
        client.connection.clear();
        const auto requests = server.requestCount();
        QCOMPARE(client.source.open(url, u"other@faristol.test"_s), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.connection.count(), 1, timeout);
        QCOMPARE(connectionStatus(client.connection), Status::AuthenticationRequired);
        QVERIFY(client.source.passwordRequired());
        QCOMPARE(server.requestCount(), requests);

        // A wrong password is refused.
        client.connection.clear();
        client.failures.clear();
        QCOMPARE(client.source.open(url, email, u"wrong-password"_s), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.connection.count(), 1, timeout);
        QCOMPARE(connectionStatus(client.connection), Status::AuthenticationRequired);
        QCOMPARE(client.failures.count(), 1);
        QVERIFY(!client.failures.first().at(0).toString().contains(u"wrong-password"_s));
    }

    void reportsAnUnreachableServer()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        const auto url = server.url().toString();

        server.setOnline(false);
        QCOMPARE(client.source.open(url, email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.connection.count(), 1, timeout);
        QCOMPARE(connectionStatus(client.connection), Status::BackendUnavailable);
        QCOMPARE(client.failures.count(), 1);
        QVERIFY(client.started.isEmpty());

        // A server that fails with 5xx is unavailable too.
        server.setOnline(true);
        server.failNextRequests(1, 503);
        client.connection.clear();
        QCOMPARE(client.source.open(url, email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.connection.count(), 1, timeout);
        QCOMPARE(connectionStatus(client.connection), Status::BackendUnavailable);
        QVERIFY(client.started.isEmpty());

        // A note that opens while the server is gone fails with the same status.
        client.connection.clear();
        QCOMPARE(client.source.open(url, email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.listed.count(), 1, timeout);
        server.setOnline(false);
        QSignalSpy openFailed(&client.source, &LibrarySource::noteOpenFailed);
        client.source.loadNote(JoplinServerFixture::noteIds().first(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(openFailed.count(), 1, timeout);
        QCOMPARE(connectionStatus(client.connection), Status::BackendUnavailable);
    }

    void refusesPlainHttpToAnotherComputer()
    {
        Client client;
        const auto problem = client.source.open(u"http://joplin.example.com"_s, email, password);
        QVERIFY(problem.contains(u"https://"_s));
        QVERIFY(!client.source.open(u"https://joplin.example.com"_s, u"  "_s, password).isEmpty());
        QVERIFY(client.source.mutationIdentity().isEmpty());
        QTest::qWait(100);
        QVERIFY(client.started.isEmpty());
        QVERIFY(client.failures.isEmpty());
        QVERIFY(client.connection.isEmpty());
    }

    void keepsAStableMutationIdentity()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        const auto url = server.url().toString();
        QVERIFY(client.source.mutationIdentity().isEmpty());

        QCOMPARE(client.source.open(url + u'/', email, password), QString());
        const auto identity = client.source.mutationIdentity();
        QVERIFY(identity.startsWith("joplin-server:"));
        QVERIFY(!identity.contains(email.toUtf8()));
        client.source.close();
        QVERIFY(client.source.mutationIdentity().isEmpty());

        QCOMPARE(client.source.open(url, email, password), QString());
        QCOMPARE(client.source.mutationIdentity(), identity);
        QCOMPARE(client.source.open(url, u"other@faristol.test"_s, password), QString());
        QVERIFY(client.source.mutationIdentity() != identity);
        QCOMPARE(client.source.open(u"http://localhost:%1"_s.arg(server.url().port()), email, password), QString());
        QVERIFY(client.source.mutationIdentity() != identity);
        client.source.close();
    }

    void scopesTheCacheToTheAccount()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        const auto root = client.directory.filePath(u"cache"_s);
        client.source.setCacheDirectory(root);
        const auto url = server.url().toString();

        QCOMPARE(client.source.open(url + u'/', email, password), QString());
        const auto folder = client.source.cacheDirectory();
        QCOMPARE(QFileInfo(folder).absolutePath(), QFileInfo(root).absoluteFilePath());
        QVERIFY(!folder.contains(email));
        QCOMPARE(client.source.open(url, email, password), QString());
        QCOMPARE(client.source.cacheDirectory(), folder);
        // Two accounts never share a cache folder.
        QCOMPARE(client.source.open(url, u"other@faristol.test"_s, password), QString());
        QVERIFY(!client.source.cacheDirectory().isEmpty());
        QVERIFY(client.source.cacheDirectory() != folder);
        QCOMPARE(client.source.open(u"http://localhost:%1"_s.arg(server.url().port()), email, password), QString());
        QVERIFY(client.source.cacheDirectory() != folder);
        client.source.close();
        QVERIFY(client.source.cacheDirectory().isEmpty());
    }

    void readsTheCacheOffline()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto url = server.url().toString();
        const auto ids = JoplinServerFixture::noteIds();
        const auto resourceId = JoplinServerFixture::resourceId();
        QTemporaryDir directory;
        const auto cacheRoot = directory.filePath(u"joplin-server"_s);
        auto keyring = std::make_shared<QHash<QString, QByteArray>>();
        QVERIFY(server.editNoteRemotely(ids.at(1), u"Lighthouse note"_s, u"Offline lighthouse keeper"_s));

        // Without a cache, an unreachable server fails as before.
        server.setOnline(false);
        {
            Library library(nullptr, nullptr, directory.path());
            library.setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true, keyring));
            QSignalSpy refused(&library, &Library::serverConnectionFailed);
            QCOMPARE(library.connectServer(url, email, password), QString());
            QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, timeout);
            QCOMPARE(refused.first().at(0).value<Status>(), Status::BackendUnavailable);
            QVERIFY(!library.serverOffline());
            QCOMPARE(library.sourceKind(), LibrarySource::Kind::None);
        }
        server.setOnline(true);

        // An online load fills the cache, and the reader opens the attachment.
        QString token;
        {
            Library library(nullptr, nullptr, directory.path());
            auto store = memoryStore(directory.filePath(u"sign-in"_s), true, keyring);
            auto &kept = *store;
            library.setServerCredentials(std::move(store));
            QSignalSpy finished(&library, &LibraryOperations::searchLoadFinished);
            QCOMPARE(library.connectServer(url, email, password), QString());
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
            QVERIFY(finished.first().at(0).toBool());
            QVERIFY(!library.serverOffline());
            QCOMPARE(searchHits(library, u"lighthouse"_s), QStringList{ids.at(1)});
            QCOMPARE(loadedResource(library, resourceId).value(u"state"_s).toString(), u"ready"_s);
            const auto credentials = storedCredentials(kept, url);
            QVERIFY(credentials && !credentials->credentials.sessionToken.isEmpty());
            token = credentials->credentials.sessionToken;
        }

        // A new library opens from the cache with the server gone. Its search index starts empty,
        // so the bodies come from the cache.
        server.setOnline(false);
        const auto indexFiles = QDir(directory.path()).entryList({u"server-*"_s}, QDir::Files);
        QVERIFY(!indexFiles.isEmpty());
        for (const auto &name : indexFiles)
            QVERIFY(QFile::remove(directory.filePath(name)));
        {
            Library library(nullptr, nullptr, directory.path());
            library.setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true, keyring));
            QSignalSpy listed(&library, &LibraryOperations::libraryListed);
            QSignalSpy finished(&library, &LibraryOperations::searchLoadFinished);
            QSignalSpy offline(&library, &Library::serverOfflineChanged);
            QSignalSpy refused(&library, &Library::serverConnectionFailed);
            QSignalSpy failures(&library, &LibraryOperations::failed);
            QCOMPARE(library.connectServer(url, email), QString());
            QTRY_COMPARE_WITH_TIMEOUT(listed.count(), 1, timeout);
            QCOMPARE(library.sourceKind(), LibrarySource::Kind::Server);
            QCOMPARE(library.notebooks()->count(), 1);
            QCOMPARE(library.notes()->count(), 3);
            QCOMPARE(library.notes()->get(ids.at(1)).toMap().value(u"title"_s).toString(), u"Lighthouse note"_s);
            QTRY_VERIFY_WITH_TIMEOUT(library.serverOffline(), timeout);
            QCOMPARE(offline.count(), 1);
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
            QVERIFY(finished.first().at(0).toBool());
            QCOMPARE(searchHits(library, u"lighthouse"_s), QStringList{ids.at(1)});

            QSignalSpy noteReady(&library, &LibraryOperations::noteReady);
            library.loadNote(ids.at(1), 5);
            QTRY_COMPARE_WITH_TIMEOUT(noteReady.count(), 1, timeout);
            QCOMPARE(noteReady.first().at(1).toMap().value(u"body"_s).toString(), u"Offline lighthouse keeper"_s);
            const auto attachment = loadedResource(library, resourceId);
            QCOMPARE(attachment.value(u"state"_s).toString(), u"ready"_s);
            QFile copy(QUrl(attachment.value(u"source"_s).toString()).toLocalFile());
            QVERIFY(copy.open(QIODevice::ReadOnly));
            QCOMPARE(copy.readAll(), QByteArray("Fixture attachment text"));
            QVERIFY(refused.isEmpty());
            QVERIFY(failures.isEmpty());

            // The cache is the owner's only, and holds neither the password nor the session.
            const auto modes = fileModes(cacheRoot);
            QVERIFY(modes.size() > 5);
            for (auto mode = modes.cbegin(); mode != modes.cend(); ++mode) {
                QVERIFY2(S_ISDIR(*mode) || S_ISREG(*mode), qPrintable(mode.key()));
                QVERIFY2((*mode & 07777) == (S_ISDIR(*mode) ? 0700 : 0600), qPrintable(mode.key()));
                if (S_ISREG(*mode)) {
                    QFile file(mode.key());
                    QVERIFY(file.open(QIODevice::ReadOnly));
                    const auto content = file.readAll();
                    QVERIFY2(!content.contains(password.toUtf8()) && !content.contains(token.toUtf8()), qPrintable(mode.key()));
                }
            }

            // Once the server is back, a refresh applies what changed while it was gone.
            QVERIFY(server.editNoteRemotely(ids.at(0), u"Back online"_s, u"Changed while offline"_s));
            server.setOnline(true);
            library.refreshServer();
            QTRY_COMPARE_WITH_TIMEOUT(library.notes()->get(ids.at(0)).toMap().value(u"title"_s).toString(), u"Back online"_s, timeout);
            QVERIFY(!library.serverOffline());
            QCOMPARE(offline.count(), 2);
            QVERIFY(refused.isEmpty());
        }
    }

    void opensFromTheCacheThenAppliesTheDelta()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto url = server.url().toString();
        const auto ids = JoplinServerFixture::noteIds();
        QTemporaryDir directory;
        auto keyring = std::make_shared<QHash<QString, QByteArray>>();
        {
            Library library(nullptr, nullptr, directory.path());
            library.setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true, keyring));
            QSignalSpy finished(&library, &LibraryOperations::searchLoadFinished);
            QCOMPARE(library.connectServer(url, email, password), QString());
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
        }

        QVERIFY(server.editNoteRemotely(ids.at(2), u"Edited elsewhere"_s, u"Edited body"_s));
        Library library(nullptr, nullptr, directory.path());
        library.setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true, keyring));
        QSignalSpy listed(&library, &LibraryOperations::libraryListed);
        // The rows as they are when the library is listed, before any later change arrives.
        int listedNotes = 0;
        QString listedTitle;
        QObject::connect(&library, &LibraryOperations::libraryListed, &library, [&]() {
            listedNotes = library.notes()->count();
            listedTitle = library.notes()->get(ids.at(2)).toMap().value(u"title"_s).toString();
        });
        const auto requests = server.requestCount();
        QCOMPARE(library.connectServer(url, email), QString());
        // The cached rows show first, then the delta from the cached cursor updates them.
        QTRY_COMPARE_WITH_TIMEOUT(listed.count(), 1, timeout);
        QCOMPARE(listedNotes, 3);
        QCOMPARE(listedTitle, u"Server note 3"_s);
        QTRY_COMPARE_WITH_TIMEOUT(library.notes()->get(ids.at(2)).toMap().value(u"title"_s).toString(), u"Edited elsewhere"_s, timeout);
        // info.json, one delta page and the one changed item: no sign-in and no full walk.
        QTRY_COMPARE_WITH_TIMEOUT(server.requestCount() - requests, 3, timeout);
        QCOMPARE(server.signInCount(), 1);
        QVERIFY(!library.serverOffline());
        QCOMPARE(listed.count(), 1);
    }

    // Signing out deletes what the account left on this computer: its offline cache and its search
    // index, also for an account that is not open. The files of another account stay, and so do the
    // files that a link in the cache points to.
    void signOutRemovesTheAccountData()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto url = server.url().toString();
        QTemporaryDir directory;
        QTemporaryDir outside;
        const QDir index(directory.path());
        const QDir cacheRoot(directory.filePath(u"joplin-server"_s));
        const auto digest = JoplinServerSource::accountDigest(url + u'/', u' ' + email);
        const auto indexFile = [&index](const QByteArray &accountDigest) {
            const auto identity = JoplinServerSource::accountIdentity(accountDigest);
            return index.filePath(u"server-"_s + QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha1).toHex()) + u".sqlite"_s);
        };
        const auto folder = cacheRoot.filePath(QString::fromLatin1(digest));
        const auto gone = [](const QString &path) {
            const QFileInfo info(path);
            return !info.exists() && !info.isSymLink();
        };
        QVERIFY(QFile(outside.filePath(u"keep.txt"_s)).open(QIODevice::WriteOnly));
        auto keyring = std::make_shared<QHash<QString, QByteArray>>();
        {
            Library library(nullptr, nullptr, directory.path());
            library.setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true, keyring));
            QSignalSpy finished(&library, &LibraryOperations::searchLoadFinished);
            QCOMPARE(library.connectServer(url, email, password), QString());
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
            QCOMPARE(library.notes()->count(), 3);
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(QDir(folder).filePath(u"library.cache"_s)), timeout);
            QVERIFY(QFileInfo::exists(indexFile(digest)));

            // Another account: its cache and index stay. A third account's folder is a link out of
            // the cache: the link goes, never what it points to.
            const auto other = JoplinServerSource::accountDigest(url, u"other@faristol.test"_s);
            const auto third = JoplinServerSource::accountDigest(url, u"third@faristol.test"_s);
            QVERIFY(QDir().mkpath(cacheRoot.filePath(QString::fromLatin1(other))));
            QVERIFY(QFile(cacheRoot.filePath(QString::fromLatin1(other) + u"/library.cache"_s)).open(QIODevice::WriteOnly));
            QVERIFY(QFile(indexFile(other)).open(QIODevice::WriteOnly));
            QVERIFY(QFile::link(outside.path(), cacheRoot.filePath(QString::fromLatin1(third))));
            QVERIFY(QFile(indexFile(third)).open(QIODevice::WriteOnly));
            QVERIFY(QFile::link(outside.path(), QDir(folder).filePath(u"outside"_s)));

            library.signOutServer(url, email);
            QCOMPARE(library.sourceKind(), LibrarySource::Kind::None);
            QCOMPARE(library.notes()->count(), 0);
            library.signOutServer(url, u"third@faristol.test"_s);
            QTRY_VERIFY_WITH_TIMEOUT(gone(folder), timeout);
            for (const auto &suffix : {u""_s, u"-wal"_s, u"-shm"_s, u"-journal"_s})
                QTRY_VERIFY_WITH_TIMEOUT(gone(indexFile(digest) + suffix), timeout);
            QTRY_VERIFY_WITH_TIMEOUT(gone(cacheRoot.filePath(QString::fromLatin1(third))), timeout);
            QTRY_VERIFY_WITH_TIMEOUT(gone(indexFile(third)), timeout);
            QVERIFY(QFileInfo::exists(outside.filePath(u"keep.txt"_s)));
            QVERIFY(QFileInfo::exists(cacheRoot.filePath(QString::fromLatin1(other) + u"/library.cache"_s)));
            QVERIFY(QFileInfo::exists(indexFile(other)));
            const auto credentials = storedCredentials(*memoryStore(directory.filePath(u"sign-in"_s), true, keyring), url);
            QVERIFY(credentials);
            QCOMPARE(credentials->status, JoplinServerCredentials::Status::NotFound);
        }

        // A sign-in with a wrong password then finds nothing to show.
        Library library(nullptr, nullptr, directory.path());
        library.setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true, keyring));
        QSignalSpy ready(&library, &LibraryOperations::libraryReady);
        QSignalSpy refused(&library, &Library::serverConnectionFailed);
        QCOMPARE(library.connectServer(url, email, u"not-the-password"_s), QString());
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, timeout);
        QCOMPARE(refused.first().at(0).value<Status>(), Status::AuthenticationRequired);
        QVERIFY(refused.first().at(2).toBool());
        QCOMPARE(ready.count(), 0);
        QCOMPARE(library.notes()->count(), 0);
        QCOMPARE(library.notebooks()->count(), 0);
        QVERIFY(gone(folder));
    }

    // A password that the server refuses shows none of the cached library, even for an account that
    // never signed out. A password that cannot reach the server shows the cache offline, but only
    // the server confirms the sign-in.
    void refusedPasswordShowsNoCache()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto url = server.url().toString();
        QTemporaryDir directory;
        auto keyring = std::make_shared<QHash<QString, QByteArray>>();
        {
            Library library(nullptr, nullptr, directory.path());
            library.setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true, keyring));
            QSignalSpy finished(&library, &LibraryOperations::searchLoadFinished);
            QSignalSpy signedIn(&library, &Library::serverSignedIn);
            QCOMPARE(library.connectServer(url, email, password), QString());
            QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
            QCOMPARE(signedIn.count(), 1);
        }

        Library library(nullptr, nullptr, directory.path());
        library.setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true, keyring));
        QSignalSpy ready(&library, &LibraryOperations::libraryReady);
        QSignalSpy refused(&library, &Library::serverConnectionFailed);
        QSignalSpy signedIn(&library, &Library::serverSignedIn);
        QCOMPARE(library.connectServer(url, email, u"not-the-password"_s), QString());
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, timeout);
        QCOMPARE(refused.first().at(0).value<Status>(), Status::AuthenticationRequired);
        QVERIFY(refused.first().at(2).toBool());
        QCOMPARE(ready.count(), 0);
        QCOMPARE(library.notes()->count(), 0);
        QCOMPARE(library.sourceKind(), LibrarySource::Kind::None);
        QCOMPARE(signedIn.count(), 0);

        server.setOnline(false);
        QSignalSpy listed(&library, &LibraryOperations::libraryListed);
        QCOMPARE(library.connectServer(url, email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(listed.count(), 1, timeout);
        QCOMPARE(library.notes()->count(), 3);
        QTRY_VERIFY_WITH_TIMEOUT(library.serverOffline(), timeout);
        QCOMPARE(refused.count(), 1);
        QCOMPARE(signedIn.count(), 0);

        // Once the server is back, a refresh signs in with the password that never reached it.
        server.setOnline(true);
        const auto signIns = server.signInCount();
        library.refreshServer();
        QTRY_COMPARE_WITH_TIMEOUT(signedIn.count(), 1, timeout);
        QVERIFY(!library.serverOffline());
        QCOMPARE(server.signInCount(), signIns + 1);
        QCOMPARE(refused.count(), 1);
    }

    void refusesEncryptedItems()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto locked = u"e0000000000000000000000000000001"_s;
        const auto lockedResource = u"e0000000000000000000000000000002"_s;
        const auto time = QDateTime::currentMSecsSinceEpoch();
        server.setEndToEndEncryption(true);
        server.editRemotely(itemName(locked),
                            withProperties(JoplinItemCodec::newNoteContent(locked, JoplinServerFixture::notebookId(), {}, {}, time),
                                           {{u"encryption_applied"_s, u"1"_s}, {u"encryption_cipher_text"_s, u"JED01secret"_s}}));
        server.editRemotely(u".resource/"_s + lockedResource, u"JED01secret"_s);
        server.editRemotely(itemName(lockedResource),
                            withProperties(JoplinItemCodec::newResourceContent(lockedResource, u"photo.png"_s, u"image/png"_s, u"png"_s, 11, time),
                                           {{u"encryption_blob_encrypted"_s, u"1"_s}}));
        Client client;
        QCOMPARE(client.source.open(server.url().toString(), email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.listed.count(), 1, timeout);
        QVERIFY(client.source.endToEndEncrypted());
        QVERIFY(!client.source.capabilities().saveNotes);

        const auto row = client.notes.value(locked);
        QCOMPARE(row.value(u"title"_s).toString(), u"Encrypted note"_s);
        QCOMPARE(row.value(u"read_only_reason"_s).toString(), u"encrypted"_s);
        QVERIFY(!row.contains(u"encryption_cipher_text"_s));
        QVERIFY(!client.bodies.contains(locked));

        QSignalSpy noteReady(&client.source, &LibrarySource::noteReady);
        client.source.loadNote(locked, 1);
        QTRY_COMPARE_WITH_TIMEOUT(noteReady.count(), 1, timeout);
        QVERIFY(!noteReady.first().at(1).toMap().contains(u"body"_s));

        QSignalSpy resourceFailed(&client.source, &LibrarySource::resourceFailed);
        client.source.loadResource(lockedResource);
        QTRY_COMPARE_WITH_TIMEOUT(resourceFailed.count(), 1, timeout);
        QCOMPARE(resourceFailed.first().at(1).toString(), u"photo.png"_s);
        QVERIFY(resourceFailed.first().at(2).toString().contains(u"encrypted"_s));

        // A sync version that Faristol does not support is refused before any item is read.
        server.editRemotely(u"info.json"_s, uR"({"version":4})"_s);
        client.connection.clear();
        QCOMPARE(client.source.open(server.url().toString(), email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.connection.count(), 1, timeout);
        QCOMPARE(connectionStatus(client.connection), Status::InvalidRequest);
        QCOMPARE(client.started.count(), 1);
    }

    // A save reads the note on the server, uploads it only when the note is still the version that
    // Faristol loaded, then reads it back. Refusals and an unreachable server keep the draft.
    void savesNotesWithARevisionCheck()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        QCOMPARE(client.source.open(server.url().toString(), email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.listed.count(), 1, timeout);
        const auto ids = JoplinServerFixture::noteIds();
        const auto notebook = JoplinServerFixture::notebookId();

        // info.json, the note, the upload and the read-back.
        const auto first = loadedNote(client.source, ids.at(0));
        QVERIFY(first.value(u"editable"_s).toBool());
        auto requests = server.requestCount();
        const auto saved = save(client.source, notebook, first, {{u"title"_s, u"Saved title"_s}, {u"body"_s, u"Saved body"_s}});
        QVERIFY(saved);
        QCOMPARE(saved->status, Status::Confirmed);
        QCOMPARE(server.requestCount() - requests, 4);
        const auto stored = serverItem(server, ids.at(0));
        QVERIFY(stored);
        QCOMPARE(stored->fields.value(u"title"_s).toString(), u"Saved title"_s);
        QCOMPARE(stored->fields.value(u"body"_s).toString(), u"Saved body"_s);
        QVERIFY(stored->fields.value(u"updated_time"_s).toLongLong() > first.value(u"updated_time"_s).toLongLong());
        QCOMPARE(stored->fields.value(u"created_time"_s), first.value(u"created_time"_s));
        QCOMPARE(stored->fields.value(u"order"_s), first.value(u"order"_s));
        QCOMPARE(saved->note.value(u"updated_time"_s), stored->fields.value(u"updated_time"_s));
        QCOMPARE(saved->note.value(u"body"_s).toString(), u"Saved body"_s);
        QVERIFY(saved->note.value(u"editable"_s).toBool());

        // Another client changed the note after Faristol loaded it: nothing is uploaded.
        const auto second = loadedNote(client.source, ids.at(1));
        QVERIFY(server.editNoteRemotely(ids.at(1), u"Remote title"_s, u"Remote body"_s));
        requests = server.requestCount();
        const auto stale = save(client.source, notebook, second, {{u"title"_s, u"Mine"_s}, {u"body"_s, u"Mine"_s}});
        QVERIFY(stale);
        QCOMPARE(stale->status, Status::StaleRevision);
        QCOMPARE(server.requestCount() - requests, 2);
        QCOMPARE(serverItem(server, ids.at(1))->fields.value(u"title"_s).toString(), u"Remote title"_s);

        // A read-back that does not show the upload does not confirm the save.
        const auto current = loadedNote(client.source, ids.at(1));
        server.ignoreNextUpload();
        const auto unconfirmed = save(client.source, notebook, current, {{u"body"_s, u"Lost"_s}});
        QVERIFY(unconfirmed);
        QCOMPARE(unconfirmed->status, Status::WriteUnconfirmed);

        // A server refusal is not a conflict, and isReadOnly is not a refused session.
        const auto signIns = server.signInCount();
        const QList<std::tuple<int, QString, Status>> refusals{{413, {}, Status::PayloadTooLarge},
                                                               {409, {}, Status::ReadOnly},
                                                               {422, {}, Status::ReadOnly},
                                                               {403, u"isReadOnly"_s, Status::ReadOnly}};
        for (const auto &[httpStatus, code, expected] : refusals) {
            server.rejectNextUpload(httpStatus, code);
            const auto refused = save(client.source, notebook, current, {{u"body"_s, u"Refused"_s}});
            QVERIFY(refused);
            QCOMPARE(refused->status, expected);
            QVERIFY(!refused->reason.isEmpty());
        }
        QCOMPARE(server.signInCount(), signIns);
        QVERIFY(!server.content(itemName(ids.at(1))).contains(u"Refused"_s));

        // An encrypted note is refused before any upload.
        const auto third = loadedNote(client.source, ids.at(2));
        server.editRemotely(
            itemName(ids.at(2)),
            withProperties(server.rawContent(itemName(ids.at(2))), {{u"encryption_applied"_s, u"1"_s}, {u"encryption_cipher_text"_s, u"JED01secret"_s}}));
        const auto encrypted = save(client.source, notebook, third, {{u"body"_s, u"Plain"_s}});
        QVERIFY(encrypted);
        QCOMPARE(encrypted->status, Status::ReadOnly);
        QVERIFY(!server.content(itemName(ids.at(2))).contains(u"Plain"_s));

        // An unreachable server: nothing is kept for later, and the same save works once it is back.
        server.setOnline(false);
        const auto offline = save(client.source, notebook, current, {{u"body"_s, u"Offline draft"_s}});
        QVERIFY(offline);
        QCOMPARE(offline->status, Status::BackendUnavailable);
        server.setOnline(true);
        QTest::qWait(200);
        QVERIFY(!server.content(itemName(ids.at(1))).contains(u"Offline draft"_s));
        const auto retried = save(client.source, notebook, current, {{u"body"_s, u"Offline draft"_s}});
        QVERIFY(retried);
        QCOMPARE(retried->status, Status::Confirmed);

        // A session that ends renews with the kept password before the save goes on.
        server.expireSession();
        const auto renewed = save(client.source, notebook, retried->note, {{u"body"_s, u"After renewal"_s}});
        QVERIFY(renewed);
        QCOMPARE(renewed->status, Status::Confirmed);
        QCOMPARE(server.signInCount(), signIns + 1);

        // Without a kept password, the save needs the password again.
        Client withoutKeyring(false);
        QCOMPARE(withoutKeyring.source.open(server.url().toString(), email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(withoutKeyring.listed.count(), 1, timeout);
        const auto latest = loadedNote(withoutKeyring.source, ids.at(1));
        server.expireSession();
        const auto refusedSession = save(withoutKeyring.source, notebook, latest, {{u"body"_s, u"No session"_s}});
        QVERIFY(refusedSession);
        QCOMPARE(refusedSession->status, Status::AuthenticationRequired);
        QCOMPARE(connectionStatus(withoutKeyring.connection), Status::AuthenticationRequired);
        QVERIFY(withoutKeyring.source.passwordRequired());
        QVERIFY(!server.content(itemName(ids.at(1))).contains(u"No session"_s));

        // A close drops the requests of a save that runs, and the save still answers, once.
        int answers = 0;
        std::optional<LibrarySource::WriteResult> dropped;
        client.source.writeNote({notebook, ids.at(1), renewed->note, {{u"body"_s, u"Dropped"_s}}, {}, false},
                                always,
                                [&answers, &dropped](LibrarySource::WriteResult result) {
                                    ++answers;
                                    dropped = std::move(result);
                                });
        client.source.close();
        QTRY_VERIFY_WITH_TIMEOUT(dropped.has_value(), timeout);
        QCOMPARE(dropped->status, Status::LibraryChanged);
        QTest::qWait(100);
        QCOMPARE(answers, 1);
    }

    // New notes, notebooks and attachments, notebook changes and the Trash use the same read,
    // upload and read-back as a save.
    void createsItemsAndMovesThemToTheTrash()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        Client client;
        QCOMPARE(client.source.open(server.url().toString(), email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(client.listed.count(), 1, timeout);
        const auto notebook = JoplinServerFixture::notebookId();

        // A new note from the editor, in a notebook that exists.
        const auto created = save(client.source, notebook, {}, {{u"title"_s, u"Created"_s}, {u"body"_s, u"Created body"_s}});
        QVERIFY(created);
        QCOMPARE(created->status, Status::Confirmed);
        const auto noteId = created->note.value(u"id"_s).toString();
        QVERIFY(JoplinItemCodec::itemId().match(noteId).hasMatch());
        const auto storedNote = serverItem(server, noteId);
        QVERIFY(storedNote);
        QCOMPARE(storedNote->type, JoplinItemCodec::noteType);
        QCOMPARE(storedNote->fields.value(u"parent_id"_s).toString(), notebook);
        QCOMPARE(storedNote->fields.value(u"body"_s).toString(), u"Created body"_s);
        QVERIFY(client.source.unconfirmedNote().isEmpty());
        const auto orphan = save(client.source, u"f0000000000000000000000000000009"_s, {}, {{u"title"_s, u"Lost"_s}, {u"body"_s, QString()}});
        QVERIFY(orphan);
        QCOMPARE(orphan->status, Status::InvalidParent);

        // A new notebook. Another try of the same plan finds it and uploads nothing.
        const auto folderId = u"d0000000000000000000000000000001"_s;
        const LibrarySource::PlannedCreate plan{LibrarySource::CreateKind::Notebook, folderId, {}, u"Created notebook"_s, {}, {}, {}, {}};
        const auto notebookCreated = answer([&](const LibrarySource::WriteDone &done) {
            client.source.writePlannedCreate(plan, false, always, done);
        });
        QVERIFY(notebookCreated);
        QCOMPARE(notebookCreated->status, Status::Confirmed);
        QCOMPARE(serverItem(server, folderId)->type, JoplinItemCodec::folderType);
        auto requests = server.requestCount();
        const auto again = answer([&](const LibrarySource::WriteDone &done) {
            client.source.writePlannedCreate(plan, false, always, done);
        });
        QVERIFY(again);
        QCOMPARE(again->status, Status::Confirmed);
        QCOMPARE(server.requestCount() - requests, 2);

        // Rename and move it with the revision that a read gives. An old revision is stale.
        const auto read = answer([&](const LibrarySource::WriteDone &done) {
            client.source.readNotebookForWrite(folderId, always, done);
        });
        QVERIFY(read);
        QCOMPARE(read->status, Status::Confirmed);
        const auto revision = LibrarySource::noteETag(read->note);
        const auto renamed = answer([&](const LibrarySource::WriteDone &done) {
            client.source.writeNotebook(folderId, {{u"title"_s, u"Renamed"_s}, {u"parent_id"_s, notebook}}, revision, always, done);
        });
        QVERIFY(renamed);
        QCOMPARE(renamed->status, Status::Confirmed);
        QCOMPARE(serverItem(server, folderId)->fields.value(u"title"_s).toString(), u"Renamed"_s);
        QCOMPARE(serverItem(server, folderId)->fields.value(u"parent_id"_s).toString(), notebook);
        const auto staleRename = answer([&](const LibrarySource::WriteDone &done) {
            client.source.writeNotebook(folderId, {{u"title"_s, u"Again"_s}}, revision, always, done);
        });
        QVERIFY(staleRename);
        QCOMPARE(staleRename->status, Status::StaleRevision);

        // An attachment: the file, then its resource item, both read back.
        QSignalSpy resourceCreated(&client.source, &LibrarySource::resourceCreated);
        QSignalSpy resourceRefused(&client.source, &LibrarySource::resourceCreateFailed);
        const QByteArray data("Attached on the server");
        const QVariantMap file{{u"title"_s, u"report.txt"_s}, {u"mime"_s, u"text/plain"_s}, {u"extension"_s, u"txt"_s}};
        client.source.createResource(data, file, 3);
        QVERIFY(resourceCreated.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(resourceCreated.count(), 1, timeout);
        QVERIFY(resourceRefused.isEmpty());
        QCOMPARE(resourceCreated.first().at(0).toInt(), 3);
        const auto resource = resourceCreated.first().at(1).toMap();
        const auto resourceId = resource.value(u"id"_s).toString();
        QCOMPARE(resource.value(u"title"_s).toString(), u"report.txt"_s);
        QCOMPARE(resource.value(u"mime"_s).toString(), u"text/plain"_s);
        QCOMPARE(server.rawContent(u".resource/"_s + resourceId), data);
        const auto resourceItem = serverItem(server, resourceId);
        QVERIFY(resourceItem);
        QCOMPARE(resourceItem->type, JoplinItemCodec::resourceType);
        QCOMPARE(resourceItem->fields.value(u"size"_s).toLongLong(), data.size());
        // A refused file leaves nothing behind.
        const auto names = server.itemNames();
        server.rejectNextUpload(413);
        client.source.createResource(data, file, 4);
        QTRY_COMPARE_WITH_TIMEOUT(resourceRefused.count(), 1, timeout);
        QCOMPARE(resourceRefused.first().at(0).toInt(), 4);
        QCOMPARE(server.itemNames(), names);

        // The Trash and back, as the trash pipeline plans each step.
        const auto [trashed, toTrash] = trashStep(client.source, false, noteId, false);
        QVERIFY(toTrash);
        QCOMPARE(toTrash->status, Status::Confirmed);
        QVERIFY(client.source.matchesTrashStep(toTrash->note, trashed));
        QVERIFY(serverItem(server, noteId)->fields.value(u"deleted_time"_s).toLongLong() > 0);
        const auto [restored, fromTrash] = trashStep(client.source, false, noteId, true);
        QVERIFY(fromTrash);
        QCOMPARE(fromTrash->status, Status::Confirmed);
        QVERIFY(client.source.matchesTrashStep(fromTrash->note, restored));
        QCOMPARE(serverItem(server, noteId)->fields.value(u"deleted_time"_s).toLongLong(), 0);
        const auto [notebookStep, notebookTrashed] = trashStep(client.source, true, folderId, false);
        QVERIFY(notebookTrashed);
        QCOMPARE(notebookTrashed->status, Status::Confirmed);
        QVERIFY(serverItem(server, folderId)->fields.value(u"deleted_time"_s).toLongLong() > 0);
        // A step planned from an older version is not applied.
        const auto replayed = answer([&](const LibrarySource::WriteDone &done) {
            client.source.writeTrashItem(trashed, always, done);
        });
        QVERIFY(replayed);
        QCOMPARE(replayed->status, Status::RecoveryRequired);
        QCOMPARE(serverItem(server, noteId)->fields.value(u"deleted_time"_s).toLongLong(), 0);
    }

    // Through Library, a conflict keeps the draft and offers a reload, and the offline cache holds
    // what the server confirmed.
    void libraryOffersAReloadOnAConflict()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        QTemporaryDir directory;
        Library library(nullptr, nullptr, directory.path());
        library.setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true));
        QSignalSpy listed(&library, &LibraryOperations::libraryListed);
        QCOMPARE(library.connectServer(server.url().toString(), email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(listed.count(), 1, timeout);
        const auto id = JoplinServerFixture::noteIds().first();
        const auto notebook = JoplinServerFixture::notebookId();

        QSignalSpy noteReady(&library, &LibraryOperations::noteReady);
        QSignalSpy saved(&library, &LibraryOperations::saved);
        QSignalSpy conflict(&library, &LibraryOperations::saveConflict);
        QSignalSpy failures(&library, &LibraryOperations::failed);
        QSignalSpy finished(&library, &LibraryOperations::desktopSaveFinished);
        library.loadNote(id, 1);
        QTRY_COMPARE_WITH_TIMEOUT(noteReady.count(), 1, timeout);
        const auto loaded = noteReady.last().at(1).toMap();
        QVERIFY(library.editable(loaded));

        QVERIFY(server.editNoteRemotely(id, u"Changed elsewhere"_s, u"Remote body"_s));
        const QVariantMap draft{{u"title"_s, u"Draft title"_s}, {u"body"_s, u"Draft body"_s}};
        library.saveNote(notebook, loaded, draft, 5);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, timeout);
        QCOMPARE(conflict.count(), 1);
        QVERIFY(saved.isEmpty());
        QCOMPARE(finished.last().at(0).toInt(), 5);
        QVERIFY(finished.last().at(3).toBool());
        QCOMPARE(serverItem(server, id)->fields.value(u"title"_s).toString(), u"Changed elsewhere"_s);

        // The reload reads the current version, and the draft saves on top of it.
        library.loadNote(id, 2);
        QTRY_COMPARE_WITH_TIMEOUT(noteReady.count(), 2, timeout);
        const auto reloaded = noteReady.last().at(1).toMap();
        QCOMPARE(reloaded.value(u"title"_s).toString(), u"Changed elsewhere"_s);
        library.saveNote(notebook, reloaded, draft, 6);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, timeout);
        QCOMPARE(saved.count(), 1);
        QCOMPARE(library.notes()->get(id).toMap().value(u"title"_s).toString(), u"Draft title"_s);
        QCOMPARE(serverItem(server, id)->fields.value(u"body"_s).toString(), u"Draft body"_s);

        // Offline, a save fails without a conflict, and the note opens from the cache as saved.
        server.setOnline(false);
        library.saveNote(notebook, saved.first().at(0).toMap(), {{u"body"_s, u"Offline body"_s}}, 7);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 3, timeout);
        QVERIFY(!finished.last().at(3).toBool());
        QVERIFY(!failures.isEmpty());
        QCOMPARE(saved.count(), 1);
        QCOMPARE(conflict.count(), 1);
        library.loadNote(id, 3);
        QTRY_COMPARE_WITH_TIMEOUT(noteReady.count(), 3, timeout);
        QCOMPARE(noteReady.last().at(1).toMap().value(u"body"_s).toString(), u"Draft body"_s);
        server.setOnline(true);
        QVERIFY(!server.content(itemName(id)).contains(u"Offline body"_s));
    }

    void libraryAttachesTheServer()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        QTemporaryDir directory;
        Library library(nullptr, nullptr, directory.path());
        library.setServerCredentials(memoryStore(directory.filePath(u"sign-in"_s), true));

        QVERIFY(library.connectServer(u"http://joplin.example.com"_s, email, password).contains(u"https://"_s));
        QCOMPARE(library.sourceKind(), LibrarySource::Kind::None);

        QSignalSpy listed(&library, &LibraryOperations::libraryListed);
        QCOMPARE(library.connectServer(server.url().toString(), email, password), QString());
        QTRY_COMPARE_WITH_TIMEOUT(listed.count(), 1, timeout);
        QCOMPARE(library.sourceKind(), LibrarySource::Kind::Server);
        QCOMPARE(library.notes()->count(), 3);
        QCOMPARE(library.notebooks()->count(), 1);
        QVERIFY(library.canSaveNotes());
        QVERIFY(!library.canCreateNotebooks());
        QVERIFY(!library.canTrash());
        QVERIFY(library.canOpenInJoplin());

        // A session that ends without a kept password reaches the host with passwordRequired.
        QSignalSpy refused(&library, &Library::serverConnectionFailed);
        library.setServerCredentials(memoryStore(directory.filePath(u"no-keyring"_s), false));
        QCOMPARE(library.connectServer(server.url().toString(), email), QString());
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, timeout);
        QCOMPARE(refused.first().at(0).value<Status>(), Status::AuthenticationRequired);
        QVERIFY(refused.first().at(2).toBool());

        library.close();
        QCOMPARE(library.sourceKind(), LibrarySource::Kind::None);
    }
};

QTEST_GUILESS_MAIN(JoplinServerSourceTest)
#include "joplinserversourcetest.moc"
