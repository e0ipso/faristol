#include "Api.h"
#include "FaristolApiAccess.h"
#include "FaristolClientCredentials.h"
#include "FaristolServer.h"
#include "LibraryOperations.h"
#include "SyncFolderSource.h"
#include "clipperfixture.h"
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QHttpHeaders>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QProcess>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#include <QTimeZone>
#include <QTimer>
#include <QUrlQuery>
#include <memory>
#include <tuple>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
using Kind = LibrarySource::CreateKind;
using Status = LibrarySource::WriteStatus;
using Request = LibraryOperations::ApiCreateRequest;
using Result = LibraryOperations::ApiCreateResult;
using FaristolTest::ClipperFixture;

const auto &folderId = ClipperFixture::folderId;
const auto titleKey = u"title"_s;
const auto itemKey = u"id"_s;
const auto bodyKey = u"body"_s;
const auto parentKey = u"parent_id"_s;
const auto deletedKey = u"deleted_time"_s;

QString id(const Result &result)
{
    return result.item.value(itemKey).toString();
}

Request newNote()
{
    return {Kind::Note, folderId, u"Test note"_s, u"Original body"_s, {}, {}, {}};
}

Request newNotebook()
{
    return {Kind::Notebook, {}, u"Test notebook"_s, {}, {}, {}, {}};
}

Request newUpload(const Result &note)
{
    return {Kind::Attachment, id(note), u"sample [file].txt"_s, {}, note.etag, u"text/plain"_s, "test attachment"};
}

Result runCreate(
    LibraryOperations &library,
    const QString &client,
    const QByteArray &key,
    Request request,
    LibraryOperations::CreateAuthorization authorize = [](const QString &) {
        return true;
    })
{
    auto result = std::make_shared<std::optional<Result>>();
    const auto operation = library.createFromApi(library.mutationLibraryId(), client, key, std::move(request), std::move(authorize), [result](Result reply) {
        *result = std::move(reply);
    });
    if (QTest::qWaitFor([result]() {
            return result->has_value();
        })
        && (*result)->operationId == operation)
        return **result;
    QTest::qFail("The create did not return its matching operation", __FILE__, __LINE__);
    return {operation, Status::BackendUnavailable, {}, {}, {}, {}, {}};
}

bool writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool seed(const QDir &folder)
{
    return QDir().mkpath(folder.path()) && writeFile(folder.filePath(u"info.json"_s), R"({"version":3})")
        && writeFile(folder.filePath(folderId + u".md"_s), "Fixture notebook\n\nid: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nparent_id: \ntype_: 2");
}

bool inspectJournal(const QDir &root, const std::function<bool(QSqlDatabase &)> &inspect)
{
    const auto connection = u"fixture-create-journal"_s;
    bool result;
    {
        auto database = QSqlDatabase::addDatabase(u"QSQLITE"_s, connection);
        database.setDatabaseName(root.filePath(u"api-server/creates-v1.sqlite"_s));
        result = database.open() && inspect(database);
    }
    QSqlDatabase::removeDatabase(connection);
    return result;
}

QByteArray runWorker(const QString &entry, const QVariantMap &inputs)
{
    QProcess worker;
    auto environment = QProcessEnvironment::systemEnvironment();
    for (auto it = inputs.cbegin(); it != inputs.cend(); ++it)
        environment.insert(it.key(), it.value().toString());
    worker.setProcessEnvironment(environment);
    worker.setProcessChannelMode(QProcess::MergedChannels);
    worker.start(QCoreApplication::applicationFilePath(), {entry});
    if (!worker.waitForStarted())
        return worker.errorString().toUtf8();
    if (!QTest::qWaitFor(
            [&worker]() {
                return worker.state() == QProcess::NotRunning;
            },
            15000))
        return "Worker timed out";
    if (worker.exitStatus() != QProcess::NormalExit || worker.exitCode() != 0)
        return worker.readAll();
    return {};
}

struct HttpsResponse {
    int status = 0;
    QJsonObject body;
    QByteArray etag;
    QByteArray bytes;
    QByteArray noteEtag;
    QByteArray connection;
};

class FixtureHttpsClient
{
public:
    explicit FixtureHttpsClient(const QJsonObject &connection)
        : origin(connection.value(u"url"_s).toString())
        , trust(connection.value(u"certificate"_s).toString().toLatin1())
    {
        network.setProxy(QNetworkProxy::NoProxy);
    }

    HttpsResponse send(const QByteArray &method,
                       const QString &path,
                       const QUrlQuery &query = {},
                       const QByteArray &body = {},
                       const QByteArray &key = {},
                       const QByteArray &revision = {},
                       const QByteArray &contentType = {})
    {
        if (origin.scheme() != u"https" || trust.isNull())
            return {};
        auto url = origin;
        url.setPath(path);
        url.setQuery(query);
        QNetworkRequest request(url);
        auto tls = QSslConfiguration::defaultConfiguration();
        tls.setCaCertificates({trust});
        tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
        request.setSslConfiguration(tls);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        if (!authorization.isEmpty())
            request.setRawHeader("Authorization", authorization);
        if (!body.isEmpty()) {
            const auto defaultType = path == u"/oauth/token" ? "application/x-www-form-urlencoded" : "application/json";
            request.setRawHeader("Content-Type", contentType.isEmpty() ? QByteArray(defaultType) : contentType);
        }
        if (!key.isEmpty())
            request.setRawHeader("Idempotency-Key", key);
        if (!revision.isEmpty())
            request.setRawHeader("If-Match", revision);

        bool verifiedPeer = false;
        const std::unique_ptr<QNetworkReply> reply(network.sendCustomRequest(request, method, body));
        const auto recordPeer = [&] {
            verifiedPeer |= reply->sslConfiguration().peerCertificate() == trust;
        };
        QObject::connect(reply.get(), &QNetworkReply::encrypted, reply.get(), recordPeer);
        QObject::connect(reply.get(), &QNetworkReply::metaDataChanged, reply.get(), recordPeer);
        if (!reply->isFinished()) {
            // Let the client and listener dispatch I/O continuously during streaming.
            QEventLoop wait;
            QObject::connect(reply.get(), &QNetworkReply::finished, &wait, &QEventLoop::quit);
            QTimer::singleShot(5000, &wait, &QEventLoop::quit);
            wait.exec();
        }
        if (!reply->isFinished()) {
            reply->abort();
            qWarning() << "HTTPS fixture request timed out:" << method << path;
            return {};
        }
        recordPeer();
        if (!verifiedPeer) {
            qWarning() << "HTTPS fixture peer verification failed:" << method << path << reply->errorString();
            return {};
        }
        auto bytes = reply->readAll();
        return {reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                QJsonDocument::fromJson(bytes).object(),
                reply->rawHeader("ETag"),
                std::move(bytes),
                reply->rawHeader("Faristol-Note-ETag"),
                reply->rawHeader("Connection")};
    }

    QByteArray authorization;

private:
    QUrl origin;
    QSslCertificate trust;
    QNetworkAccessManager network;
};

QSet<QString> pageIds(const HttpsResponse &response, QStringView itemMember = {})
{
    QSet<QString> ids;
    for (const auto &entry : response.body.value(u"items"_s).toArray()) {
        const auto row = entry.toObject();
        const auto item = itemMember.isEmpty() ? row : row.value(itemMember).toObject();
        ids.insert(item.value(itemKey).toString());
    }
    return ids;
}

class InterruptedSyncFolder : public SyncFolderSource
{
public:
    QString interruptedItem;

    void writeTrashItem(const TrashStep &step, StillCurrent current, WriteDone done) override
    {
        if (step.id == interruptedItem) {
            done({WriteStatus::WriteUnconfirmed, {}, {}});
            return;
        }
        SyncFolderSource::writeTrashItem(step, std::move(current), std::move(done));
    }
};

struct HttpsLibraryFixture {
    explicit HttpsLibraryFixture(bool remote)
        : remote(remote)
        , source(remote ? static_cast<LibrarySource &>(api) : static_cast<LibrarySource &>(sync))
        , library(source, directory.path(), u"https-library"_s, remote ? &api : nullptr)
        , server(library, listener, {}, {directory.filePath(u"clients.json"_s), directory.filePath(u"api/cert.pem"_s), directory.filePath(u"api/key.pem"_s)})
    {
    }

    bool prepare()
    {
        return directory.isValid() && (remote ? clipper.start(server.clientCredentials()) : seed(files));
    }

    bool addNote(const QString &id, const QString &parent, const QString &body, qint64 deleted = 0, std::optional<qint64> updated = {})
    {
        if (remote) {
            clipper.seedItem(u"notes"_s, id, {{parentKey, parent}, {titleKey, u"Fixture note"_s}, {bodyKey, body}, {deletedKey, deleted}});
            // The clipper fixture gives every seeded item a new time, so an exact time is set after seeding.
            if (updated)
                clipper.notes[id].insert(u"updated_time"_s, *updated);
            return true;
        }
        const auto time = QDateTime::fromMSecsSinceEpoch(updated.value_or(1700000000000), QTimeZone::UTC).toString(Qt::ISODateWithMs);
        return writeFile(files.filePath(id + u".md"_s),
                         u"Fixture note\n\n%1\n\nid: %2\nparent_id: %3\nupdated_time: %4\n"
                         "deleted_time: %5\nmarkup_language: 1\ntype_: 1"_s.arg(body, id, parent, time)
                             .arg(deleted)
                             .toUtf8());
    }

    bool addNotebook(const QString &id, const QString &parent, qint64 deleted = 0)
    {
        if (remote) {
            clipper.seedItem(u"folders"_s, id, {{parentKey, parent}, {titleKey, u"Nested notebook"_s}, {deletedKey, deleted}});
            return true;
        }
        return writeFile(files.filePath(id + u".md"_s),
                         u"Nested notebook\n\nid: %1\nparent_id: %2\nupdated_time: 2023-11-14T22:13:20.000Z\ndeleted_time: %3\ntype_: 2"_s.arg(id, parent)
                             .arg(deleted)
                             .toUtf8());
    }

