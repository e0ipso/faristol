#include "Api.h"
#include "FolioClientCredentials.h"
#include "LibraryOperations.h"
#include "SyncFolderSource.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHttpHeaders>
#include <QHttpServer>
#include <QHttpServerRequest>
#include <QHttpServerResponse>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QProcess>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
using Kind = LibrarySource::CreateKind;
using Status = LibrarySource::WriteStatus;
using Request = LibraryOperations::ApiCreateRequest;
using Result = LibraryOperations::ApiCreateResult;
using HttpStatus = QHttpServerResponse::StatusCode;
using Method = QHttpServerRequest::Method;

const auto folderId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
const auto titleKey = u"title"_s;
const auto itemKey = u"id"_s;
const auto bodyKey = u"body"_s;
const auto parentKey = u"parent_id"_s;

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

class ClipperFixture
{
public:
    bool start(FolioClientCredentials &credentials)
    {
        folders.insert(folderId, item({{itemKey, folderId}, {parentKey, QString()}, {titleKey, u"Fixture notebook"_s}}));
        auto *socket = new QTcpServer(&server);
        return socket->listen(QHostAddress::LocalHost, 0) && server.bind(socket)
            && server.route(u"/oauth/token"_s,
                            Method::Post,
                            &server,
                            [&credentials](const QHttpServerRequest &request) {
                                return credentials.exchange(request);
                            })
            && routes();
    }

    quint16 port() const
    {
        return server.serverPorts().value(0);
    }

    QHash<QString, QJsonObject> folders;
    QHash<QString, QJsonObject> notes;
    QHash<QString, QJsonObject> resources;
    QHash<QString, QByteArray> blobs;
    bool missCreateConfirmation = false;
    bool missLinkConfirmation = false;
    bool refuseLink = false;
    int posts = 0;
    int links = 0;

private:
    QHttpServer server;
    QString missGet;
    qint64 time = 1700000000000;

    QJsonObject item(QJsonObject input)
    {
        input.insert(u"created_time"_s, ++time);
        input.insert(u"updated_time"_s, time);
        input.insert(u"deleted_time"_s, 0);
        input.insert(u"encryption_applied"_s, 0);
        input.insert(u"encryption_blob_encrypted"_s, 0);
        input.insert(u"is_locked"_s, 0);
        input.insert(u"is_todo"_s, 0);
        input.insert(u"share_id"_s, QString());
        input.insert(u"markup_language"_s, 1);
        return input;
    }

    QHash<QString, QJsonObject> &items(const QString &collection)
    {
        if (collection == u"folders")
            return folders;
        return collection == u"notes" ? notes : resources;
    }

    bool routes()
    {
        return server.route(u"/ping"_s, &server, []() {
            return QByteArray("JoplinClipperServer");
        }) && server.route(u"/<arg>"_s, &server, [this](const QString &collection, const QHttpServerRequest &request) {
            auto &records = items(collection);
            if (request.method() == Method::Get) {
                QJsonArray rows;
                for (const auto &row : std::as_const(records))
                    rows.append(row);
                return QHttpServerResponse(QJsonObject{{u"items"_s, rows}, {u"has_more"_s, false}});
            }
            const auto bytes = request.body();
            auto row = item(QJsonDocument::fromJson(bytes).object());
            QByteArray blob;
            if (collection == u"resources") {
                const auto begin = bytes.indexOf('{');
                const auto end = bytes.indexOf('}', begin);
                row = item(QJsonDocument::fromJson(bytes.mid(begin, end - begin + 1)).object());
                const auto dataHeader = bytes.indexOf("name=\"data\"");
                const auto data = bytes.indexOf("\r\n\r\n", dataHeader) + 4;
                const auto boundary = bytes.first(bytes.indexOf("\r\n"));
                const QByteArray blobEnd = QByteArray("\r\n") + boundary;
                blob = bytes.mid(data, bytes.indexOf(blobEnd, data) - data);
                row.insert(u"size"_s, blob.size());
                row.insert(u"mime"_s, u"text/plain"_s);
            }
            const auto itemId = row.value(itemKey).toString();
            if (!LibrarySource::validResourceId(itemId) || records.contains(itemId))
                return QHttpServerResponse(HttpStatus::Conflict);
            ++posts;
            records.insert(itemId, row);
            if (collection == u"resources")
                blobs.insert(itemId, blob);
            if (std::exchange(missCreateConfirmation, false))
                missGet = itemId;
            return QHttpServerResponse(row);
        }) && server.route(u"/<arg>/<arg>"_s, &server, [this](const QString &collection, const QString &id, const QHttpServerRequest &request) {
            auto &records = items(collection);
            auto found = records.find(id);
            if (found == records.end())
                return QHttpServerResponse(HttpStatus::NotFound);
            if (request.method() == Method::Put) {
                if (std::exchange(refuseLink, false))
                    return QHttpServerResponse(HttpStatus::ServiceUnavailable);
                ++links;
                found->insert(bodyKey, QJsonDocument::fromJson(request.body()).object().value(bodyKey));
                found->insert(u"updated_time"_s, ++time);
                if (std::exchange(missLinkConfirmation, false))
                    missGet = id;
            } else if (missGet == id) {
                missGet.clear();
                return QHttpServerResponse(HttpStatus::ServiceUnavailable);
            }
            return QHttpServerResponse(*found);
        }) && server.route(u"/resources/<arg>/file"_s, &server, [this](const QString &id) {
            return QHttpServerResponse("application/octet-stream", blobs.value(id));
        });
    }
};
}

class ApiCreateTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void syncReplayAndIsolation();
    void clipperReconcilesUnconfirmedWrites();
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

    FolioClientCredentials clients(root.filePath(u"clients.json"_s));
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
        runWorker(u"syncReplayWorker"_s, {{u"FOLIO_CREATE_FIXTURE"_s, fixture.path()}, {u"FOLIO_CREATE_CLIENT"_s, first}, {u"FOLIO_CREATED_NOTE"_s, savedId}});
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
    const auto path = qEnvironmentVariable("FOLIO_CREATE_FIXTURE");
    QVERIFY(!path.isEmpty());
    SyncFolderSource source;
    LibraryOperations library(source, path, u"fixture"_s);
    source.open(QDir(path).filePath(u"first"_s), true);
    QTRY_COMPARE(library.activeSource(), &source);
    const auto recovered = runCreate(library, qEnvironmentVariable("FOLIO_CREATE_CLIENT"), "note", newNote());
    QCOMPARE(recovered.status, Status::Confirmed);
    QCOMPARE(id(recovered), qEnvironmentVariable("FOLIO_CREATED_NOTE"));
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
}

void ApiCreateTest::clipperReconcilesUnconfirmedWrites()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    FolioClientCredentials clients(QDir(fixture.path()).filePath(u"clients.json"_s));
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
    const auto client = clients.authenticateBearer(bearer);
    QCOMPARE(client, registrationId);
    const auto authorized = [&clients, &bearer, &client](const QString &) {
        return clients.authenticateBearer(bearer) == client;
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
                                   {{u"FOLIO_CREATE_FIXTURE"_s, fixture.path()},
                                    {u"FOLIO_CREATE_CLIENT"_s, client},
                                    {u"FOLIO_CLIPPER_PORT"_s, clipper.port()},
                                    {u"FOLIO_CREATED_NOTE"_s, id(note)},
                                    {u"FOLIO_NOTE_REVISION"_s, QString::fromLatin1(note.etag)}});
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

void ApiCreateWorker::clipperRecoveryWorker()
{
    const auto path = qEnvironmentVariable("FOLIO_CREATE_FIXTURE");
    const auto port = qEnvironmentVariableIntValue("FOLIO_CLIPPER_PORT");
    QVERIFY(!path.isEmpty() && port > 0);
    Api source;
    LibraryOperations library(source, path, u"clipper"_s, &source);
    source.connectLibrary(u"loopback-clipper-only"_s, port);
    QTRY_COMPARE(library.activeSource(), &source);
    Result original{};
    original.item.insert(itemKey, qEnvironmentVariable("FOLIO_CREATED_NOTE"));
    original.etag = qgetenv("FOLIO_NOTE_REVISION");
    const auto recovered = runCreate(library, qEnvironmentVariable("FOLIO_CREATE_CLIENT"), "upload", newUpload(original));
    QCOMPARE(recovered.status, Status::Confirmed);
    QVERIFY(LibrarySource::validResourceId(id(recovered)));
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIsSet("FOLIO_CREATE_FIXTURE")) {
        ApiCreateWorker worker;
        return QTest::qExec(&worker, argc, argv);
    }
    ApiCreateTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "apicreatetest.moc"