    void open()
    {
        if (remote)
            api.connectLibrary(u"loopback-https-fixture"_s, clipper.port());
        else
            sync.open(files.path(), true);
    }

    QVariantMap registerWriter(QString &error)
    {
        return server.clientCredentials().createClient(u"HTTPS fixture"_s, {source.mutationIdentity(), folderId, true, true}, error);
    }

    bool remote;
    QTemporaryDir directory;
    QDir files{directory.filePath(u"library"_s)};
    InterruptedSyncFolder sync;
    Api api;
    LibrarySource &source;
    LibraryOperations library;
    ClipperFixture clipper;
    FaristolHttpsListener listener;
    FaristolServer server;
};

int signIn(FixtureHttpsClient &client, const QVariantMap &registration)
{
    const QByteArray basic = registration.value(itemKey).toByteArray() + ':' + registration.value(u"secret"_s).toByteArray();
    client.authorization = "Basic " + basic.toBase64();
    const auto token = client.send("POST", u"/oauth/token"_s, {}, "grant_type=client_credentials");
    const auto accessToken = token.body.value(u"access_token"_s).toString().toLatin1();
    client.authorization = "Bearer " + accessToken;
    return accessToken.isEmpty() && token.status == 200 ? 0 : token.status;
}

void addLibraryBackendRows()
{
    QTest::addColumn<bool>("remote");
    QTest::newRow("sync folder") << false;
    QTest::newRow("Web Clipper") << true;
}

// A granted root with a child and a grandchild notebook, a hidden sibling notebook outside the grant, and a trashed
// note. The root and grandchild notes share one updatedAt at midnight UTC and land on different pages with limit=1. The
// child note is the newest, so ID order differs from ascending and descending updatedAt order.
struct NestedLibrary {
    static inline const auto hidden = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
    static inline const auto child = u"cccccccccccccccccccccccccccccccc"_s;
    static inline const auto grandchild = u"dddddddddddddddddddddddddddddddd"_s;
    static inline const auto rootNote = u"11111111111111111111111111111111"_s;
    static inline const auto childNote = u"22222222222222222222222222222222"_s;
    static inline const auto grandchildNote = u"33333333333333333333333333333333"_s;
    static inline const auto trashedNote = u"44444444444444444444444444444444"_s;
    static inline const auto hiddenNote = u"55555555555555555555555555555555"_s;
    static constexpr qint64 sharedUpdated = 1700006400000;
    static constexpr qint64 childUpdated = 1700006410000;

    static bool seed(HttpsLibraryFixture &fixture)
    {
        const auto body = u"The orchard report"_s;
        return fixture.addNotebook(hidden, QString()) && fixture.addNotebook(child, folderId) && fixture.addNotebook(grandchild, child)
            && fixture.addNote(rootNote, folderId, body, 0, sharedUpdated) && fixture.addNote(childNote, child, body, 0, childUpdated)
            && fixture.addNote(grandchildNote, grandchild, body, 0, sharedUpdated) && fixture.addNote(trashedNote, child, body, sharedUpdated, sharedUpdated)
            && fixture.addNote(hiddenNote, hidden, body, 0, sharedUpdated);
    }
};

QString rfc3339(qint64 milliseconds)
{
    return QDateTime::fromMSecsSinceEpoch(milliseconds, QTimeZone::UTC).toString(Qt::ISODateWithMs);
}

QString errorCode(const HttpsResponse &response)
{
    return QString::number(response.status) + u' ' + response.body.value(u"code"_s).toString();
}

// Follows nextCursor from the first page and returns the item IDs in response order. A failed page or a page with
// more items than its limit ends the list with a marker, so the caller's comparison fails.
QStringList pagedIds(FixtureHttpsClient &client, const QString &path, const QString &query, QStringView itemMember = {})
{
    QStringList ids;
    QString cursor;
    for (int page = 0; page < 20; ++page) {
        QUrlQuery parameters(query);
        if (!cursor.isEmpty())
            parameters.addQueryItem(u"cursor"_s, cursor);
        const auto response = client.send("GET", path, parameters);
        const auto items = response.body.value(u"items"_s).toArray();
        const auto pageLimit = parameters.queryItemValue(u"limit"_s).toInt();
        if (response.status != 200 || (pageLimit > 0 && items.size() > pageLimit))
            return ids << u"failed page: "_s + errorCode(response);
        for (const auto &entry : items) {
            const auto row = entry.toObject();
            ids.append((itemMember.isEmpty() ? row : row.value(itemMember).toObject()).value(itemKey).toString());
        }
        cursor = response.body.value(u"nextCursor"_s).toString();
        if (cursor.isEmpty())
            return ids;
    }
    return ids << u"too many pages"_s;
}
}

class ApiCreateTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void syncReplayAndIsolation();
    void clipperReconcilesUnconfirmedWrites();
    void scopedAuthorization_data();
    void scopedAuthorization();
    void scopedHttpsRoutes_data();
    void scopedHttpsRoutes();
    void httpsAttachments_data();
    void httpsAttachments();
    void httpsTrashAndRestore_data();
    void httpsTrashAndRestore();
    void httpsNoteListing_data();
    void httpsNoteListing();
    void httpsNotebookFilter_data();
    void httpsNotebookFilter();
};

class ApiCreateWorker : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void syncReplayWorker();
    void clipperRecoveryWorker();
};

void ApiCreateTest::syncReplayAndIsolation()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const QDir firstLibrary(root.filePath(u"first"_s));
    const QDir secondLibrary(root.filePath(u"second"_s));
    QVERIFY(seed(firstLibrary));
    QVERIFY(seed(secondLibrary));

    FaristolClientCredentials clients(root.filePath(u"clients.json"_s));
    QString error;
    const auto first = clients.createClient(u"First fixture client"_s, error).value(itemKey).toString();
    const auto second = clients.createClient(u"Second fixture client"_s, error).value(itemKey).toString();
    QVERIFY(LibrarySource::validResourceId(first));
    QVERIFY(LibrarySource::validResourceId(second));
    QString savedId;
    {
        SyncFolderSource source;
        LibraryOperations library(source, fixture.path(), u"fixture"_s);
        source.open(firstLibrary.path(), true);
        QTRY_COMPARE(library.activeSource(), &source);
        std::optional<Result> created;
        library.createFromApi(
            library.mutationLibraryId(),
            first,
            "note",
            newNote(),
            [](const QString &) {
                return true;
            },
            [&created](Result result) {
                created = std::move(result);
            });
        QCOMPARE(runCreate(library, first, "note", newNote()).status, Status::OperationInProgress);
        QVERIFY(created);
        const auto note = *created;
        QCOMPARE(note.status, Status::Confirmed);
        savedId = id(note);
        QVERIFY(LibrarySource::validResourceId(savedId));
        const auto replay = runCreate(library, first, "note", newNote());
        QCOMPARE(replay.item, note.item);
        QCOMPARE(replay.location, note.location);
        QCOMPARE(replay.etag, note.etag);
        QCOMPARE(runCreate(library,
                           first,
                           "note",
                           newNote(),
                           [](const QString &item) {
                               return item.isEmpty();
                           })
                     .status,
                 Status::PermissionDenied);
        auto changed = newNote();
        changed.markdown += u" changed"_s;
        QCOMPARE(runCreate(library, first, "note", changed).status, Status::IdempotencyKeyReused);
        QCOMPARE(runCreate(library, first, "note", newNotebook()).status, Status::IdempotencyKeyReused);

        const auto notebook = runCreate(library, first, "notebook", newNotebook());
        QCOMPARE(notebook.status, Status::Confirmed);
        QCOMPARE(runCreate(library, first, "notebook", newNotebook()).item, notebook.item);
        QCOMPARE(library.notebooks()->count(), 2);

        auto upload = newUpload(note);
        std::optional<Result> attachedResult;
        library.createFromApi(
            library.mutationLibraryId(),
            first,
            "upload",
            upload,
            [](const QString &) {
                return true;
            },
            [&attachedResult](Result result) {
                attachedResult = std::move(result);
            });
        QString pendingId;
        QVERIFY(inspectJournal(root, [&pendingId](QSqlDatabase &database) {
            QSqlQuery query(database);
            if (!query.exec(u"SELECT item FROM creates WHERE outcome IS NULL AND expires IS NULL"_s) || !query.next())
                return false;
            pendingId = query.value(0).toString();
            return !query.next();
        }));
        QVERIFY(LibrarySource::validResourceId(pendingId));
        // Model a crash after the sync-folder blob was stored and before its item file was committed.
        QVERIFY(firstLibrary.mkdir(u".resource"_s));
        QVERIFY(writeFile(firstLibrary.filePath(u".resource/"_s + pendingId), upload.fileBytes));
        QTRY_VERIFY(attachedResult.has_value());
        const auto attached = *attachedResult;
        QCOMPARE(attached.status, Status::Confirmed);
        QCOMPARE(id(attached), pendingId);
        const auto attachedAgain = runCreate(library, first, "upload", upload);
        QCOMPARE(attachedAgain.item, attached.item);
        QCOMPARE(attachedAgain.noteEtag, attached.noteEtag);
        QCOMPARE(readFile(firstLibrary.filePath(u".resource/"_s + id(attached))), upload.fileBytes);
        QCOMPARE(readFile(firstLibrary.filePath(savedId + u".md"_s)).count(id(attached).toLatin1()), 1);
        auto alteredUpload = upload;
        alteredUpload.mediaType = u"application/octet-stream"_s;
        QCOMPARE(runCreate(library, first, "upload", alteredUpload).status, Status::IdempotencyKeyReused);
        alteredUpload = upload;
        alteredUpload.fileBytes += '!';
        QCOMPARE(runCreate(library, first, "upload", alteredUpload).status, Status::IdempotencyKeyReused);
        const auto otherClient = runCreate(library, second, "note", newNote());
        QCOMPARE(otherClient.status, Status::Confirmed);
        QVERIFY(id(otherClient) != savedId);
        QCOMPARE(firstLibrary.entryList({u"*.md"_s}, QDir::Files).size(), 5);
        QCOMPARE(QDir(firstLibrary.filePath(u".resource"_s)).entryList(QDir::Files).size(), 1);
    }
    {
        SyncFolderSource source;
        LibraryOperations library(source, fixture.path(), u"fixture-second"_s);
        source.open(secondLibrary.path(), true);
        QTRY_COMPARE(library.activeSource(), &source);
        const auto otherLibrary = runCreate(library, first, "note", newNote());
        QCOMPARE(otherLibrary.status, Status::Confirmed);
        QVERIFY(id(otherLibrary) != savedId);
        QCOMPARE(secondLibrary.entryList({u"*.md"_s}, QDir::Files).size(), 2);
    }

    const auto details =
        runWorker(u"syncReplayWorker"_s,
                  {{u"FARISTOL_CREATE_FIXTURE"_s, fixture.path()}, {u"FARISTOL_CREATE_CLIENT"_s, first}, {u"FARISTOL_CREATED_NOTE"_s, savedId}});
    QVERIFY2(details.isEmpty(), details.constData());
    QCOMPARE(firstLibrary.entryList({u"*.md"_s}, QDir::Files).size(), 5);
    QVERIFY(inspectJournal(root, [&savedId](QSqlDatabase &database) {
        QSqlQuery query(database);
        query.prepare(u"SELECT expires FROM creates WHERE item = ?"_s);
        query.addBindValue(savedId);
        if (!query.exec() || !query.next())
            return false;
        const auto remaining = query.value(0).toLongLong() - QDateTime::currentMSecsSinceEpoch();
        if (remaining < 86400000 - 60000 || remaining > 86400000)
            return false;
        query.finish();
        query.prepare(u"UPDATE creates SET expires = 1 WHERE item = ?"_s);
        query.addBindValue(savedId);
        return query.exec() && query.numRowsAffected() == 1;
    }));
    {
        SyncFolderSource source;
        LibraryOperations library(source, fixture.path(), u"fixture"_s);
        source.open(firstLibrary.path(), true);
        QTRY_COMPARE(library.activeSource(), &source);
        const auto afterExpiry = runCreate(library, first, "note", newNote());
        QCOMPARE(afterExpiry.status, Status::Confirmed);
        QVERIFY(id(afterExpiry) != savedId);
        QCOMPARE(firstLibrary.entryList({u"*.md"_s}, QDir::Files).size(), 6);
    }
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
    QVERIFY(fixture.remove());
}

void ApiCreateWorker::syncReplayWorker()
{
    const auto path = qEnvironmentVariable("FARISTOL_CREATE_FIXTURE");
    QVERIFY(!path.isEmpty());
    SyncFolderSource source;
    LibraryOperations library(source, path, u"fixture"_s);
    source.open(QDir(path).filePath(u"first"_s), true);
    QTRY_COMPARE(library.activeSource(), &source);
    const auto recovered = runCreate(library, qEnvironmentVariable("FARISTOL_CREATE_CLIENT"), "note", newNote());
    QCOMPARE(recovered.status, Status::Confirmed);
    QCOMPARE(id(recovered), qEnvironmentVariable("FARISTOL_CREATED_NOTE"));
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
}

void ApiCreateTest::clipperReconcilesUnconfirmedWrites()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    FaristolClientCredentials clients(QDir(fixture.path()).filePath(u"clients.json"_s));
    ClipperFixture clipper;
    QVERIFY(clipper.start(clients));
    QString error;
    const auto registration = clients.createClient(u"Clipper fixture client"_s, error);
    const auto registrationId = registration.value(itemKey).toString();
    QVERIFY(LibrarySource::validResourceId(registrationId));
    QNetworkAccessManager network;
    network.setProxy(QNetworkProxy::NoProxy);
    QNetworkRequest exchange(QUrl(u"http://127.0.0.1:%1/oauth/token"_s.arg(clipper.port())));
    exchange.setHeader(QNetworkRequest::ContentTypeHeader, u"application/x-www-form-urlencoded"_s);
    const QByteArray basic = registrationId.toLatin1() + ':' + registration.value(u"secret"_s).toByteArray();
    exchange.setRawHeader("Authorization", "Basic " + basic.toBase64());
    auto *tokenReply = network.post(exchange, "grant_type=client_credentials");
    QTRY_VERIFY(tokenReply->isFinished());
    QCOMPARE(tokenReply->error(), QNetworkReply::NoError);
    const auto token = QJsonDocument::fromJson(tokenReply->readAll()).object().value(u"access_token"_s).toString().toLatin1();
    QHttpHeaders bearer;
    bearer.append(QHttpHeaders::WellKnownHeader::Authorization, "Bearer " + token);
    const auto client = clients.authenticateBearer(bearer, {});
    QCOMPARE(client, registrationId);
    const auto authorized = [&clients, &bearer, &client](const QString &) {
        return clients.authenticateBearer(bearer, {}) == client;
    };
    Result note;
    Request upload;
    {
        Api source;
        LibraryOperations library(source, fixture.path(), u"clipper"_s, &source);
        source.connectLibrary(u"loopback-clipper-only"_s, clipper.port());
        QTRY_COMPARE(library.activeSource(), &source);
        clipper.missCreateConfirmation = true;
        QCOMPARE(runCreate(library, client, "notebook", newNotebook(), authorized).status, Status::WriteUnconfirmed);
        QCOMPARE(clipper.folders.size(), 2);
        clipper.missCreateConfirmation = true;
        QCOMPARE(runCreate(library, client, "note", newNote(), authorized).status, Status::WriteUnconfirmed);
        QCOMPARE(clipper.notes.size(), 1);
    }
    {
        Api source;
        LibraryOperations library(source, fixture.path(), u"clipper"_s, &source);
        source.connectLibrary(u"loopback-clipper-only"_s, clipper.port());
        QTRY_COMPARE(library.activeSource(), &source);
        const auto notebook = runCreate(library, client, "notebook", newNotebook(), authorized);
        QCOMPARE(notebook.status, Status::Confirmed);
        QVERIFY(clipper.folders.contains(id(notebook)));
        note = runCreate(library, client, "note", newNote(), authorized);
        QCOMPARE(note.status, Status::Confirmed);
        QVERIFY(clipper.notes.contains(id(note)));
        QCOMPARE(clipper.posts, 2);

        upload = newUpload(note);
        clipper.refuseLink = true;
        QCOMPARE(runCreate(library, client, "upload", upload, authorized).status, Status::WriteUnconfirmed);
        QCOMPARE(clipper.resources.size(), 1);
        QCOMPARE(clipper.notes.value(id(note)).value(bodyKey).toString(), newNote().markdown);
        clipper.missLinkConfirmation = true;
        QCOMPARE(runCreate(library, client, "upload", upload, authorized).status, Status::WriteUnconfirmed);
        QCOMPARE(clipper.links, 1);
    }
    const auto details = runWorker(u"clipperRecoveryWorker"_s,
                                   {{u"FARISTOL_CREATE_FIXTURE"_s, fixture.path()},
                                    {u"FARISTOL_CREATE_CLIENT"_s, client},
                                    {u"FARISTOL_CLIPPER_PORT"_s, clipper.port()},
                                    {u"FARISTOL_CREATED_NOTE"_s, id(note)},
                                    {u"FARISTOL_NOTE_REVISION"_s, QString::fromLatin1(note.etag)}});
    QVERIFY2(details.isEmpty(), details.constData());
    {
        Api source;
        LibraryOperations library(source, fixture.path(), u"clipper"_s, &source);
        source.connectLibrary(u"loopback-clipper-only"_s, clipper.port());
        QTRY_COMPARE(library.activeSource(), &source);
        const auto recovered = runCreate(library, client, "upload", upload, authorized);
        QCOMPARE(recovered.status, Status::Confirmed);
        QCOMPARE(clipper.blobs.value(id(recovered)), upload.fileBytes);
        QCOMPARE(clipper.notes.value(id(note)).value(bodyKey).toString().count(id(recovered)), 1);
        QCOMPARE(clipper.posts, 3);
        QCOMPARE(clipper.links, 1);
        const auto replay = runCreate(library, client, "upload", upload, authorized);
        QCOMPARE(replay.item, recovered.item);
        QCOMPARE(replay.location, recovered.location);
        QCOMPARE(replay.noteEtag, recovered.noteEtag);
    }
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
    QVERIFY(fixture.remove());
}

void ApiCreateTest::scopedAuthorization_data()
{
    addLibraryBackendRows();
}

void ApiCreateTest::scopedAuthorization()
{
    QFETCH(bool, remote);
    const auto outside = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
    const auto child = u"cccccccccccccccccccccccccccccccc"_s;
    const auto blocked = u"dddddddddddddddddddddddddddddddd"_s;
    const auto blockedChild = u"eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"_s;
    const auto resourceId = u"11111111111111111111111111111111"_s;
    const auto unrelated = u"22222222222222222222222222222222"_s;
    const auto hidden = u"33333333333333333333333333333333"_s;
    const auto visible = u"44444444444444444444444444444444"_s;
    const auto inlineImage = u"66666666666666666666666666666666"_s;
    const auto htmlImage = u"77777777777777777777777777777777"_s;
    const QString originalBody =
        u"Visible search text ![image](:/%1). See <img src=\":/%2\" width=\"200\"> here.\n\n"
        "<img src=\":/%3\" />\n\n"
        "`<img src=\":/%4\">` and :/%4\n\n"
        "```html\n<img src=\":/%4\">\n```"_s.arg(resourceId, inlineImage, htmlImage, unrelated);
    const QString hiddenBody = u"Hidden search text <img src=\":/%1\">."_s.arg(unrelated);

    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const QDir first(root.filePath(u"first"_s));
    const QDir second(root.filePath(u"second"_s));
    QVERIFY(seed(first));
    QVERIFY(seed(second));
    const auto folderFile = [&first](const QString &id, const QString &parent, const QString &share = {}) {
        return writeFile(first.filePath(id + u".md"_s),
                         (u"Fixture notebook\n\nid: "_s + id + u"\nparent_id: "_s + parent + u"\nshare_id: "_s + share + u"\ntype_: 2"_s).toUtf8());
    };
    const auto noteFile = [&first](const QString &id, const QString &parent, const QString &body) {
        return writeFile(first.filePath(id + u".md"_s),
                         (u"Fixture note\n\n"_s + body + u"\n\nid: "_s + id + u"\nparent_id: "_s + parent
                          + u"\ncreated_time: 2023-11-14T22:13:20.000Z\nupdated_time: 2023-11-14T22:13:20.000Z\nmarkup_language: 1\ntype_: 1"_s)
                             .toUtf8());
    };
    QVERIFY(folderFile(outside, {}));
    QVERIFY(folderFile(folderId, outside));
    QVERIFY(folderFile(child, folderId));
    QVERIFY(folderFile(blocked, folderId));
    QVERIFY(folderFile(blockedChild, blocked, u"shared-fixture"_s));
    QVERIFY(noteFile(visible, child, originalBody));
    QVERIFY(noteFile(hidden, outside, hiddenBody));

    {
        SyncFolderSource sync;
        Api api;
        auto &source = remote ? static_cast<LibrarySource &>(api) : static_cast<LibrarySource &>(sync);
        LibraryOperations library(source, fixture.path(), u"scope"_s, remote ? &api : nullptr);
        FaristolHttpsListener listener;
        FaristolServer server(library, listener, {}, {root.filePath(u"clients.json"_s), {}, {}});
        auto &clients = server.clientCredentials();
        ClipperFixture clipper;
        QVERIFY(clipper.start(clients));
        const auto folder = [](const QString &id, const QString &parent, const QString &share = {}) -> QJsonObject {
            return {{itemKey, id}, {parentKey, parent}, {titleKey, u"Fixture notebook"_s}, {u"share_id"_s, share}};
        };
        clipper.folders.insert(outside, folder(outside, {}));
        clipper.folders.insert(folderId, folder(folderId, outside));
        clipper.folders.insert(child, folder(child, folderId));
        clipper.folders.insert(blocked, folder(blocked, folderId));
        clipper.folders.insert(blockedChild, folder(blockedChild, blocked, u"shared-fixture"_s));
        for (const auto &entry : {std::tuple{visible, child, originalBody}, std::tuple{hidden, outside, hiddenBody}}) {
            const auto &[id, parent, body] = entry;
            clipper.notes.insert(id,
                                 {{itemKey, id},
                                  {parentKey, parent},
                                  {titleKey, u"Fixture note"_s},
                                  {bodyKey, body},
                                  {u"updated_time"_s, 1700000000000LL},
                                  {u"markup_language"_s, 1},
                                  {u"encryption_applied"_s, 0},
                                  {u"is_locked"_s, 0},
                                  {u"deleted_time"_s, 0},
                                  {u"share_id"_s, QString()}});
        }
        if (remote)
            api.connectLibrary(u"loopback-scope-fixture"_s, clipper.port());
        else
            sync.open(first.path(), true);
        QTRY_VERIFY(library.apiMetadataReady());
        const auto identity = source.mutationIdentity();

        QNetworkAccessManager network;
        network.setProxy(QNetworkProxy::NoProxy);
        const auto token = [&network, &clipper](const QVariantMap &registration, const QByteArray &scope = {}) {
            QNetworkRequest exchange(QUrl(u"http://127.0.0.1:%1/oauth/token"_s.arg(clipper.port())));
            exchange.setHeader(QNetworkRequest::ContentTypeHeader, u"application/x-www-form-urlencoded"_s);
            const QByteArray basic = registration.value(itemKey).toByteArray() + ':' + registration.value(u"secret"_s).toByteArray();
            exchange.setRawHeader("Authorization", "Basic " + basic.toBase64());
            QHttpHeaders headers;
            auto *reply = network.post(exchange, "grant_type=client_credentials" + scope);
            if (QTest::qWaitFor([reply] {
                    return reply->isFinished();
                })
                && reply->error() == QNetworkReply::NoError) {
                const auto token = QJsonDocument::fromJson(reply->readAll()).object().value(u"access_token"_s).toString().toLatin1();
                headers.append(QHttpHeaders::WellKnownHeader::Authorization, "Bearer " + token);
            }
            return headers;
        };
        QString error;
        const auto reader = server.createScopedClient(u"Reader"_s, folderId, error);
        QVERIFY2(!reader.isEmpty(), qPrintable(error));
        const auto readHeaders = token(reader);
        const auto read = server.requestAccess(readHeaders);
        QVERIFY(read.status() == Status::Confirmed);
        QCOMPARE(read.notebooks().size(), 4);
        QCOMPARE(read.noteSummaries().size(), 1);
        QVERIFY(read.noteSummary(hidden).isEmpty());
        QVERIFY(read.noteSummary(u"55555555555555555555555555555555"_s).isEmpty());
        QCOMPARE(server.requestAccess({}).status(), Status::AuthenticationRequired);

        const auto readItem = [](const FaristolApiAccess &access, const QString &id, bool notebook = false) {
            auto result = std::make_shared<std::optional<LibrarySource::WriteResult>>();
            const auto done = [result](auto reply) {
                *result = std::move(reply);
            };
            if (notebook)
                access.readNotebook(id, done);
            else
                access.readNote(id, done);
            if (!QTest::qWaitFor([result] {
                    return result->has_value();
                }))
                QTest::qFail("A scoped read did not complete", __FILE__, __LINE__);
            return result->value_or(LibrarySource::WriteResult{Status::BackendUnavailable, {}, {}});
        };
        const auto projected = readItem(read, folderId, true);
        QCOMPARE(projected.status, Status::Confirmed);
        QCOMPARE(projected.note.value(parentKey).toString(), QString());
        QCOMPARE(readItem(read, outside, true).status, Status::ItemNotFound);
        // Build an excerpt only after the actual backend note passes the scope guard.
        const auto found = readItem(read, visible);
        QCOMPARE(found.status, Status::Confirmed);
        QVERIFY(found.note.value(bodyKey).toString().contains(u"Visible search text"));
        QCOMPARE(readItem(read, hidden).status, Status::ItemNotFound);

        const auto run = [](const FaristolApiAccess &access, const QByteArray &key, Request request) {
            auto result = std::make_shared<std::optional<Result>>();
            access.create(key, std::move(request), [result](Result reply) {
                *result = std::move(reply);
            });
            if (!QTest::qWaitFor([result] {
                    return result->has_value();
                }))
                QTest::qFail("A scoped operation did not complete", __FILE__, __LINE__);
            return result->value_or(Result{0, Status::BackendUnavailable, {}, {}, {}, {}, {}});
        };
        auto noteRequest = newNote();
        noteRequest.target = child;
        QCOMPARE(run(read, "reader-create", noteRequest).status, Status::PermissionDenied);
        const auto manageNotebook = [](const FaristolApiAccess &access, const QString &id, std::optional<QString> destination = std::nullopt) {
            auto result = std::make_shared<std::optional<Status>>();
            access.manageNotebook(id, std::move(destination), [result](Status status) {
                *result = status;
            });
            if (!QTest::qWaitFor([result] {
                    return result->has_value();
                }))
                QTest::qFail("Notebook authorization did not complete", __FILE__, __LINE__);
            return result->value_or(Status::BackendUnavailable);
        };
        QCOMPARE(manageNotebook(read, child), Status::PermissionDenied);

        int loads = 0;
        const auto fetch = [&loads, &source](LibrarySource &selected, const QString &id, FaristolApiAccess::ReadDone done) {
            QCOMPARE(&selected, &source);
            ++loads;
            done({Status::Confirmed, {{itemKey, id}, {u"data"_s, QByteArray("resource bytes")}}, {}});
        };
        const auto attachment = [&read, &fetch](const QString &noteId, const QString &id) {
            auto result = std::make_shared<std::optional<LibrarySource::WriteResult>>();
            read.readAttachment(noteId, id, fetch, [result](auto reply) {
                *result = std::move(reply);
            });
            if (!QTest::qWaitFor([result] {
                    return result->has_value();
                }))
                QTest::qFail("A scoped operation did not complete", __FILE__, __LINE__);
            return result->value_or(LibrarySource::WriteResult{Status::BackendUnavailable, {}, {}});
        };
        QCOMPARE(attachment(visible, resourceId).status, Status::Confirmed);
        QCOMPARE(attachment(visible, inlineImage).status, Status::Confirmed);
        QCOMPARE(attachment(visible, htmlImage).status, Status::Confirmed);
        QCOMPARE(attachment(visible, unrelated).status, Status::ItemNotFound);
        QCOMPARE(attachment(hidden, unrelated).status, Status::ItemNotFound);
        QCOMPARE(loads, 3);

        const auto noteClient = clients.createClient(u"Note writer"_s, {identity, folderId, true, false}, error);
        QVERIFY2(!noteClient.isEmpty(), qPrintable(error));
        const auto writeHeaders = token(noteClient);
        const auto write = server.requestAccess(writeHeaders);
        const auto narrowedToken = server.requestAccess(token(noteClient, "&scope=library%3Aread"));
        QCOMPARE(run(narrowedToken, "narrow-token", noteRequest).status, Status::PermissionDenied);
        // The source can change before its desktop notebook model refreshes.
        if (remote)
            clipper.folders[child].insert(parentKey, outside);
        else
            QVERIFY(folderFile(child, outside));
        QCOMPARE(readItem(read, visible).status, Status::ItemNotFound);
        QCOMPARE(run(write, "owned-note", noteRequest).status, Status::ItemNotFound);
        if (remote)
            clipper.folders[child].insert(parentKey, folderId);
        else
            QVERIFY(folderFile(child, folderId));

        const auto created = run(write, "owned-note", noteRequest);
        QCOMPARE(created.status, Status::Confirmed);
        QCOMPARE(run(write, "owned-note", noteRequest).item, created.item);
        auto notebookRequest = newNotebook();
        notebookRequest.target = child;
        QCOMPARE(run(write, "denied-notebook", notebookRequest).status, Status::PermissionDenied);

        const auto notebookClient = clients.createClient(u"Notebook manager"_s, {identity, folderId, false, true}, error);
        QVERIFY2(!notebookClient.isEmpty(), qPrintable(error));
        const auto manage = server.requestAccess(token(notebookClient));
        QCOMPARE(run(manage, "denied-note", noteRequest).status, Status::PermissionDenied);
        QCOMPARE(run(manage, "placed-notebook", notebookRequest).status, Status::Confirmed);
        QCOMPARE(run(manage, "root-notebook", newNotebook()).status, Status::PermissionDenied);
        QCOMPARE(manageNotebook(manage, child, outside), Status::ItemNotFound);
        QCOMPARE(manageNotebook(manage, outside, child), Status::ItemNotFound);
        QCOMPARE(manageNotebook(manage, child, folderId), Status::Confirmed);
        QCOMPARE(manageNotebook(manage, blocked, child), Status::PermissionDenied);

        const auto move = [&write, &created](const QString &parent) {
            auto result = std::make_shared<std::optional<LibraryOperations::ApiWriteResult>>();
            write.updateNote(id(created), created.etag, {{parentKey, parent}}, [result](auto reply) {
                *result = std::move(reply);
            });
            if (!QTest::qWaitFor([result] {
                    return result->has_value();
                }))
                QTest::qFail("A scoped operation did not complete", __FILE__, __LINE__);
            return result->value_or(LibraryOperations::ApiWriteResult{0, Status::BackendUnavailable, {}, {}, {}});
        };
        QCOMPARE(move(outside).status, Status::ItemNotFound);
        QCOMPARE(move(folderId).status, Status::Confirmed);
        QVERIFY(clients.setGrant(noteClient.value(itemKey).toString(), FaristolClientCredentials::Grant{identity, child, true, false}, error));
        QCOMPARE(run(write, "owned-note", noteRequest).status, Status::PermissionDenied);
        QVERIFY(readItem(write, id(created)).note.isEmpty());

        FaristolApiAccess::ReadDone completeResource;
        std::optional<LibrarySource::WriteResult> late;
        read.readAttachment(
            visible,
            resourceId,
            [&completeResource](LibrarySource &, const QString &, FaristolApiAccess::ReadDone done) {
                completeResource = std::move(done);
            },
            [&late](auto result) {
                late = std::move(result);
            });
        QTRY_VERIFY(completeResource);
        if (remote)
            api.connectLibrary(u"different-loopback-profile"_s, clipper.port());
        else {
            sync.open(second.path(), true);
            QVERIFY(!library.apiMetadataReady());
        }
        QTRY_VERIFY(library.apiMetadataReady() && source.mutationIdentity() != identity);
        completeResource({Status::Confirmed, {{itemKey, resourceId}}, {}});
        QTRY_VERIFY(late.has_value());
        QCOMPARE(late->status, Status::LibraryChanged);
        QVERIFY(late->note.isEmpty());
        const auto switched = server.requestAccess(readHeaders);
        QCOMPARE(switched.status(), Status::ItemNotFound);
        QVERIFY(switched.notebooks().isEmpty());
        QCOMPARE(readItem(switched, visible).status, Status::ItemNotFound);
    }
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
    QVERIFY(fixture.remove());
}

void ApiCreateWorker::clipperRecoveryWorker()
{
    const auto path = qEnvironmentVariable("FARISTOL_CREATE_FIXTURE");
    const auto port = qEnvironmentVariableIntValue("FARISTOL_CLIPPER_PORT");
    QVERIFY(!path.isEmpty() && port > 0);
    Api source;
    LibraryOperations library(source, path, u"clipper"_s, &source);
    source.connectLibrary(u"loopback-clipper-only"_s, port);
    QTRY_COMPARE(library.activeSource(), &source);
    Result original{};
    original.item.insert(itemKey, qEnvironmentVariable("FARISTOL_CREATED_NOTE"));
    original.etag = qgetenv("FARISTOL_NOTE_REVISION");
    const auto recovered = runCreate(library, qEnvironmentVariable("FARISTOL_CREATE_CLIENT"), "upload", newUpload(original));
    QCOMPARE(recovered.status, Status::Confirmed);
    QVERIFY(LibrarySource::validResourceId(id(recovered)));
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
}

void ApiCreateTest::scopedHttpsRoutes_data()
{
    addLibraryBackendRows();
}

void ApiCreateTest::scopedHttpsRoutes()
{
    QFETCH(bool, remote);
    const auto outside = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
    const auto child = u"cccccccccccccccccccccccccccccccc"_s;
    const auto firstNote = u"11111111111111111111111111111111"_s;
    const auto secondNote = u"22222222222222222222222222222222"_s;
    const auto hiddenNote = u"33333333333333333333333333333333"_s;
    const auto matchBody = u"The orchard report"_s;
    const auto notebookPath = u"/v1/notebooks"_s;
    const auto notePath = u"/v1/notes"_s;
    const auto searchPath = u"/v1/search"_s;
    const QString inFolder = notebookPath + u'/' + folderId;
    const auto parentId = u"parentId"_s;
    const auto notebookId = u"notebookId"_s;

    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const QDir files(root.filePath(u"library"_s));
    SyncFolderSource sync;
    Api api;
    auto &source = remote ? static_cast<LibrarySource &>(api) : static_cast<LibrarySource &>(sync);
    LibraryOperations library(source, fixture.path(), u"https-routes"_s, remote ? &api : nullptr);
    ClipperFixture clipper;
    FaristolHttpsListener listener;
    FaristolServer server(library, listener, {}, {root.filePath(u"clients.json"_s), root.filePath(u"api/cert.pem"_s), root.filePath(u"api/key.pem"_s)});
    auto &clients = server.clientCredentials();
    if (remote)
        QVERIFY(clipper.start(clients));
    else
        QVERIFY(seed(files));

    for (const auto &[id, parent, title] : {std::tuple{outside, QString(), u"Private notebook"_s}, std::tuple{child, folderId, u"Independent notebook"_s}}) {
        if (remote)
            clipper.seedItem(u"folders"_s, id, {{parentKey, parent}, {titleKey, title}});
        else
            QVERIFY(writeFile(files.filePath(id + u".md"_s), u"%1\n\nid: %2\nparent_id: %3\ntype_: 2"_s.arg(title, id, parent).toUtf8()));
    }
    for (const auto &[id, parent, title] : {std::tuple{firstNote, folderId, u"First report"_s},
                                            std::tuple{secondNote, child, u"Second report"_s},
                                            std::tuple{hiddenNote, outside, u"Private report"_s}}) {
        if (remote) {
            clipper.seedItem(u"notes"_s, id, {{parentKey, parent}, {titleKey, title}, {bodyKey, matchBody}});
        } else {
            QVERIFY(writeFile(
                files.filePath(id + u".md"_s),
                u"%1\n\n%2\n\nid: %3\nparent_id: %4\nupdated_time: 2023-11-14T22:13:20.000Z\nmarkup_language: 1\ntype_: 1"_s.arg(title, matchBody, id, parent)
                    .toUtf8()));
        }
    }
    if (remote)
        api.connectLibrary(u"loopback-https-fixture"_s, clipper.port());
    else
        sync.open(files.path(), true);
    QTRY_VERIFY(library.apiMetadataReady());

    QString error;
    const auto registration = clients.createClient(u"HTTPS fixture"_s, {source.mutationIdentity(), folderId, true, true}, error);
    QVERIFY2(!registration.isEmpty(), qPrintable(error));
    error = server.start();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    FixtureHttpsClient client(listener.connectionSettings());
    const QByteArray basic = registration.value(itemKey).toByteArray() + ':' + registration.value(u"secret"_s).toByteArray();
    client.authorization = "Basic " + basic.toBase64();
    const auto token = client.send("POST", u"/oauth/token"_s, {}, "grant_type=client_credentials");
    QCOMPARE(token.status, 200);
    const auto accessToken = token.body.value(u"access_token"_s).toString().toLatin1();
    QVERIFY(!accessToken.isEmpty());
    client.authorization = "Bearer " + accessToken;

    const auto get = [&client](const QString &path, const QUrlQuery &query = {}) {
        return client.send("GET", path, query);
    };
    const auto write = [&client](const QByteArray &method, const QString &path, const QByteArray &key, const QJsonObject &body, const QByteArray &rev = {}) {
        return client.send(method, path, {}, QJsonDocument(body).toJson(QJsonDocument::Compact), key, rev);
    };

    const auto roots = get(notebookPath);
    QCOMPARE(roots.status, 200);
    QCOMPARE(pageIds(roots), QSet<QString>{folderId});
    const auto contents = get(inFolder + u"/contents"_s);
    QCOMPARE(contents.status, 200);
    QCOMPARE(pageIds(contents), (QSet<QString>{child, firstNote}));
    const auto read = get(notePath + u'/' + firstNote);
    QCOMPARE(read.status, 200);
    QCOMPARE(read.body.value(bodyKey).toString(), matchBody);
    QCOMPARE(get(notePath + u'/' + hiddenNote).status, 404);
    const auto readChild = get(notebookPath + u'/' + child);
    QCOMPARE(readChild.status, 200);
    QCOMPARE(readChild.body.value(parentId).toString(), folderId);
    QVERIFY(!readChild.etag.isEmpty());

    QUrlQuery orchard(u"q=orchard&field=noteBody&limit=1"_s);
    const auto firstPage = get(searchPath, orchard);
    QCOMPARE(firstPage.status, 200);
    QCOMPARE(firstPage.body.value(u"items"_s).toArray().size(), 1);
    const auto cursor = firstPage.body.value(u"nextCursor"_s).toString();
    QVERIFY(!cursor.isEmpty());
    const auto otherQuery = get(searchPath, QUrlQuery(u"q=independent&field=notebookTitle"_s));
    QCOMPARE(otherQuery.status, 200);
    QCOMPARE(pageIds(otherQuery, u"item"), QSet<QString>{child});
    orchard.addQueryItem(u"cursor"_s, cursor);
    const auto secondPage = get(searchPath, orchard);
    QCOMPARE(secondPage.status, 200);
    QCOMPARE(secondPage.body.value(u"items"_s).toArray().size(), 1);
    QCOMPARE(pageIds(firstPage, u"item") + pageIds(secondPage, u"item"), (QSet<QString>{firstNote, secondNote}));
    QVERIFY(secondPage.body.value(u"nextCursor"_s).isNull());

    const auto createdNotebook = write("POST", notebookPath, "create-notebook", {{titleKey, u"Draft notebook"_s}, {parentId, child}});
    QCOMPARE(createdNotebook.status, 201);
    const auto newNotebookId = createdNotebook.body.value(itemKey).toString();
    QVERIFY(LibrarySource::validResourceId(newNotebookId));
    QVERIFY(!createdNotebook.etag.isEmpty());
    const QString newNotebookPath = notebookPath + u'/' + newNotebookId;
    QCOMPARE(write("PATCH", notebookPath + u'/' + child, "cycle", {{parentId, newNotebookId}}, readChild.etag).status, 422);
    QCOMPARE(write("PATCH", newNotebookPath, "outside-notebook", {{parentId, outside}}, createdNotebook.etag).status, 404);

    const auto notebookTitle = u"Published notebook"_s;
    const QJsonObject notebookChange{{titleKey, notebookTitle}, {parentId, folderId}};
    const auto movedNotebook = write("PATCH", newNotebookPath, "move-notebook", notebookChange, createdNotebook.etag);
    QCOMPARE(movedNotebook.status, 200);
    QCOMPARE(movedNotebook.body.value(parentId).toString(), folderId);
    QCOMPARE(movedNotebook.body.value(titleKey).toString(), notebookTitle);
    QCOMPARE(write("PATCH", newNotebookPath, "stale-notebook", {{titleKey, u"Stale notebook"_s}}, createdNotebook.etag).status, 412);
    const auto replayNotebook = write("PATCH", newNotebookPath, "move-notebook", notebookChange, createdNotebook.etag);
    QCOMPARE(replayNotebook.status, 200);
    QCOMPARE(replayNotebook.etag, movedNotebook.etag);
    QCOMPARE(replayNotebook.body, movedNotebook.body);
    QCOMPARE(library.notebooks()->get(newNotebookId).toMap().value(parentKey).toString(), folderId);

    const QJsonObject noteDraft{{titleKey, u"Draft note"_s}, {notebookId, folderId}, {bodyKey, u"Draft body"_s}};
    if (remote) {
        clipper.missCreateConfirmation = true;
        QCOMPARE(write("POST", notePath, "create-note", noteDraft).status, 503);
    }
    const auto createdNote = write("POST", notePath, "create-note", noteDraft);
    QCOMPARE(createdNote.status, 201);
    const auto newNoteId = createdNote.body.value(itemKey).toString();
    QVERIFY(LibrarySource::validResourceId(newNoteId));
    QVERIFY(!createdNote.etag.isEmpty());
    const auto replayNote = write("POST", notePath, "create-note", noteDraft);
    QCOMPARE(replayNote.status, 201);
    QCOMPARE(replayNote.body.value(itemKey).toString(), newNoteId);
    const QString newNotePath = notePath + u'/' + newNoteId;
    QCOMPARE(write("PATCH", newNotePath, "outside-note", {{notebookId, outside}}, createdNote.etag).status, 404);

    const auto newBody = u"Published marmalade report"_s;
    const auto editedNote = write("PATCH", newNotePath, "edit-and-move-note", {{notebookId, newNotebookId}, {bodyKey, newBody}}, createdNote.etag);
    QCOMPARE(editedNote.status, 200);
    QCOMPARE(write("PATCH", newNotePath, "stale-note", {{titleKey, u"Stale note"_s}}, createdNote.etag).status, 412);
    const auto confirmedNote = get(newNotePath);
    QCOMPARE(confirmedNote.status, 200);
    QCOMPARE(confirmedNote.etag, editedNote.etag);
    QCOMPARE(confirmedNote.body.value(bodyKey).toString(), newBody);
    QCOMPARE(confirmedNote.body.value(notebookId).toString(), newNotebookId);
    QCOMPARE(library.notes()->get(newNoteId).toMap().value(parentKey).toString(), newNotebookId);
    const auto updatedSearch = get(searchPath, QUrlQuery(u"q=marmalade&field=noteBody"_s));
    QCOMPARE(updatedSearch.status, 200);
    QCOMPARE(pageIds(updatedSearch, u"item"), QSet<QString>{newNoteId});
}

void ApiCreateTest::httpsAttachments_data()
{
    addLibraryBackendRows();
}

void ApiCreateTest::httpsAttachments()
{
    QFETCH(bool, remote);
    HttpsLibraryFixture fixture(remote);
    QVERIFY(fixture.prepare());
    const auto first = u"11111111111111111111111111111111"_s;
    const auto peer = u"22222222222222222222222222222222"_s;
    const auto oversized = u"33333333333333333333333333333333"_s;
    const QString firstPath = u"/v1/notes/"_s + first;
    const QString peerPath = u"/v1/notes/"_s + peer;
    const QString collection = firstPath + u"/attachments"_s;
    const auto attachment = u"/attachments/"_s;
    const auto original = u"# Field notes\n\nKeep this paragraph."_s;
    const QString imageLink = u"![Large image](:/"_s + oversized + u')';
    QVERIFY(fixture.addNote(first, folderId, original));
    QVERIFY(fixture.addNote(peer, folderId, imageLink));

    constexpr qint64 tooLarge = 33554433;
    if (remote) {
        fixture.clipper.seedItem(u"resources"_s, oversized, {{titleKey, u"large.png"_s}, {u"mime"_s, u"image/png"_s}, {u"size"_s, tooLarge}});
    } else {
        QVERIFY(fixture.files.mkdir(u".resource"_s));
        QVERIFY(writeFile(fixture.files.filePath(oversized + u".md"_s),
                          u"large.png\n\nid: %1\nmime: image/png\nfile_extension: png\ntype_: 4"_s.arg(oversized).toUtf8()));
        QFile sparse(fixture.files.filePath(u".resource/"_s + oversized));
        QVERIFY(sparse.open(QIODevice::WriteOnly));
        QVERIFY(sparse.resize(tooLarge));
    }

    fixture.open();
    QTRY_VERIFY(fixture.library.apiMetadataReady());
    QString error;
    const auto writer = fixture.registerWriter(error);
    QVERIFY2(!writer.isEmpty(), qPrintable(error));
    error = fixture.server.start();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    FixtureHttpsClient client(fixture.listener.connectionSettings());
    QCOMPARE(signIn(client, writer), 200);

    const auto before = client.send("GET", firstPath);
    QCOMPARE(before.status, 200);
    QCOMPARE(before.body.value(bodyKey).toString(), original);
    const auto tooBig = client.send("GET", peerPath + attachment + oversized);
    QCOMPARE(tooBig.status, 413);
    QCOMPARE(tooBig.body.value(u"code"_s).toString(), u"attachment_too_large"_s);
    if (remote)
        QCOMPARE(fixture.clipper.blobReads, 0);

    const QByteArray bytes("Faristol\nfixture\0bytes\r\n", 24);
    const auto upload = [&](const QByteArray &key, const QByteArray &boundary, const QByteArray &content) {
        const QByteArray multipart = "--" + boundary + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"example.txt\""
            "\r\nContent-Type: text/plain\r\n\r\n" + content + "\r\n--" + boundary + "--\r\n";
        return client.send("POST", collection, {}, multipart, key, before.etag, "multipart/form-data; boundary=" + boundary);
    };
    const auto rejected = upload("oversize-upload", "faristol-oversize", QByteArray(tooLarge, 'f'));
    QCOMPARE(rejected.status, 413);
    QCOMPARE(rejected.body.value(u"code"_s).toString(), u"attachment_too_large"_s);
    QCOMPARE(rejected.connection, "close");
    QCOMPARE(client.send("GET", firstPath).etag, before.etag);
    const auto uploaded = upload("upload", "faristol-fixture", bytes);
    QCOMPARE(uploaded.status, 201);
    const auto resourceId = uploaded.body.value(itemKey).toString();
    QVERIFY(LibrarySource::validResourceId(resourceId));
    QCOMPARE(uploaded.body.value(u"sizeBytes"_s).toInteger(), bytes.size());
    QVERIFY(!uploaded.noteEtag.isEmpty());
    const auto replay = upload("upload", "faristol-fixture-retry", bytes);
    QCOMPARE(replay.status, 201);
    QCOMPARE(replay.body, uploaded.body);
    QCOMPARE(replay.noteEtag, uploaded.noteEtag);
    if (remote)
        QCOMPARE(fixture.clipper.posts, 1);
    else
        QCOMPARE(QDir(fixture.files.filePath(u".resource"_s)).entryList(QDir::Files).size(), 2);

    const QString link = u"[example.txt](:/"_s + resourceId + u')';
    const auto linked = client.send("GET", firstPath);
    QCOMPARE(linked.status, 200);
    QCOMPARE(linked.etag, uploaded.noteEtag);
    QCOMPARE(linked.body.value(bodyKey).toString(), original + u"\n\n" + link);
    const auto listed = client.send("GET", collection);
    QCOMPARE(listed.status, 200);
    QCOMPARE(pageIds(listed), QSet<QString>{resourceId});
    const QString resourcePath = collection + u'/' + resourceId;
    const auto downloaded = client.send("GET", resourcePath);
    QCOMPARE(downloaded.status, 200);
    QCOMPARE(downloaded.bytes, bytes);

    const auto peerRevision = client.send("GET", peerPath);
    QCOMPARE(peerRevision.status, 200);
    const QString peerBody = imageLink + u"\n\n" + link;
    const auto saved = client.send("PATCH", peerPath, {}, QJsonDocument(QJsonObject{{bodyKey, peerBody}}).toJson(), "link-peer", peerRevision.etag);
    QCOMPARE(saved.status, 200);
    const auto unlinked = client.send("DELETE", resourcePath, {}, {}, "unlink", uploaded.noteEtag);
    QCOMPARE(unlinked.status, 200);
    QCOMPARE(unlinked.body.value(bodyKey).toString(), original + u"\n\nexample.txt");
    QCOMPARE(client.send("GET", resourcePath).status, 404);
    const auto preserved = client.send("GET", peerPath + attachment + resourceId);
    QCOMPARE(preserved.status, 200);
    QCOMPARE(preserved.bytes, bytes);
}

void ApiCreateTest::httpsTrashAndRestore_data()
{
    addLibraryBackendRows();
}

void ApiCreateTest::httpsTrashAndRestore()
{
    QFETCH(bool, remote);
    HttpsLibraryFixture fixture(remote);
    QVERIFY(fixture.prepare());
    const auto parent = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
    const auto child = u"cccccccccccccccccccccccccccccccc"_s;
    const auto note = u"11111111111111111111111111111111"_s;
    const auto oldNote = u"22222222222222222222222222222222"_s;
    const QString notePath = u"/v1/notes/"_s + note;
    const QString oldNotePath = u"/v1/notes/"_s + oldNote;
    const QString parentPath = u"/v1/notebooks/"_s + parent;
    const QString childPath = u"/v1/notebooks/"_s + child;
    const auto body = u"# Field notes\n\nThe original text."_s;
    constexpr qint64 priorStamp = 1700000030000;
    QVERIFY(fixture.addNotebook(parent, folderId));
    QVERIFY(fixture.addNotebook(child, parent, remote ? priorStamp : 0));
    QVERIFY(fixture.addNote(note, parent, body));
    QVERIFY(fixture.addNote(oldNote, child, u"Already in trash."_s, priorStamp));
    fixture.open();
    QTRY_VERIFY(fixture.library.apiMetadataReady());
    QString error;
    const auto writer = fixture.registerWriter(error);
    QVERIFY2(!writer.isEmpty(), qPrintable(error));
    error = fixture.server.start();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    FixtureHttpsClient client(fixture.listener.connectionSettings());
    QCOMPARE(signIn(client, writer), 200);

    const auto change = [&](const QString &path, const QByteArray &key, const QByteArray &tag) {
        return client.send("POST", path, {}, {}, key, tag);
    };
    const auto trashTag = [&](const QString &id) {
        const auto entries = client.send("GET", u"/v1/trash"_s);
        for (const auto &entry : entries.body.value(u"items"_s).toArray()) {
            const auto row = entry.toObject();
            if (row.value(itemKey).toString() == id)
                return row.value(u"etag"_s).toString().toLatin1();
        }
        return QByteArray();
    };
    const auto live = client.send("GET", notePath);
    QCOMPARE(live.status, 200);
    const auto trashed = change(notePath + u"/trash"_s, "note-trash", live.etag);
    QCOMPARE(trashed.status, 200);
    QCOMPARE(trashed.body.value(u"changedCount"_s).toInt(), 1);
    QCOMPARE(client.send("GET", notePath).status, 404);
    QCOMPARE(trashTag(note), trashed.etag);
    const auto restored = change(notePath + u"/restore"_s, "note-restore", trashed.etag);
    QCOMPARE(restored.status, 200);
    const auto restoredNote = client.send("GET", notePath);
    QCOMPARE(restoredNote.status, 200);
    QCOMPARE(restoredNote.etag, restored.etag);
    QCOMPARE(restoredNote.body.value(bodyKey).toString(), body);
    QCOMPARE(restoredNote.body.value(u"notebookId"_s).toString(), parent);

    const auto parentLive = client.send("GET", parentPath);
    QCOMPARE(parentLive.status, 200);
    if (remote) {
        const auto writes = fixture.clipper.mutationRequests;
        const auto denied = change(parentPath + u"/trash"_s, "notebook-trash", parentLive.etag);
        QCOMPARE(denied.status, 403);
        QCOMPARE(denied.body.value(u"code"_s).toString(), u"permission_denied"_s);
        QVERIFY(!denied.body.contains(u"details"_s));
        QVERIFY(!denied.bytes.contains(note.toUtf8()));
        QVERIFY(denied.etag.isEmpty());
        QCOMPARE(fixture.clipper.mutationRequests, writes);

        const auto childTag = trashTag(child);
        QVERIFY(!childTag.isEmpty());
        const auto rootOnly = change(childPath + u"/restore"_s, "root-only", childTag);
        QCOMPARE(rootOnly.status, 200);
        QCOMPARE(rootOnly.body.value(u"changedCount"_s).toInt(), 1);
        QCOMPARE(fixture.clipper.mutationRequests, writes + 1);
        QCOMPARE(fixture.clipper.notes.value(oldNote).value(deletedKey).toInteger(), priorStamp);

        // An older Faristol release recorded a batch that included this note.
        fixture.clipper.folders[parent].insert(deletedKey, priorStamp);
        fixture.clipper.notes[note].insert(deletedKey, priorStamp);
        {
            const auto connection = u"prior-clipper-trash-batch"_s;
            {
                auto db = QSqlDatabase::addDatabase(u"QSQLITE"_s, connection);
                db.setDatabaseName(fixture.directory.filePath(u"api-server/creates-v1.sqlite"_s));
                QVERIFY(db.open());
                QSqlQuery query(db);
                QVERIFY(query.prepare(u"INSERT INTO trash_members (library, item, stamp, batch, parent) VALUES (?, ?, ?, ?, ?)"_s));
                for (const auto &[id, originalParent] :
                     {std::pair<QString, QString>{u"f"_s + parent, folderId}, std::pair<QString, QString>{u"n"_s + note, parent}}) {
                    query.addBindValue(fixture.source.mutationIdentity());
                    query.addBindValue(id);
                    query.addBindValue(priorStamp);
                    query.addBindValue(u"prior-batch"_s);
                    query.addBindValue(originalParent);
                    QVERIFY(query.exec());
                }
            }
            QSqlDatabase::removeDatabase(connection);
        }
        fixture.clipper.unavailableNote = note;
        const auto batchTag = trashTag(parent);
        QVERIFY(!batchTag.isEmpty());
        const auto omitted = change(parentPath + u"/restore"_s, "historical-batch", batchTag);
        QCOMPARE(omitted.status, 403);
        QCOMPARE(omitted.body.value(u"code"_s).toString(), u"permission_denied"_s);
        QVERIFY(!omitted.bytes.contains(note.toUtf8()));
        QCOMPARE(fixture.clipper.unavailableNoteReads, 1);
        QCOMPARE(fixture.clipper.mutationRequests, writes + 1);
        QCOMPARE(fixture.clipper.folders.value(parent).value(deletedKey).toInteger(), priorStamp);
        QCOMPARE(fixture.clipper.notes.value(note).value(deletedKey).toInteger(), priorStamp);
        return;
    }

    const auto parentFile = fixture.files.filePath(parent + u".md"_s);
    const auto noteFile = fixture.files.filePath(note + u".md"_s);
    const auto oldNoteFile = fixture.files.filePath(oldNote + u".md"_s);
    const auto oldNoteBytes = readFile(oldNoteFile);
    const auto liveParent = readFile(parentFile);
    QVERIFY(!oldNoteBytes.isEmpty());
    QVERIFY(!liveParent.isEmpty());
    fixture.sync.interruptedItem = note;
    const QString treeTrashPath = parentPath + u"/trash"_s;
    const auto interrupted = change(treeTrashPath, "subtree-trash", parentLive.etag);
    QCOMPARE(interrupted.status, 503);
    QCOMPARE(interrupted.body.value(u"code"_s).toString(), u"write_unconfirmed"_s);
    QCOMPARE(client.send("GET", parentPath).status, 503);
    const auto appliedParent = readFile(parentFile);
    QVERIFY(!appliedParent.isEmpty());
    QVERIFY(appliedParent != liveParent);

    fixture.sync.interruptedItem.clear();
    const auto originalNote = readFile(noteFile);
    auto externallyChangedNote = originalNote;
    externallyChangedNote.replace(body.toUtf8(), "A newer edit made outside Faristol.");
    QVERIFY(externallyChangedNote != originalNote);
    QVERIFY(writeFile(noteFile, externallyChangedNote));
    const auto conflict = change(treeTrashPath, "subtree-trash", parentLive.etag);
    QCOMPARE(conflict.status, 409);
    QCOMPARE(conflict.body.value(u"code"_s).toString(), u"recovery_required"_s);
    QCOMPARE(readFile(noteFile), externallyChangedNote);
    QCOMPARE(readFile(parentFile), appliedParent);
    QCOMPARE(client.send("GET", parentPath).status, 503);

    QVERIFY(writeFile(noteFile, originalNote));
    const auto subtree = change(treeTrashPath, "subtree-trash", parentLive.etag);
    QCOMPARE(subtree.status, 200);
    QCOMPARE(subtree.body.value(u"changedCount"_s).toInt(), 3);
    QCOMPARE(readFile(parentFile), appliedParent);
    QCOMPARE(client.send("GET", notePath).status, 404);

    const QString restorePath = parentPath + u"/restore"_s;
    const auto restoredTree = change(restorePath, "subtree-restore", subtree.etag);
    QCOMPARE(restoredTree.status, 200);
    QCOMPARE(restoredTree.body.value(u"changedCount"_s).toInt(), 3);
    const auto replay = change(restorePath, "subtree-restore", subtree.etag);
    QCOMPARE(replay.status, 200);
    QCOMPARE(replay.body, restoredTree.body);
    QCOMPARE(client.send("GET", childPath).status, 200);
    QCOMPARE(client.send("GET", notePath).body.value(bodyKey).toString(), body);
    QCOMPARE(client.send("GET", oldNotePath).status, 404);
    QVERIFY(!trashTag(oldNote).isEmpty());
    QCOMPARE(readFile(oldNoteFile), oldNoteBytes);
}

void ApiCreateTest::httpsNoteListing_data()
{
    addLibraryBackendRows();
}

void ApiCreateTest::httpsNoteListing()
{
    QFETCH(bool, remote);
    using Layout = NestedLibrary;
    HttpsLibraryFixture fixture(remote);
    QVERIFY(fixture.prepare());
    QVERIFY(Layout::seed(fixture));
    fixture.open();
    QTRY_VERIFY(fixture.library.apiMetadataReady());
    QString error;
    const auto reader = fixture.registerWriter(error);
    QVERIFY2(!reader.isEmpty(), qPrintable(error));
    error = fixture.server.start();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    FixtureHttpsClient client(fixture.listener.connectionSettings());
    QCOMPARE(signIn(client, reader), 200);
    const auto notes = u"/v1/notes"_s;
    const auto get = [&client, &notes](const QString &query) {
        return client.send("GET", notes, QUrlQuery(query));
    };

    // Every page holds NoteSummary items in ascending ID order. Hidden and trashed notes never appear.
    const QStringList visible{Layout::rootNote, Layout::childNote, Layout::grandchildNote};
    QCOMPARE(pagedIds(client, notes, u"limit=1"_s), visible);
    const auto listing = get({});
    QCOMPARE(listing.status, 200);
    QVERIFY(listing.body.value(u"nextCursor"_s).isNull());
    const QSet<QString> summaryFields{u"kind"_s, itemKey, titleKey, u"notebookId"_s, u"notebookPath"_s, u"updatedAt"_s};
    const auto items = listing.body.value(u"items"_s).toArray();
    QCOMPARE(items.size(), visible.size());
    for (const auto &entry : items) {
        const auto item = entry.toObject();
        const auto keys = item.keys();
        QCOMPARE(QSet<QString>(keys.cbegin(), keys.cend()), summaryFields);
        QCOMPARE(item.value(u"kind"_s).toString(), u"note"_s);
    }
    const auto grandchildSummary = items.at(2).toObject();
    QCOMPARE(grandchildSummary.value(u"notebookId"_s).toString(), Layout::grandchild);
    QCOMPARE(grandchildSummary.value(u"updatedAt"_s).toString(), rfc3339(Layout::sharedUpdated));

    // updatedSince is inclusive in milliseconds, so equal times on different pages are all returned.
    const QString since = u"limit=1&updatedSince="_s + rfc3339(Layout::sharedUpdated);
    const QStringList newest{Layout::childNote};
    QCOMPARE(pagedIds(client, notes, since), visible);
    QCOMPARE(pagedIds(client, notes, u"limit=1&updatedSince="_s + rfc3339(Layout::sharedUpdated + 1)), newest);
    QCOMPARE(pagedIds(client, notes, u"updatedSince="_s + rfc3339(Layout::childUpdated + 1)), QStringList());
    // An explicit offset names the same instant. A literal plus in a query is a space, so it is percent-encoded.
    const auto offsetTime = QDateTime::fromMSecsSinceEpoch(Layout::sharedUpdated, QTimeZone::fromSecondsAheadOfUtc(3600));
    QCOMPARE(pagedIds(client, notes, u"updatedSince="_s + offsetTime.toString(Qt::ISODateWithMs).replace(u'+', u"%2B"_s)), visible);
    // RFC 3339 allows offsets up to 23:59 and a leap second, which counts as the next second.
    QCOMPARE(pagedIds(client, notes, u"updatedSince=2023-11-15T23:00:00%2B23:00"_s), visible);
    QCOMPARE(pagedIds(client, notes, u"updatedSince=2023-11-15T23:00:00.001%2B23:00"_s), newest);
    QCOMPARE(pagedIds(client, notes, u"updatedSince=2023-11-14T23:59:60Z"_s), visible);
    QCOMPARE(pagedIds(client, notes, u"updatedSince=2023-11-14T23:59:60.001Z"_s), newest);
    for (const auto &invalid : {u"2023-11-14T22:13:40"_s,
                                u"2023-11-14T22:13:40.000"_s,
                                u"2023-02-30T00:00:00Z"_s,
                                u"2023-11-14T24:00:00Z"_s,
                                u"2023-11-14T23:59:61Z"_s,
                                u"2023-11-14T23:00:00%2B24:00"_s,
                                u"yesterday"_s,
                                QString()}) {
        const auto rejected = get(u"updatedSince="_s + invalid);
        QCOMPARE(errorCode(rejected), u"400 invalid_request"_s);
    }

    // A cursor continues only the updatedSince bound it was issued for.
    const auto first = get(since);
    QCOMPARE(first.status, 200);
    const auto cursor = u"&cursor="_s + first.body.value(u"nextCursor"_s).toString();
    QCOMPARE(get(since + cursor).status, 200);
    QCOMPARE(errorCode(get(u"limit=1&updatedSince="_s + rfc3339(Layout::childUpdated) + cursor)), u"400 invalid_cursor"_s);
    QCOMPARE(errorCode(get(u"limit=1"_s + cursor)), u"400 invalid_cursor"_s);

    // A client revoked between pages cannot fetch the next page.
    QVERIFY2(fixture.server.clientCredentials().revokeClient(reader.value(itemKey).toString(), error), qPrintable(error));
    QCOMPARE(errorCode(get(since + cursor)), u"401 invalid_token"_s);
}

void ApiCreateTest::httpsNotebookFilter_data()
{
    addLibraryBackendRows();
}

void ApiCreateTest::httpsNotebookFilter()
{
    QFETCH(bool, remote);
    using Layout = NestedLibrary;
    HttpsLibraryFixture fixture(remote);
    QVERIFY(fixture.prepare());
    QVERIFY(Layout::seed(fixture));
    fixture.open();
    QTRY_VERIFY(fixture.library.apiMetadataReady());
    QString error;
    const auto reader = fixture.registerWriter(error);
    QVERIFY2(!reader.isEmpty(), qPrintable(error));
    error = fixture.server.start();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    FixtureHttpsClient client(fixture.listener.connectionSettings());
    QCOMPARE(signIn(client, reader), 200);
    const auto notes = u"/v1/notes"_s;
    const auto search = u"/v1/search"_s;
    const auto inChild = u"notebookId="_s + Layout::child;
    const auto inGrandchild = u"notebookId="_s + Layout::grandchild;
    const auto get = [&client](const QString &path, const QString &query) {
        return client.send("GET", path, QUrlQuery(query));
    };

    // Both routes are limited to the notebook subtree, and the scope notebook itself is a search hit.
    const QStringList childSubtree{Layout::childNote, Layout::grandchildNote};
    QCOMPARE(pagedIds(client, notes, u"limit=1&notebookId="_s + folderId), (QStringList{Layout::rootNote, Layout::childNote, Layout::grandchildNote}));
    QCOMPARE(pagedIds(client, notes, u"limit=1&"_s + inChild), childSubtree);
    QCOMPARE(pagedIds(client, notes, inGrandchild), QStringList{Layout::grandchildNote});
    QCOMPARE(pagedIds(client, search, u"q=orchard&limit=1&"_s + inChild, u"item"), childSubtree);
    QCOMPARE(pagedIds(client, search, u"q=orchard&"_s + inGrandchild, u"item"), QStringList{Layout::grandchildNote});
    QCOMPARE(pagedIds(client, search, u"q=nested&field=notebookTitle&"_s + inChild, u"item"), (QStringList{Layout::child, Layout::grandchild}));
    QCOMPARE(pagedIds(client, search, u"q=nested&field=notebookTitle&"_s + inGrandchild, u"item"), QStringList{Layout::grandchild});

    // A hidden sibling, a missing ID and a malformed ID are not found on both routes.
    for (const auto &scope : {Layout::hidden, u"99999999999999999999999999999999"_s, u"not-a-notebook"_s, Layout::child.toUpper()}) {
        QCOMPARE(errorCode(get(notes, u"notebookId="_s + scope)), u"404 not_found"_s);
        QCOMPARE(errorCode(get(search, u"q=orchard&notebookId="_s + scope)), u"404 not_found"_s);
    }

    // A cursor continues only the notebookId it was issued for.
    const auto listed = get(notes, u"limit=1&"_s + inChild);
    QCOMPARE(listed.status, 200);
    const auto listCursor = u"&cursor="_s + listed.body.value(u"nextCursor"_s).toString();
    QCOMPARE(get(notes, u"limit=1&"_s + inChild + listCursor).status, 200);
    QCOMPARE(errorCode(get(notes, u"limit=1&"_s + inGrandchild + listCursor)), u"400 invalid_cursor"_s);
    QCOMPARE(errorCode(get(notes, u"limit=1"_s + listCursor)), u"400 invalid_cursor"_s);
    const auto searched = get(search, u"q=orchard&limit=1&"_s + inChild);
    QCOMPARE(searched.status, 200);
    const auto searchCursor = u"&cursor="_s + searched.body.value(u"nextCursor"_s).toString();
    QCOMPARE(get(search, u"q=orchard&limit=1&"_s + inChild + searchCursor).status, 200);
    QCOMPARE(errorCode(get(search, u"q=orchard&limit=1&"_s + inGrandchild + searchCursor)), u"400 invalid_cursor"_s);
    QCOMPARE(errorCode(get(search, u"q=orchard&limit=1"_s + searchCursor)), u"400 invalid_cursor"_s);

    // The fresh read is checked again, so a note moved out of the scope after the catalog loaded is not emitted.
    // Only the clipper fixture can change a backend row without the catalog seeing it.
    if (remote) {
        fixture.clipper.notes[Layout::childNote].insert(parentKey, folderId);
        QCOMPARE(fixture.library.notes()->get(Layout::childNote).toMap().value(parentKey).toString(), Layout::child);
        QCOMPARE(pagedIds(client, notes, inChild), QStringList{Layout::grandchildNote});
        QCOMPARE(pagedIds(client, search, u"q=orchard&"_s + inChild, u"item"), QStringList{Layout::grandchildNote});
    }
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIsSet("FARISTOL_CREATE_FIXTURE")) {
        ApiCreateWorker worker;
        return QTest::qExec(&worker, argc, argv);
    }
    ApiCreateTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "apicreatetest.moc"
