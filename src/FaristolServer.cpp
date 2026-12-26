#include "FaristolServer.h"
#include "FaristolApiAccess.h"
#include "FaristolAttachmentIngress.h"
#include "FaristolMcpTransport.h"
#include "FaristolResourceLinks.h"
#include "FaristolTlsIdentity.h"
#include "FaristolTransferTickets.h"
#include "SearchIndex.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QHttpServer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLibraryInfo>
#include <QLoggingCategory>
#include <QMap>
#include <QMessageAuthenticationCode>
#include <QNetworkProxy>
#include <QPointer>
#include <QPromise>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSslCertificate>
#include <QSslServer>
#include <QSslSocket>
#include <QTimeZone>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <openssl/crypto.h>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
std::atomic<QLoggingCategory::CategoryFilter> previousLogFilter = nullptr;

void filterHttpLogs(QLoggingCategory *category)
{
    if (const auto previous = previousLogFilter.load())
        previous(category);
    const auto name = QByteArrayView(category->categoryName());
    // Qt's request debug output includes the URL and raw header values, among them the bearer token in
    // Authorization and the transfer ticket in Faristol-Transfer-Ticket. It stays off whatever the logging rules say.
    if (name == "qt.httpserver" || name.startsWith("qt.httpserver."))
        category->setEnabled(QtDebugMsg, false);
}

QUrl httpsUrl(const QHostAddress &address, quint16 port)
{
    QUrl url;
    url.setScheme(QStringLiteral("https"));
    url.setHost(address.toString());
    url.setPort(port);
    return url;
}

using Response = QHttpServerResponse;
using HttpStatus = Response::StatusCode;
using Header = QHttpHeaders::WellKnownHeader;
using Status = FaristolApiAccess::Status;

const auto idKey = u"id"_s;
const auto parentKey = u"parent_id"_s;
const auto titleKey = u"title"_s;
const auto bodyKey = u"body"_s;
const auto notebookTitle = u"notebookTitle"_s;
const auto noteTitle = u"noteTitle"_s;
const auto noteBody = u"noteBody"_s;
const auto allFields = u"all"_s;
const QRegularExpression keyPattern(uR"(\A[A-Za-z0-9._~-]{1,128}\z)"_s);
const QRegularExpression conditionPattern(uR"(\A"[A-Za-z0-9_-]+"\z)"_s);

bool validItemId(const QString &id)
{
    static const QRegularExpression pattern(uR"(\A[a-f0-9]{32}\z)"_s);
    return pattern.match(id).hasMatch();
}

// The UTC milliseconds of an RFC 3339 date-time. The value must end in `Z` or a `±hh:mm` offset, because a local
// time names no instant. Only the calendar date goes through Qt, which rejects a leap second and offsets past ±14:00.
// Second 60 follows POSIX and counts as the next second, so `23:59:60Z` is the next day's midnight. Digits after the
// milliseconds are dropped, not rounded, so an inclusive bound never skips an item saved in the same millisecond.
std::optional<qint64> rfc3339Milliseconds(const QString &value)
{
    static const QRegularExpression pattern(
        uR"(\A([0-9]{4})-([0-9]{2})-([0-9]{2})[Tt]([01][0-9]|2[0-3]):([0-5][0-9]):([0-5][0-9]|60)(?:\.([0-9]+))?(?:[Zz]|([+-])([01][0-9]|2[0-3]):([0-5][0-9]))\z)"_s);
    const auto match = pattern.match(value);
    if (!match.hasMatch())
        return std::nullopt;
    const auto number = [&match](int group) {
        return match.capturedView(group).toInt();
    };
    const QDate date(number(1), number(2), number(3));
    if (!date.isValid())
        return std::nullopt;
    const auto offsetMinutes = (number(9) * 60 + number(10)) * (match.capturedView(8) == u"-" ? -1 : 1);
    const qint64 seconds = (number(4) * 60 + number(5) - offsetMinutes) * 60 + number(6);
    const auto milliseconds = match.captured(7).left(3).leftJustified(3, u'0').toInt();
    return QDateTime(date, QTime(0, 0), QTimeZone::UTC).toMSecsSinceEpoch() + seconds * 1000 + milliseconds;
}

QHash<QString, QVariantMap> notebookCatalog(const FaristolApiAccess &access)
{
    QHash<QString, QVariantMap> notebooks;
    for (const auto &item : access.notebooks()) {
        const auto notebook = item.toMap();
        notebooks.insert(notebook.value(idKey).toString(), notebook);
    }
    return notebooks;
}

QJsonObject notebookPath(LibraryOperations &library, const QHash<QString, QVariantMap> &notebooks, QString notebookId)
{
    QList<QJsonObject> reverse;
    bool complete = false;
    while (notebooks.contains(notebookId)) {
        const auto notebook = notebooks.value(notebookId);
        reverse.append({{idKey, notebookId}, {titleKey, notebook.value(titleKey).toString()}});
        const auto parent = notebook.value(parentKey).toString();
        if (parent.isEmpty())
            complete = library.notebooks()->get(notebookId).toMap().value(parentKey).toString().isEmpty();
        notebookId = parent;
    }
    QJsonArray entries;
    for (auto it = reverse.crbegin(); it != reverse.crend(); ++it)
        entries.append(*it);
    return {{u"entries"_s, entries}, {u"complete"_s, complete}};
}

QJsonObject projectItem(LibraryOperations &library, const QHash<QString, QVariantMap> &notebooks, const QVariantMap &row, bool notebook)
{
    const auto rowId = row.value(idKey).toString();
    const auto parent = row.value(parentKey).toString();
    QJsonObject item{{u"kind"_s, notebook ? u"notebook"_s : u"note"_s}, {idKey, rowId}, {titleKey, row.value(titleKey).toString()}};
    if (notebook) {
        item.insert(u"parentId"_s, parent.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(parent));
        item.insert(u"path"_s, notebookPath(library, notebooks, rowId));
    } else {
        item.insert(u"notebookId"_s, parent);
        item.insert(u"notebookPath"_s, notebookPath(library, notebooks, parent));
        const auto updated = QDateTime::fromMSecsSinceEpoch(row.value(u"updated_time"_s).toLongLong(), QTimeZone::UTC);
        item.insert(u"updatedAt"_s, updated.toString(Qt::ISODateWithMs));
    }
    return item;
}

Response apiResponse(QJsonObject body, const QByteArray &requestId, HttpStatus status, const QByteArray &etag = {}, const QString &location = {})
{
    Response response(body, status);
    auto responseHeaders = response.headers();
    responseHeaders.append("X-Request-ID", requestId);
    responseHeaders.append(QHttpHeaders::WellKnownHeader::CacheControl, "no-store");
    if (status == HttpStatus::Unauthorized)
        responseHeaders.append(QHttpHeaders::WellKnownHeader::WWWAuthenticate, "Bearer");
    if (!etag.isEmpty())
        responseHeaders.append(QHttpHeaders::WellKnownHeader::ETag, etag);
    if (!location.isEmpty())
        responseHeaders.append(QHttpHeaders::WellKnownHeader::Location, location.toLatin1());
    response.setHeaders(std::move(responseHeaders));
    return response;
}

using Operation = FaristolApiMutation::Operation;
using Outcome = FaristolApiMutation::Outcome;

struct WriteFailure {
    HttpStatus status;
    QString code;
    QString message;
    Outcome outcome;
};

// The library's own sign-in ended, for example a Joplin Server session. The client's token is still
// valid, so this is not invalid_token: a retry works once the owner signs in again in Faristol.
const auto backendSignInCode = u"backend_sign_in_required"_s;
const auto backendSignInMessage = u"The selected library needs its owner to sign in again in Faristol."_s;

WriteFailure writeFailure(Status status, bool notebook)
{
    switch (status) {
    case Status::AuthenticationRequired:
        return {HttpStatus::Unauthorized, u"invalid_token"_s, u"A valid bearer token is required."_s, Outcome::Denied};
    case Status::ItemNotFound:
        return {HttpStatus::NotFound, u"not_found"_s, u"The item is unavailable."_s, Outcome::Denied};
    case Status::ReadOnly:
        return {HttpStatus::Forbidden, u"content_restricted"_s, u"The library restricts changes to this item."_s, Outcome::Denied};
    case Status::PermissionDenied:
        return {HttpStatus::Forbidden, u"permission_denied"_s, u"The client cannot write to this item."_s, Outcome::Denied};
    case Status::InvalidParent:
        return {HttpStatus::UnprocessableEntity,
                u"invalid_move"_s,
                notebook ? u"The destination notebook cannot accept this notebook."_s : u"The destination notebook cannot accept this note."_s,
                Outcome::Denied};
    case Status::PreconditionRequired:
        return {HttpStatus::PreconditionRequired, u"precondition_required"_s, u"A current If-Match revision is required."_s, Outcome::Denied};
    case Status::StaleRevision:
        return {HttpStatus::PreconditionFailed,
                u"stale_revision"_s,
                notebook ? u"Read the notebook again before making changes."_s : u"Read the note again before making changes."_s,
                Outcome::Conflict};
    case Status::IdempotencyKeyReused:
        return {HttpStatus::Conflict, u"idempotency_key_reused"_s, u"This key belongs to a different mutation."_s, Outcome::Conflict};
    case Status::OperationInProgress:
        return {HttpStatus::Conflict, u"operation_in_progress"_s, u"Retry the same request with the same key."_s, Outcome::Conflict};
    case Status::RecoveryRequired:
        return {HttpStatus::Conflict, u"recovery_required"_s, u"Faristol could not reconcile the prior write."_s, Outcome::Conflict};
    case Status::InvalidState:
        return {HttpStatus::Conflict, u"invalid_state"_s, u"The requested state change could not preserve the notebook tree."_s, Outcome::Conflict};
    case Status::RestoreParentUnavailable:
        return {HttpStatus::UnprocessableEntity,
                u"restore_parent_unavailable"_s,
                u"Specify an authorized live notebook as the destination."_s,
                Outcome::Denied};
    case Status::WriteUnconfirmed:
        return {HttpStatus::ServiceUnavailable, u"write_unconfirmed"_s, u"Retry the same request with the same key."_s, Outcome::Failed};
    case Status::PayloadTooLarge:
        return {HttpStatus::PayloadTooLarge,
                u"payload_too_large"_s,
                notebook ? u"The notebook exceeds the library's size limit."_s : u"The note exceeds the library's size limit."_s,
                Outcome::Denied};
    case Status::InvalidRequest:
        return {HttpStatus::BadRequest,
                u"invalid_request"_s,
                notebook ? u"The notebook mutation request is invalid."_s : u"The note mutation request is invalid."_s,
                Outcome::Denied};
    case Status::BackendSignInRequired:
        return {HttpStatus::ServiceUnavailable, backendSignInCode, backendSignInMessage, Outcome::Failed};
    default:
        return {HttpStatus::ServiceUnavailable, u"backend_unavailable"_s, u"The selected library cannot service this request."_s, Outcome::Failed};
    }
}

QJsonObject failureBody(const WriteFailure &failure, const QByteArray &requestId)
{
    return {{u"code"_s, failure.code}, {u"message"_s, failure.message}, {u"requestId"_s, QString::fromLatin1(requestId)}};
}

WriteFailure unsupportedJsonBody()
{
    return {HttpStatus::UnsupportedMediaType, u"unsupported_media_type"_s, u"Use an application/json request body."_s, Outcome::Denied};
}

bool jsonContentType(const QHttpHeaders &headers)
{
    const auto types = headers.values(QHttpHeaders::WellKnownHeader::ContentType);
    return types.size() == 1 && types.constFirst().split(';').constFirst().trimmed().toLower() == "application/json";
}

// The result of a note or notebook write, independent of the transport that requested it.
struct WriteOutcome {
    HttpStatus status;
    QJsonObject body; // Error {code, message, requestId}, projected item, or StateChange.
    QByteArray requestId;
    QByteArray etag;
    QString location;
};

Response writeResponse(const WriteOutcome &outcome)
{
    return apiResponse(outcome.body, outcome.requestId, outcome.status, outcome.etag, outcome.location);
}

// Transport-neutral input for creating, updating or moving a note or notebook.
struct ItemWriteInput {
    bool notebook = false;
    std::optional<QString> id = std::nullopt; // Absent for a create.
    QJsonObject fields = {};
    QList<QByteArray> keys = {}; // Idempotency keys; exactly one valid key is accepted.
    QList<QByteArray> conditions = {}; // Revision conditions; exactly one is required for an update.
    std::optional<WriteFailure> transportFailure = std::nullopt; // HTTP-only refusal checked after the item ID.
    bool malformed = false; // HTTP-only: the request has a query string.
};

QFuture<WriteOutcome> writeItem(LibraryOperations &library,
                                const FaristolApiAccess &access,
                                const QString &clientId,
                                const FaristolHttpsListener::MutationSink &sink,
                                ItemWriteInput input)
{
    auto promise = std::make_shared<QPromise<WriteOutcome>>();
    promise->start();
    auto future = promise->future();
    const auto requestId = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    const auto finish = [promise](WriteOutcome outcome) {
        promise->addResult(std::move(outcome));
        promise->finish();
    };
    const auto report = [clientId, sink](Operation operation, const QString &itemId, Outcome outcome) {
        if (sink && !clientId.isEmpty())
            sink({clientId, operation, itemId, outcome});
    };
    const auto reject = [finish, requestId, report](const WriteFailure &failure, Operation operation, const QString &itemId) {
        report(operation, itemId, failure.outcome);
        finish({failure.status, failureBody(failure, requestId), requestId, {}, {}});
    };

    const auto notebook = input.notebook;
    const auto &id = input.id;
    const auto &object = input.fields;
    const auto &keys = input.keys;
    const auto &conditions = input.conditions;
    const auto initialOperation =
        notebook ? (id ? Operation::UpdateNotebook : Operation::CreateNotebook) : (id ? Operation::UpdateNote : Operation::CreateNote);
    const auto itemId = id && validItemId(*id) ? *id : QString();
    const auto invalid = writeFailure(Status::InvalidRequest, notebook);

    const auto process = [&] {
        if (const auto status = access.status(); status != Status::Confirmed) {
            reject(writeFailure(status, notebook), initialOperation, itemId);
            return;
        }
        if (id && itemId.isEmpty()) {
            reject(writeFailure(Status::ItemNotFound, notebook), initialOperation, {});
            return;
        }
        if (input.transportFailure) {
            reject(*input.transportFailure, initialOperation, itemId);
            return;
        }

        const auto destinationKey = notebook ? u"parentId"_s : u"notebookId"_s;
        const auto operation = id && object.contains(destinationKey) ? (notebook ? Operation::MoveNotebook : Operation::MoveNote) : initialOperation;
        if (input.malformed || object.isEmpty() || (!id && object.size() != (notebook ? 2 : 3))) {
            reject(invalid, operation, itemId);
            return;
        }
        QVariantMap edits;
        for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
            const auto value = it.value().toString();
            const bool destination = it.key() == destinationKey;
            const bool root = notebook && destination && it.value().isNull();
            if ((!root && !it.value().isString()) || (it.key() != titleKey && !destination && (notebook || it.key() != bodyKey))
                || (it.key() == titleKey && ((notebook && value.isEmpty()) || value.contains(u'\n') || value.contains(u'\r')))
                || (destination && !root && !validItemId(value))) {
                reject(invalid, operation, itemId);
                return;
            }
            edits.insert(destination ? parentKey : it.key(), value);
        }
        if (id && conditions.isEmpty()) {
            reject(writeFailure(Status::PreconditionRequired, notebook), operation, itemId);
            return;
        }
        if (keys.size() != 1 || !keyPattern.match(QString::fromLatin1(keys.constFirst())).hasMatch()
            || (id && (conditions.size() != 1 || !conditionPattern.match(QString::fromLatin1(conditions.constFirst())).hasMatch()))) {
            reject(invalid, operation, itemId);
            return;
        }

        const auto done = [library = QPointer<LibraryOperations>(&library), access, finish, reject, report, requestId, operation, itemId, notebook](
                              Status status,
                              const QVariantMap &item,
                              const QByteArray &etag,
                              const QVariantMap &path,
                              const QString &location = {}) {
            if (status != Status::Confirmed || !library) {
                reject(writeFailure(library ? status : Status::LibraryChanged, notebook), operation, itemId);
                return;
            }
            const auto catalog = notebookCatalog(access);
            auto projected = item;
            if (notebook) {
                if (path.isEmpty())
                    projected.insert(parentKey, catalog.value(item.value(idKey).toString()).value(parentKey));
                else if (path.value(u"entries"_s).toList().size() <= 1)
                    projected.insert(parentKey, QString());
            }
            auto response = projectItem(*library, catalog, projected, notebook);
            if (!path.isEmpty())
                response.insert(notebook ? u"path"_s : u"notebookPath"_s, QJsonObject::fromVariantMap(path));
            if (!notebook)
                response.insert(bodyKey, item.value(bodyKey).toString());
            report(operation, item.value(idKey).toString(), Outcome::Succeeded);
            finish({location.isEmpty() ? HttpStatus::Ok : HttpStatus::Created, std::move(response), requestId, etag, location});
        };
        const auto snapshotPath = [library = QPointer<LibraryOperations>(&library), access, notebook](const QVariantMap &item) -> QVariantMap {
            const auto anchor = item.value(notebook ? idKey : parentKey).toString();
            const auto catalog = notebookCatalog(access);
            return library && catalog.contains(anchor) ? notebookPath(*library, catalog, anchor).toVariantMap() : QVariantMap();
        };
        if (id) {
            const auto patched = [done](const LibraryOperations::ApiWriteResult &result) {
                done(result.status, result.note, result.etag, result.notebookPath);
            };
            if (notebook)
                access.patchNotebook(*id, keys.constFirst(), conditions.constFirst(), edits, patched);
            else
                access.patchNote(*id, keys.constFirst(), conditions.constFirst(), edits, patched, snapshotPath);
        } else {
            access.create(
                keys.constFirst(),
                {notebook ? LibrarySource::CreateKind::Notebook : LibrarySource::CreateKind::Note,
                 edits.value(parentKey).toString(),
                 edits.value(titleKey).toString(),
                 edits.value(bodyKey).toString(),
                 {},
                 {},
                 {}},
                [done](const LibraryOperations::ApiCreateResult &result) {
                    done(result.status, result.item, result.etag, result.notebookPath, result.location);
                },
                snapshotPath);
        }
    };
    process();
    return future;
}

QFuture<Response> mutateItem(LibraryOperations &library,
                             const FaristolApiAccess &access,
                             const QString &clientId,
                             const FaristolHttpsListener::MutationSink &sink,
                             const QHttpServerRequest &request,
                             bool notebook,
                             std::optional<QString> id)
{
    const auto headers = request.headers();
    ItemWriteInput input{notebook,
                         std::move(id),
                         QJsonDocument::fromJson(request.body()).object(),
                         headers.values("Idempotency-Key"),
                         headers.values(QHttpHeaders::WellKnownHeader::IfMatch),
                         jsonContentType(headers) ? std::nullopt : std::optional(unsupportedJsonBody()),
                         request.url().hasQuery()};
    return writeItem(library, access, clientId, sink, std::move(input)).then(writeResponse);
}

QString attachmentPath(const QString &note, const QString &resource = {})
{
    const QString collection = u"/v1/notes/"_s + note + u"/attachments"_s;
    return resource.isEmpty() ? collection : QString(collection + u'/' + resource);
}

QJsonObject projectAttachment(const QString &note, const QVariantMap &metadata)
{
    const auto id = metadata.value(idKey).toString();
    const auto mime = metadata.value(u"mime"_s).toString();
    return {{idKey, id},
            {titleKey, metadata.value(titleKey).toString()},
            {u"mediaType"_s, mime.isEmpty() ? u"application/octet-stream"_s : mime},
            {u"sizeBytes"_s, metadata.value(u"size"_s).toLongLong()},
            {u"downloadPath"_s, attachmentPath(note, id)}};
}

WriteFailure attachmentFailure(Status status)
{
    if (status == Status::AttachmentTooLarge)
        return {HttpStatus::PayloadTooLarge, u"attachment_too_large"_s, u"The attachment exceeds the operation's size limit."_s, Outcome::Denied};
    return writeFailure(status, false);
}

Response errorResponse(const WriteFailure &failure, const QByteArray &requestId)
{
    return apiResponse(failureBody(failure, requestId), requestId, failure.status);
}

// The result of an attachment upload or unlink, independent of the transport that requested it.
struct AttachmentOutcome {
    WriteOutcome write; // Error, the attachment record (201 with Location) or the saved note (200 with ETag).
    std::optional<QByteArray> noteEtag = std::nullopt; // Set on a successful upload: the note's new revision.
};

// The REST attachment response. The upload transfer endpoint uses the same mapping.
Response attachmentResponse(const AttachmentOutcome &outcome, bool closeConnection)
{
    auto response = writeResponse(outcome.write);
    auto headers = response.headers();
    if (outcome.noteEtag)
        headers.append("Faristol-Note-ETag", *outcome.noteEtag);
    // Qt 6.10 leaves the Connection header on buffered responses to Faristol.
    if (closeConnection && QLibraryInfo::version() < QVersionNumber(6, 11))
        headers.append(QHttpHeaders::WellKnownHeader::Connection, "close");
    response.setHeaders(std::move(headers));
    return response;
}

// Settles one attachment write once and reports its outcome to the mutation sink first.
struct AttachmentReply {
    QFuture<AttachmentOutcome> future;
    std::function<void(AttachmentOutcome, Outcome)> finish;
    std::function<void(const WriteFailure &)> fail;
    std::function<void(Status)> reject;
};

AttachmentReply
attachmentReply(Operation operation, const QString &note, const QString &clientId, const FaristolHttpsListener::MutationSink &sink, const QByteArray &requestId)
{
    auto promise = std::make_shared<QPromise<AttachmentOutcome>>();
    promise->start();
    const auto finish = [promise, operation, itemId = validItemId(note) ? note : QString(), sink, clientId](AttachmentOutcome outcome, Outcome result) {
        if (sink && !clientId.isEmpty())
            sink({clientId, operation, itemId, result});
        promise->addResult(std::move(outcome));
        promise->finish();
    };
    const auto fail = [finish, requestId](const WriteFailure &failure) {
        finish({{failure.status, failureBody(failure, requestId), requestId, {}, {}}}, failure.outcome);
    };
    const auto reject = [fail](Status status) {
        fail(attachmentFailure(status));
    };
    return {promise->future(), finish, fail, reject};
}

// Checks the idempotency key and revision condition of an attachment write.
Status conditionalWriteStatus(const QList<QByteArray> &keys, const QList<QByteArray> &conditions, bool malformed)
{
    if (conditions.isEmpty())
        return Status::PreconditionRequired;
    if (malformed || keys.size() != 1 || !keyPattern.match(QString::fromLatin1(keys.constFirst())).hasMatch() || conditions.size() != 1
        || !conditionPattern.match(QString::fromLatin1(conditions.constFirst())).hasMatch())
        return Status::InvalidRequest;
    return Status::Confirmed;
}

// Transport-neutral input for uploading an attachment to a note.
struct AttachmentUploadInput {
    QString note = {};
    QList<QByteArray> keys = {}; // Idempotency keys; exactly one valid key is accepted.
    QList<QByteArray> conditions = {}; // Revision conditions; exactly one is required.
    // The idempotency fingerprint covers the note, the condition, the filename, the media type and file.digest.
    QString filename = {};
    QString mediaType = {};
    LibrarySource::StagedResource file = {};
    std::optional<WriteFailure> transportFailure = std::nullopt; // Refusal of the body or its staging, checked after the headers.
    bool malformed = false; // HTTP-only: the request has a query string.
};

// Upload core: uploadAttachment(access, clientId, sink, {note, keys, conditions, filename, mediaType, file, ...}).
// Stores the staged file as a resource and links it from the note through the create journal. Success is 201 with
// the attachment record, its Location and the note's new revision in noteEtag.
QFuture<AttachmentOutcome>
uploadAttachment(const FaristolApiAccess &access, const QString &clientId, const FaristolHttpsListener::MutationSink &sink, AttachmentUploadInput input)
{
    const auto requestId = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    const auto reply = attachmentReply(Operation::UploadAttachment, input.note, clientId, sink, requestId);
    const auto process = [&] {
        if (const auto status = access.status(); status != Status::Confirmed)
            return reply.reject(status);
        if (!validItemId(input.note))
            return reply.reject(Status::ItemNotFound);
        if (const auto status = conditionalWriteStatus(input.keys, input.conditions, input.malformed); status != Status::Confirmed)
            return reply.reject(status);
        if (input.transportFailure)
            return reply.fail(*input.transportFailure);
        access.create(
            input.keys.constFirst(),
            {LibrarySource::CreateKind::Attachment, input.note, input.filename, {}, input.conditions.constFirst(), input.mediaType, {}, std::move(input.file)},
            [finish = reply.finish, reject = reply.reject, requestId](const LibraryOperations::ApiCreateResult &result) {
                if (result.status != Status::Confirmed)
                    return reject(result.status);
                finish({{HttpStatus::Created, QJsonObject::fromVariantMap(result.item), requestId, {}, result.location}, result.noteEtag}, Outcome::Succeeded);
            });
    };
    process();
    return reply.future;
}

// Transport-neutral input for removing a note's links to a resource.
struct AttachmentUnlinkInput {
    QString note = {};
    QString resource = {};
    QList<QByteArray> keys = {}; // Idempotency keys; exactly one valid key is accepted.
    QList<QByteArray> conditions = {}; // Revision conditions; exactly one is required.
    bool malformed = false; // HTTP-only: the request has a query string or a body.
};

// Unlink core: unlinkAttachment(library, access, clientId, sink, {note, resource, keys, conditions, malformed}).
// Removes the note's links to the resource through the write queue and keeps the resource. Success is 200 with the
// saved note and its new revision in write.etag.
QFuture<AttachmentOutcome> unlinkAttachment(LibraryOperations &library,
                                            const FaristolApiAccess &access,
                                            const QString &clientId,
                                            const FaristolHttpsListener::MutationSink &sink,
                                            AttachmentUnlinkInput input)
{
    const auto requestId = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    const auto reply = attachmentReply(Operation::DeleteAttachment, input.note, clientId, sink, requestId);
    const auto process = [&] {
        if (const auto status = access.status(); status != Status::Confirmed)
            return reply.reject(status);
        if (!validItemId(input.note) || !validItemId(input.resource))
            return reply.reject(Status::ItemNotFound);
        if (const auto status = conditionalWriteStatus(input.keys, input.conditions, input.malformed); status != Status::Confirmed)
            return reply.reject(status);
        const auto libraryRef = QPointer<LibraryOperations>(&library);
        access.patchNote(
            input.note,
            input.keys.constFirst(),
            input.conditions.constFirst(),
            {},
            [libraryRef, access, finish = reply.finish, reject = reply.reject, requestId](const LibraryOperations::ApiWriteResult &result) {
                if (result.status != Status::Confirmed || !libraryRef)
                    return reject(libraryRef ? result.status : Status::LibraryChanged);
                auto saved = projectItem(*libraryRef, notebookCatalog(access), result.note, false);
                saved.insert(bodyKey, result.note.value(bodyKey).toString());
                if (!result.notebookPath.isEmpty())
                    saved.insert(u"notebookPath"_s, QJsonObject::fromVariantMap(result.notebookPath));
                finish({{HttpStatus::Ok, std::move(saved), requestId, result.etag, {}}}, Outcome::Succeeded);
            },
            [libraryRef, access](const QVariantMap &item) {
                return libraryRef ? notebookPath(*libraryRef, notebookCatalog(access), item.value(parentKey).toString()).toVariantMap() : QVariantMap();
            },
            input.resource);
    };
    process();
    return reply.future;
}

bool multipartContentType(const QHttpHeaders &headers)
{
    const auto types = headers.values(QHttpHeaders::WellKnownHeader::ContentType);
    return types.size() == 1 && types.constFirst().split(';').constFirst().trimmed().toLower() == "multipart/form-data";
}

// REST upload (empty resource) or unlink of an attachment. Parses the request and calls the matching core.
QFuture<Response> mutateAttachment(LibraryOperations &library,
                                   const FaristolApiAccess &access,
                                   const QString &clientId,
                                   const FaristolHttpsListener::MutationSink &sink,
                                   const QHttpServerRequest &request,
                                   const QString &note,
                                   const QString &resource,
                                   FaristolAttachmentIngress::Upload part)
{
    const auto headers = request.headers();
    auto keys = headers.values("Idempotency-Key");
    auto conditions = headers.values(QHttpHeaders::WellKnownHeader::IfMatch);
    const bool query = request.url().hasQuery();
    const auto respond = [closeConnection = part.closeConnection](const AttachmentOutcome &outcome) {
        return attachmentResponse(outcome, closeConnection);
    };
    if (!resource.isEmpty())
        return unlinkAttachment(library, access, clientId, sink, {note, resource, std::move(keys), std::move(conditions), query || !request.body().isEmpty()})
            .then(respond);
    std::optional<WriteFailure> refusal;
    if (!multipartContentType(headers))
        refusal = WriteFailure{HttpStatus::UnsupportedMediaType, u"unsupported_media_type"_s, u"Use a multipart/form-data request body."_s, Outcome::Denied};
    else if (part.status != Status::Confirmed)
        refusal = attachmentFailure(part.status);
    return uploadAttachment(access,
                            clientId,
                            sink,
                            {note, std::move(keys), std::move(conditions), part.filename, part.mediaType, std::move(part.file), std::move(refusal), query})
        .then(respond);
}

// Download check: opens the resource for download after checking that the readable note links it. `done` gets
// Confirmed with the metadata and an open file, or a failure status. `malformed` (HTTP-only: a query string) refuses
// the request after the ID checks.
void openAttachment(const FaristolApiAccess &access, const QString &note, const QString &resource, bool malformed, LibrarySource::AttachmentDone done)
{
    if (const auto status = access.status(); status != Status::Confirmed)
        return done(status, {}, {});
    if (!validItemId(note) || !validItemId(resource))
        return done(Status::ItemNotFound, {}, {});
    if (malformed)
        return done(Status::InvalidRequest, {}, {});
    access.readAttachment(note, resource, true, [done = std::move(done)](Status status, QVariantMap metadata, std::unique_ptr<QFile> file) {
        if (status == Status::Confirmed && !file)
            status = Status::BackendUnavailable;
        done(status, std::move(metadata), std::move(file));
    });
}

// A Content-Disposition with the last path segment of the title, unsafe characters replaced, an ASCII fallback
// and a UTF-8 form, each from at most 180 characters.
QByteArray attachmentDisposition(QString filename)
{
    filename.replace(u'\\', u'/');
    filename = filename.section(u'/', -1);
    static const QRegularExpression unsafe(uR"rx([\x00-\x1f\x7f"\\])rx"_s);
    filename.replace(unsafe, u"_"_s);
    if (filename.isEmpty() || filename == u"." || filename == u"..")
        filename = u"attachment"_s;
    QByteArray ascii = filename.left(180).toLatin1();
    for (auto &character : ascii) {
        if (uchar(character) >= 127)
            character = '_';
    }
    return "attachment; filename=\"" + ascii + "\"; filename*=UTF-8''" + QUrl::toPercentEncoding(filename.left(180));
}

// Download stream: sends the file from openAttachment, or the failure for `status`, to the responder.
void sendAttachment(QHttpServerResponder &responder, const QByteArray &requestId, Status status, const QVariantMap &metadata, std::unique_ptr<QFile> file)
{
    if (status != Status::Confirmed)
        return responder.sendResponse(errorResponse(attachmentFailure(status), requestId));
    QHttpHeaders headers;
    headers.append("X-Request-ID", requestId);
    headers.append(QHttpHeaders::WellKnownHeader::CacheControl, "no-store");
    headers.append(QHttpHeaders::WellKnownHeader::ContentType, "application/octet-stream");
    headers.append(QHttpHeaders::WellKnownHeader::ContentDisposition, attachmentDisposition(metadata.value(titleKey).toString()));
    responder.write(file.release(), headers);
}

// Download core: downloadAttachment(access, note, resource, malformed, responder). Checks the link with
// openAttachment and streams the bytes with sendAttachment.
void downloadAttachment(const FaristolApiAccess &access, const QString &note, const QString &resource, bool malformed, QHttpServerResponder &&responder)
{
    const auto writer = std::make_shared<QHttpServerResponder>(std::move(responder));
    const auto requestId = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    openAttachment(access, note, resource, malformed, [writer, requestId](Status status, QVariantMap metadata, std::unique_ptr<QFile> file) {
        sendAttachment(*writer, requestId, status, metadata, std::move(file));
    });
}

// GET /v1/openapi.yaml: the embedded docs/api/openapi.yaml, unchanged. Any authenticated client may read it; the
// contract does not depend on the grant or the library state.
Response openApiContract(const FaristolApiAccess &access)
{
    const auto requestId = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    if (!access.authenticatedClient())
        return errorResponse(writeFailure(Status::AuthenticationRequired, false), requestId);
    QFile contract(u":/faristol/api/openapi.yaml"_s);
    if (!contract.open(QIODevice::ReadOnly)) // Only a broken build lacks the resource.
        return errorResponse(writeFailure(Status::BackendUnavailable, false), requestId);
    Response response("application/yaml", contract.readAll());
    auto headers = response.headers();
    headers.append("X-Request-ID", requestId);
    headers.append(QHttpHeaders::WellKnownHeader::CacheControl, "no-store");
    response.setHeaders(std::move(headers));
    return response;
}

// A missing, unknown, used, expired or revoked transfer ticket, or a ticket for the other transfer. Every case gets
// the same refusal, so a response tells nothing about a ticket.
WriteFailure invalidTicket()
{
    return {HttpStatus::Forbidden, u"invalid_ticket"_s, u"The transfer ticket is not valid. Request a new ticket."_s, Outcome::Denied};
}

// PUT /transfers/upload. The ingress consumed the ticket and staged the raw body. The upload core gets the note,
// revision, file metadata and idempotency key that the ticket binds, so a response is the same as a REST upload's.
QFuture<Response> uploadTransfer(const FaristolHttpsListener::MutationSink &sink, bool malformed, FaristolAttachmentIngress::Upload part)
{
    const auto respond = [closeConnection = part.closeConnection](const AttachmentOutcome &outcome) {
        return attachmentResponse(outcome, closeConnection);
    };
    if (!part.ticket) {
        const auto requestId = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
        const auto failure = invalidTicket();
        return QtFuture::makeReadyValueFuture(respond({{failure.status, failureBody(failure, requestId), requestId, {}, {}}}));
    }
    std::optional<WriteFailure> refusal;
    if (part.lengthRequired)
        refusal = WriteFailure{HttpStatus::LengthRequired,
                               u"length_required"_s,
                               u"Send the file with a Content-Length or with chunked transfer encoding."_s,
                               Outcome::Denied};
    else if (part.status != Status::Confirmed)
        refusal = attachmentFailure(part.status);
    auto &[clientId, target, access] = *part.ticket;
    return uploadAttachment(access,
                            clientId,
                            sink,
                            {target.noteId,
                             {target.idempotencyKey},
                             {target.revision},
                             target.filename,
                             target.mediaType,
                             std::move(part.file),
                             std::move(refusal),
                             malformed})
        .then(respond);
}

// GET /transfers/download. A download ticket runs the download core for the note and resource that it binds.
void downloadTransfer(FaristolTransferTickets &tickets, const QHttpServerRequest &request, QHttpServerResponder &&responder)
{
    // Each presentation uses a ticket up. A request with more than one ticket gets none.
    const auto transfer = tickets.consumeDownloadHeader(request.headers().values(FaristolTransferTickets::header));
    if (!transfer)
        return responder.sendResponse(errorResponse(invalidTicket(), QUuid::createUuid().toByteArray(QUuid::WithoutBraces)));
    downloadAttachment(transfer->access, transfer->target.noteId, transfer->target.resourceId, request.url().hasQuery(), std::move(responder));
}

QByteArray newCursorKey()
{
    QByteArray key;
    for (int i = 0; i < 4; ++i) {
        const auto random = QRandomGenerator::system()->generate64();
        key.append(reinterpret_cast<const char *>(&random), sizeof(random));
    }
    return key;
}

// Transport-neutral input for trashing or restoring a note or notebook.
struct TrashWriteInput {
    bool notebook = false;
    bool restore = false;
    QString id = {};
    std::optional<QJsonObject> fields = std::nullopt; // Absent when there is no body; only a restore accepts one.
    QList<QByteArray> keys = {}; // Idempotency keys; exactly one valid key is accepted.
    QList<QByteArray> conditions = {}; // Revision conditions; exactly one is required.
    std::optional<WriteFailure> transportFailure = std::nullopt; // HTTP-only refusal of a present body.
    bool invalidBody = false; // HTTP-only: the body is not a JSON object.
    bool malformed = false; // HTTP-only: the request has a query string.
};

QFuture<WriteOutcome>
writeTrash(const FaristolApiAccess &access, const QString &clientId, const FaristolHttpsListener::MutationSink &sink, TrashWriteInput input)
{
    auto promise = std::make_shared<QPromise<WriteOutcome>>();
    promise->start();
    const auto future = promise->future();
    const auto requestId = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    const auto notebook = input.notebook;
    const auto restore = input.restore;
    const auto &id = input.id;
    const auto operation =
        notebook ? (restore ? Operation::RestoreNotebook : Operation::TrashNotebook) : (restore ? Operation::RestoreNote : Operation::TrashNote);
    const auto finish = [promise, id, operation, sink, clientId](WriteOutcome outcome, Outcome result) {
        if (sink && !clientId.isEmpty())
            sink({clientId, operation, validItemId(id) ? id : QString(), result});
        promise->addResult(std::move(outcome));
        promise->finish();
    };
    const auto fail = [finish, requestId](const WriteFailure &failure) {
        finish({failure.status, failureBody(failure, requestId), requestId, {}, {}}, failure.outcome);
    };
    const auto reject = [fail, notebook](Status status) {
        fail(writeFailure(status, notebook));
    };
    const auto process = [&] {
        if (const auto status = access.status(); status != Status::Confirmed)
            return reject(status);
        if (!validItemId(id))
            return reject(Status::ItemNotFound);
        const auto &keys = input.keys;
        const auto &conditions = input.conditions;
        if (conditions.isEmpty())
            return reject(Status::PreconditionRequired);
        if (input.malformed || keys.size() != 1 || !keyPattern.match(QString::fromLatin1(keys.constFirst())).hasMatch() || conditions.size() != 1
            || !conditionPattern.match(QString::fromLatin1(conditions.constFirst())).hasMatch())
            return reject(Status::InvalidRequest);
        std::optional<QString> destination;
        if (input.fields) {
            if (!restore)
                return reject(Status::InvalidRequest);
            if (input.transportFailure)
                return fail(*input.transportFailure);
            const auto &object = *input.fields;
            const auto parent = object.value(u"parentId"_s);
            if (input.invalidBody || (!object.isEmpty() && (object.size() != 1 || parent.isUndefined())))
                return reject(Status::InvalidRequest);
            if (notebook && parent.isNull())
                destination = QString();
            else if (!parent.isUndefined()) {
                if (!parent.isString() || !validItemId(parent.toString()))
                    return reject(Status::InvalidRequest);
                destination = parent.toString();
            }
        }
        access.changeTrash(input.keys.constFirst(),
                           {notebook, restore, id, destination, input.conditions.constFirst()},
                           [finish, reject, requestId](LibraryOperations::ApiWriteResult result) {
                               if (result.status != Status::Confirmed)
                                   return reject(result.status);
                               finish({HttpStatus::Ok, QJsonObject::fromVariantMap(result.note), requestId, result.etag, {}}, Outcome::Succeeded);
                           });
    };
    process();
    return future;
}

QFuture<Response> mutateTrash(const FaristolApiAccess &access,
                              const QString &clientId,
                              const FaristolHttpsListener::MutationSink &sink,
                              const QHttpServerRequest &request,
                              const QString &id,
                              bool notebook,
                              bool restore)
{
    const auto headers = request.headers();
    TrashWriteInput input{.notebook = notebook,
                          .restore = restore,
                          .id = id,
                          .keys = headers.values("Idempotency-Key"),
                          .conditions = headers.values(QHttpHeaders::WellKnownHeader::IfMatch),
                          .malformed = request.url().hasQuery()};
    if (!request.body().isEmpty()) {
        const auto json = QJsonDocument::fromJson(request.body());
        input.fields = json.object();
        input.invalidBody = !json.isObject();
        if (!jsonContentType(headers))
            input.transportFailure = unsupportedJsonBody();
    }
    return writeTrash(access, clientId, sink, std::move(input)).then(writeResponse);
}

enum class ReadRoute {
    Roots,
    Notebook,
    Contents,
    Note,
    Notes,
    Search,
    Attachments,
    Trash,
};

// The REST read route behind an MCP read tool, or nothing for a tool without one.
std::optional<ReadRoute> readRoute(FaristolMcpOperation operation)
{
    switch (operation) {
    case FaristolMcpOperation::Notebooks:
        return ReadRoute::Roots;
    case FaristolMcpOperation::Contents:
        return ReadRoute::Contents;
    case FaristolMcpOperation::Note:
        return ReadRoute::Note;
    case FaristolMcpOperation::Notebook:
        return ReadRoute::Notebook;
    case FaristolMcpOperation::Search:
        return ReadRoute::Search;
    case FaristolMcpOperation::ListAttachments:
        return ReadRoute::Attachments;
    default:
        return std::nullopt;
    }
}

using ReadParameters = QList<std::pair<QString, QString>>;

struct LibraryReadResult {
    QJsonObject body;
    HttpStatus status;
    QByteArray requestId;
    QByteArray etag;
};

// Admits MCP tool calls in one-second windows and limits the calls that run at the same time.
struct McpBudget {
    int perSecond;
    int concurrent;
    QDeadlineTimer window = {};
    int admitted = 0;
    int running = 0;
};

// Writes get a stricter budget than reads. All API writes share one write queue.
McpBudget mcpReadBudget()
{
    return {32, 8};
}

McpBudget mcpWriteBudget()
{
    return {8, 2};
}

// Holds one running place in a budget until the last owner releases it, on every completion path.
class McpBudgetSlot
{
public:
    explicit McpBudgetSlot(std::shared_ptr<McpBudget> budget)
        : budget(std::move(budget))
    {
    }
    ~McpBudgetSlot()
    {
        --budget->running;
    }
    Q_DISABLE_COPY_MOVE(McpBudgetSlot)

private:
    std::shared_ptr<McpBudget> budget;
};

// Returns null when the budget refuses the call.
std::shared_ptr<McpBudgetSlot> admitMcpCall(const std::shared_ptr<McpBudget> &budget)
{
    if (budget->window.hasExpired()) {
        budget->window = QDeadlineTimer(1000);
        budget->admitted = 0;
    }
    if (budget->admitted >= budget->perSecond || budget->running >= budget->concurrent)
        return nullptr;
    ++budget->admitted;
    ++budget->running;
    return std::make_shared<McpBudgetSlot>(budget);
}

FaristolMcpResult mcpBusyResult()
{
    return {{{u"message"_s, u"The library is busy. Retry shortly."_s}}, HttpStatus::TooManyRequests};
}

QFuture<FaristolMcpResult> mcpBusy()
{
    return QtFuture::makeReadyValueFuture(mcpBusyResult());
}

bool mcpNotebookWrite(FaristolMcpOperation operation)
{
    return operation == FaristolMcpOperation::CreateNotebook || operation == FaristolMcpOperation::RenameNotebook
        || operation == FaristolMcpOperation::MoveNotebook || operation == FaristolMcpOperation::TrashNotebook;
}

// A generated key makes each call a new write. Clients send their own key to retry safely.
QByteArray mcpWriteKey(const QByteArray &sent)
{
    return sent.isEmpty() ? QUuid::createUuid().toByteArray(QUuid::WithoutBraces) : sent;
}

// Runs an MCP write tool through the same write core as REST.
QFuture<WriteOutcome> writeMcpTool(LibraryOperations &library,
                                   const FaristolApiAccess &access,
                                   const QString &clientId,
                                   const FaristolHttpsListener::MutationSink &sink,
                                   FaristolMcpRequest call)
{
    const bool notebook = mcpNotebookWrite(call.operation);
    const auto key = mcpWriteKey(call.idempotencyKey);
    QList<QByteArray> conditions;
    if (!call.revision.isEmpty())
        conditions.append(call.revision);
    if (call.operation == FaristolMcpOperation::UnlinkAttachment)
        return unlinkAttachment(library, access, clientId, sink, {std::move(call.id), std::move(call.resourceId), {key}, std::move(conditions), false})
            .then([](AttachmentOutcome outcome) {
                return std::move(outcome.write);
            });
    if (call.operation == FaristolMcpOperation::TrashNote || call.operation == FaristolMcpOperation::TrashNotebook)
        return writeTrash(access,
                          clientId,
                          sink,
                          {notebook, false, std::move(call.id), std::nullopt, {key}, std::move(conditions), std::nullopt, false, false});
    std::optional<QString> id;
    if (!call.id.isEmpty())
        id = std::move(call.id);
    return writeItem(library, access, clientId, sink, {notebook, std::move(id), std::move(call.fields), {key}, std::move(conditions), std::nullopt, false});
}

bool succeeded(HttpStatus status)
{
    return status == HttpStatus::Ok || status == HttpStatus::Created;
}

// The tool result carries the ETag as revision, quotes included, so that a later write can send it back.
FaristolMcpResult mcpResult(QJsonObject body, HttpStatus status, const QByteArray &etag, bool withRevision)
{
    if (withRevision && succeeded(status))
        body.insert(u"revision"_s, QString::fromLatin1(etag));
    return {std::move(body), status};
}

// An attachment tool failure with the REST attachment code.
FaristolMcpResult mcpFailure(Status status)
{
    const auto failure = attachmentFailure(status);
    return {{{u"code"_s, failure.code}, {u"message"_s, failure.message}}, failure.status};
}

// The caller of an MCP tool that issues a transfer ticket, and the store and origin of the transfer.
struct McpTransfers {
    std::shared_ptr<FaristolTransferTickets> tickets;
    // The listener origin. The transfer URLs use it.
    QUrl origin;
    // The clock of the store. It gives the remaining lifetime of a ticket.
    FaristolTransferTickets::Clock::time_point (*now)();
    // Resolves the caller again. Gives nullopt when the caller no longer resolves to the client of the call.
    std::function<std::optional<FaristolTransferTickets::Holder>()> holder;
};

using IssueTicket = std::function<std::optional<FaristolTransferTickets::Issued>(FaristolTransferTickets &, const FaristolTransferTickets::Holder &)>;

// Issues a ticket to the caller and adds the transfer fields to body: the URL at path under urlKey, the ticket,
// its header and its expiry. The ticket value goes only into this result, never into an error or a log.
FaristolMcpResult mcpTicketResult(const FaristolApiAccess &access,
                                  const McpTransfers &transfers,
                                  QJsonObject body,
                                  const QString &urlKey,
                                  const QString &path,
                                  const IssueTicket &issue)
{
    if (const auto status = access.status(); status != Status::Confirmed)
        return mcpFailure(status);
    // Issue right after the caller resolves, so that the ticket records the registry epoch of the grant it saw.
    const auto holder = transfers.holder();
    if (!holder)
        return mcpFailure(Status::AuthenticationRequired);
    const auto issued = issue(*transfers.tickets, *holder);
    // The store is full. Its tickets expire within minutes.
    if (!issued)
        return mcpBusyResult();
    auto url = transfers.origin;
    url.setPath(path);
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(issued->expires - transfers.now());
    body.insert(urlKey, url.toString(QUrl::FullyEncoded));
    body.insert(u"ticket"_s, QString::fromLatin1(issued->value));
    body.insert(u"ticketHeader"_s, QString::fromLatin1(FaristolTransferTickets::header));
    body.insert(u"expiresAt"_s, QDateTime::currentDateTimeUtc().addMSecs(remaining.count()).toString(Qt::ISODateWithMs));
    return {std::move(body), HttpStatus::Ok};
}

// read_attachment returns an image of these types inline when it has at most this many bytes.
constexpr qint64 inlineImageLimit = 1024 * 1024;

// The media type of an image that read_attachment returns inline, or an empty string. It uses the stored type and
// size, so the decision comes before any byte is read.
QString inlineImageType(const QVariantMap &metadata)
{
    static const QStringList types{u"image/png"_s, u"image/jpeg"_s, u"image/gif"_s, u"image/webp"_s};
    const auto type = metadata.value(u"mime"_s).toString().section(u';', 0, 0).trimmed().toLower();
    const auto size = metadata.value(u"size"_s).toLongLong();
    return types.contains(type) && size > 0 && size <= inlineImageLimit ? type : QString();
}

// MCP read_attachment: the attachment record of a resource that the readable note links. A small image also comes
// back as MCP image content. Any other file comes with a ticket for GET /transfers/download.
QFuture<FaristolMcpResult> readMcpAttachment(const FaristolApiAccess &access, McpTransfers transfers, const QString &note, const QString &resource)
{
    auto promise = std::make_shared<QPromise<FaristolMcpResult>>();
    promise->start();
    auto future = promise->future();
    const auto finish = [promise](FaristolMcpResult result) {
        promise->addResult(std::move(result));
        promise->finish();
    };
    const auto fail = [finish](Status status) {
        finish(mcpFailure(status));
    };
    const auto offerDownload = [access, transfers = std::move(transfers), note, resource, finish](QJsonObject record) {
        const auto issue = [&](FaristolTransferTickets &tickets, const FaristolTransferTickets::Holder &holder) {
            return tickets.issueDownload(holder, {note, resource});
        };
        finish(mcpTicketResult(access, transfers, std::move(record), u"downloadUrl"_s, u"/transfers/download"_s, issue));
    };
    const auto process = [&] {
        if (const auto status = access.status(); status != Status::Confirmed)
            return fail(status);
        if (!validItemId(note) || !validItemId(resource))
            return fail(Status::ItemNotFound);
        // The metadata read checks the link and gives the stored type and size without the bytes.
        access.readAttachment(
            note,
            resource,
            false,
            [access, note, resource, fail, finish, offerDownload](Status status, QVariantMap metadata, std::unique_ptr<QFile>) {
                if (status != Status::Confirmed)
                    return fail(status);
                if (inlineImageType(metadata).isEmpty())
                    return offerDownload(projectAttachment(note, metadata));
                // The download check reads the note again and opens the file.
                openAttachment(access,
                               note,
                               resource,
                               false,
                               [note, fail, finish, offerDownload](Status status, QVariantMap metadata, std::unique_ptr<QFile> file) {
                                   if (status != Status::Confirmed)
                                       return fail(status);
                                   const auto type = inlineImageType(metadata);
                                   auto record = projectAttachment(note, metadata);
                                   // The file can differ from its stored size. Read at most one byte over the limit.
                                   const auto bytes = type.isEmpty() ? QByteArray() : file->read(inlineImageLimit + 1);
                                   if (bytes.isEmpty() || bytes.size() > inlineImageLimit)
                                       return offerDownload(std::move(record));
                                   const QJsonObject image{{u"type"_s, u"image"_s}, {u"data"_s, QString::fromLatin1(bytes.toBase64())}, {u"mimeType"_s, type}};
                                   finish({std::move(record), HttpStatus::Ok, {image}});
                               });
            });
    };
    process();
    return future;
}

// MCP create_attachment_upload: checks that the client can add an attachment to the note at the given revision, then
// issues a ticket for PUT /transfers/upload. The ticket binds the declared file and the idempotency key of the upload.
QFuture<FaristolMcpResult> createMcpUpload(LibraryOperations &library, const FaristolApiAccess &access, McpTransfers transfers, FaristolMcpRequest call)
{
    auto promise = std::make_shared<QPromise<FaristolMcpResult>>();
    promise->start();
    auto future = promise->future();
    const auto finish = [promise](FaristolMcpResult result) {
        promise->addResult(std::move(result));
        promise->finish();
    };
    const auto fail = [finish](Status status) {
        finish(mcpFailure(status));
    };
    FaristolTransferTickets::Upload upload{std::move(call.id),
                                           std::move(call.revision),
                                           call.size,
                                           std::move(call.mediaType),
                                           std::move(call.filename),
                                           mcpWriteKey(call.idempotencyKey)};
    const auto process = [&] {
        if (const auto status = access.status(); status != Status::Confirmed)
            return fail(status);
        if (!validItemId(upload.noteId))
            return fail(Status::ItemNotFound);
        QList<QByteArray> conditions;
        if (!upload.revision.isEmpty())
            conditions.append(upload.revision);
        if (const auto status = conditionalWriteStatus({upload.idempotencyKey}, conditions, false); status != Status::Confirmed)
            return fail(status);
        // The upload endpoint uses the declared size as its body limit.
        if (upload.size < 1)
            return fail(Status::InvalidRequest);
        if (upload.size > LibrarySource::maxResourceSize)
            return fail(Status::AttachmentTooLarge);
        const auto checked = [library = QPointer(&library), access, transfers = std::move(transfers), upload, fail, finish](LibrarySource::WriteResult note) {
            if (note.status != Status::Confirmed)
                return fail(note.status);
            if (const auto status = access.status(); status != Status::Confirmed)
                return fail(status);
            // The note checks of the upload core, in its order: the write grant, an editable note, then the revision.
            const auto client = access.authenticatedClient();
            if (!client || !client->grant || !client->grant->notesWrite)
                return fail(Status::PermissionDenied);
            if (!library || !library->activeSource())
                return fail(Status::LibraryChanged);
            // A retry after a lost response sends the original revision, which the first upload changed, and the note
            // can be read-only since then. When the journal holds a mutation under the key, the ticket skips the note
            // checks and keeps that revision. The upload core's journal then decides at the PUT: it replays the saved
            // result after its own access and link checks, or resumes the same upload with the note checks, and
            // refuses any other request for the key with idempotency_key_reused.
            const auto recorded = library->apiKeyRecorded(client->id, upload.idempotencyKey);
            if (!recorded.value_or(false)) {
                if (!library->activeSource()->editable(note.note))
                    return fail(Status::ReadOnly);
                if (LibrarySource::noteETag(note.note) != upload.revision)
                    return fail(recorded ? Status::StaleRevision : Status::BackendUnavailable);
            }
            const auto issue = [&upload](FaristolTransferTickets &tickets, const FaristolTransferTickets::Holder &holder) {
                return tickets.issueUpload(holder, upload);
            };
            const QJsonObject body{{u"method"_s, u"PUT"_s}, {u"idempotencyKey"_s, QString::fromLatin1(upload.idempotencyKey)}};
            finish(mcpTicketResult(access, transfers, body, u"uploadUrl"_s, u"/transfers/upload"_s, issue));
        };
        access.readNote(upload.noteId, checked);
    };
    process();
    return future;
}

HttpStatus mcpAdmission(Status status)
{
    switch (status) {
    case Status::Confirmed:
        return HttpStatus::Ok;
    case Status::AuthenticationRequired:
        return HttpStatus::Unauthorized;
    case Status::ItemNotFound:
        return HttpStatus::Forbidden;
    default:
        return HttpStatus::ServiceUnavailable;
    }
}

struct Candidate {
    QString id;
    bool notebook;

    QString position() const
    {
        return id + (notebook ? u'1' : u'0');
    }
};

// Each request holds its own continuation and walks only scoped candidates.
// The guarded reads check the current backend's paths and note readability.
class LibraryRead : public std::enable_shared_from_this<LibraryRead>
{
public:
    LibraryRead(QObject *context,
                LibraryOperations &library,
                FaristolApiAccess access,
                ReadRoute route,
                QString id,
                QString requestPath,
                ReadParameters parameters,
                QByteArray cursorKey,
                QDeadlineTimer deadline = QDeadlineTimer::Forever)
        : context(context)
        , library(&library)
        , access(std::move(access))
        , client(this->access.authenticatedClient())
        , route(route)
        , id(std::move(id))
        , requestPath(std::move(requestPath))
        , parameters(std::move(parameters))
        , cursorKey(std::move(cursorKey))
        , deadline(deadline)
        , notebooksRevision(library.notebooks()->revision())
        , notesRevision(library.notes()->revision())
    {
        promise.start();
    }

    QFuture<LibraryReadResult> start()
    {
        auto future = promise.future();
        const auto status = currentStatus();
        if (status != Status::Confirmed) {
            reject(status);
        } else if (route == ReadRoute::Note || route == ReadRoute::Notebook || route == ReadRoute::Contents || route == ReadRoute::Attachments) {
            if (!validItemId(id))
                reject(Status::ItemNotFound);
            else if (route == ReadRoute::Note || route == ReadRoute::Attachments)
                access.readNote(id, [self = shared_from_this()](LibrarySource::WriteResult result) {
                    if (self->route == ReadRoute::Attachments && result.status == Status::Confirmed) {
                        if (!result.note.contains(bodyKey))
                            self->reject(Status::ReadOnly);
                        else
                            self->startPage(result.note);
                    } else {
                        self->directRead(std::move(result), false);
                    }
                });
            else
                access.readNotebook(
                    id,
                    [self = shared_from_this()](LibrarySource::WriteResult result) {
                        if (self->route == ReadRoute::Contents && result.status == Status::Confirmed)
                            self->startPage();
                        else
                            self->directRead(std::move(result), true);
                    },
                    route == ReadRoute::Notebook);
        } else if (route == ReadRoute::Trash) {
            access.trashList([self = shared_from_this()](Status status, QVariantList candidates) {
                if (status != Status::Confirmed)
                    return self->reject(status);
                self->startTrash(std::move(candidates));
            });
        } else if (!scopeNotebook) {
            startPage();
        } else if (!validItemId(*scopeNotebook)) {
            reject(Status::ItemNotFound);
        } else {
            // As with Contents, a notebook the client cannot read is not found before the query parameters are checked.
            access.readNotebook(*scopeNotebook, [self = shared_from_this()](LibrarySource::WriteResult result) {
                if (result.status == Status::Confirmed)
                    self->startPage();
                else
                    self->directRead(std::move(result), true);
            });
        }
        return future;
    }

private:
    QPointer<QObject> context;
    QPointer<LibraryOperations> library;
    FaristolApiAccess access;
    std::optional<FaristolClientCredentials::Client> client;
    ReadRoute route;
    QString id;
    QString requestPath;
    ReadParameters parameters;
    QByteArray cursorKey;
    QDeadlineTimer deadline;
    int notebooksRevision;
    int notesRevision;
    QPromise<LibraryReadResult> promise;
    const QByteArray requestId = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    QHash<QString, QVariantMap> notebooks;
    QList<Candidate> candidates;
    qsizetype nextCandidate = 0;
    QString query;
    QString field = allFields;
    int limit = 50;
    // The updatedSince filter of the note listing, in UTC milliseconds.
    std::optional<qint64> updatedSince;
    // The notebookId filter of the note listing and search.
    const std::optional<QString> scopeNotebook = notebookFilter(route, parameters);
    QByteArray cursorContext;
    QString lastPosition;
    QJsonArray items;
    QMap<QString, QVariantMap> trashRows;
    QByteArray trashSnapshot;
    bool confirmingTrashPage = false;

    Status currentStatus() const
    {
        const auto status = access.status();
        if (status != Status::Confirmed)
            return status;
        if (deadline.hasExpired())
            return Status::BackendUnavailable;
        const auto latest = access.authenticatedClient();
        if (!client || !latest || latest->id != client->id)
            return Status::AuthenticationRequired;
        // A subtree grant can change without invalidating the token.
        if (!client->grant || !latest->grant || latest->grant->root != client->grant->root || latest->grant->library != client->grant->library)
            return Status::ItemNotFound;
        using Intersection = FaristolApiAccess::TrashIntersection;
        const auto intersection = route == ReadRoute::Contents                                     ? Intersection::Contents
            : route == ReadRoute::Roots                                                            ? Intersection::Roots
            : route == ReadRoute::Search || route == ReadRoute::Notes || route == ReadRoute::Trash ? Intersection::ScopedList
            : route == ReadRoute::Notebook                                                         ? Intersection::Notebook
                                                                                                   : Intersection::Note;
        if (const auto pending = access.checkPendingTrash(id, intersection); pending != Status::Confirmed)
            return pending;
        if (library->notebooks()->revision() != notebooksRevision || library->notes()->revision() != notesRevision)
            return Status::BackendUnavailable;
        return Status::Confirmed;
    }

    void finish(QJsonObject body, HttpStatus status = HttpStatus::Ok, const QByteArray &etag = {})
    {
        promise.addResult(LibraryReadResult{std::move(body), status, requestId, etag});
        promise.finish();
    }

    void error(HttpStatus status, const QString &code, const QString &message)
    {
        finish({{u"code"_s, code}, {u"message"_s, message}, {u"requestId"_s, QString::fromLatin1(requestId)}}, status);
    }

    void reject(Status status)
    {
        switch (status) {
        case Status::WriteUnconfirmed:
            return error(HttpStatus::ServiceUnavailable, u"write_unconfirmed"_s, u"Faristol has an unfinished state change for this request."_s);
        case Status::AuthenticationRequired:
            return error(HttpStatus::Unauthorized, u"invalid_token"_s, u"A valid bearer token is required."_s);
        case Status::ReadOnly:
            return error(HttpStatus::Forbidden, u"content_restricted"_s, u"This note's body cannot be read."_s);
        case Status::PermissionDenied:
            return error(HttpStatus::Forbidden, u"permission_denied"_s, u"The client cannot read this item."_s);
        case Status::ItemNotFound:
            return error(HttpStatus::NotFound, u"not_found"_s, u"The item is unavailable."_s);
        case Status::BackendSignInRequired:
            return error(HttpStatus::ServiceUnavailable, backendSignInCode, backendSignInMessage);
        default:
            return error(HttpStatus::ServiceUnavailable, u"backend_unavailable"_s, u"The selected library cannot service this request."_s);
        }
    }

    void loadNotebooks()
    {
        notebooks = notebookCatalog(access);
    }

    QJsonObject project(const QVariantMap &row, bool notebook) const
    {
        return projectItem(*library, notebooks, row, notebook);
    }

    void directRead(LibrarySource::WriteResult result, bool notebook)
    {
        if (!context)
            return;
        const auto status = currentStatus();
        if (status != Status::Confirmed)
            return reject(status);
        if (result.status != Status::Confirmed)
            return reject(result.status);
        if (!notebook && !result.note.contains(bodyKey))
            return reject(Status::ReadOnly);

        loadNotebooks();
        if (notebook)
            notebooks.insert(id, result.note);
        auto item = project(result.note, notebook);
        if (!notebook)
            item.insert(bodyKey, result.note.value(bodyKey).toString());
        finish(std::move(item), HttpStatus::Ok, notebook ? result.etag : LibrarySource::noteETag(result.note));
    }

    QByteArray cursorSignature(QByteArrayView position) const
    {
        QMessageAuthenticationCode signature(QCryptographicHash::Sha256, cursorKey);
        signature.addData(cursorContext);
        signature.addData(position);
        return signature.result();
    }

    bool parseCursor(const QString &cursor)
    {
        // 32 hex digits, one kind marker and a SHA-256 MAC.
        if (cursor.size() != 87)
            return false;
        const auto decoded = QByteArray::fromBase64Encoding(cursor.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded || decoded.decoded.size() != 65)
            return false;
        const auto position = decoded.decoded.first(33);
        const auto signature = cursorSignature(position);
        if (CRYPTO_memcmp(signature.constData(), decoded.decoded.constData() + position.size(), signature.size()) != 0)
            return false;
        lastPosition = QString::fromLatin1(position);
        return true;
    }

    bool acceptsParameter(const QString &name) const
    {
        if (name == u"limit"_s || name == u"cursor"_s)
            return true;
        if (route == ReadRoute::Search)
            return name == u"q"_s || name == u"field"_s || name == u"notebookId"_s;
        if (route == ReadRoute::Notes)
            return name == u"updatedSince"_s || name == u"notebookId"_s;
        return false;
    }

    // The notebookId filter of a route that accepts it. A repeated filter stays unset, so parsePage() rejects it
    // with the other repeated parameters.
    static std::optional<QString> notebookFilter(ReadRoute route, const ReadParameters &parameters)
    {
        std::optional<QString> filter;
        if (route != ReadRoute::Notes && route != ReadRoute::Search)
            return filter;
        for (const auto &[name, value] : parameters) {
            if (name != u"notebookId"_s)
                continue;
            if (filter)
                return std::nullopt;
            filter = value;
        }
        return filter;
    }

    bool parsePage(const QVariantMap &attachmentNote)
    {
        QHash<QString, QString> values;
        for (const auto &[name, value] : parameters) {
            if (values.contains(name) || !acceptsParameter(name)) {
                error(HttpStatus::BadRequest, u"invalid_request"_s, u"The query parameters are invalid."_s);
                return false;
            }
            values.insert(name, value);
        }
        bool numeric = true;
        if (values.contains(u"limit"_s))
            limit = values.value(u"limit"_s).toInt(&numeric);
        query = values.value(u"q"_s).trimmed();
        field = values.value(u"field"_s, allFields);
        const bool filtersUpdates = values.contains(u"updatedSince"_s);
        if (filtersUpdates)
            updatedSince = rfc3339Milliseconds(values.value(u"updatedSince"_s));
        if (!numeric || limit < 1 || limit > 100 || (filtersUpdates && !updatedSince)
            || (route == ReadRoute::Search
                && (query.isEmpty() || query.toUcs4().size() > 256
                    || (field != allFields && field != notebookTitle && field != noteTitle && field != noteBody)))) {
            error(HttpStatus::BadRequest, u"invalid_request"_s, u"The query parameters are invalid."_s);
            return false;
        }
        QJsonArray cursorFields{requestPath,
                                client->id,
                                QString::fromLatin1(client->grant->library.toBase64()),
                                client->grant->root,
                                QString::number(library->mutationLibraryId()),
                                query,
                                field,
                                limit};
        // A cursor continues only the filters it was issued for. Null stands for no filter, a string for the bound.
        if (route == ReadRoute::Notes)
            cursorFields.append(updatedSince ? QJsonValue(QString::number(*updatedSince)) : QJsonValue(QJsonValue::Null));
        if (route == ReadRoute::Notes || route == ReadRoute::Search)
            cursorFields.append(scopeNotebook ? QJsonValue(*scopeNotebook) : QJsonValue(QJsonValue::Null));
        cursorContext = QJsonDocument(cursorFields).toJson(QJsonDocument::Compact);
        if (route == ReadRoute::Attachments)
            cursorContext.append(LibrarySource::noteETag(attachmentNote));
        if (route == ReadRoute::Trash)
            cursorContext.append(trashSnapshot);
        if (values.contains(u"cursor"_s) && !parseCursor(values.value(u"cursor"_s))) {
            error(HttpStatus::BadRequest, u"invalid_cursor"_s, u"Start again from the first page."_s);
            return false;
        }
        return true;
    }

    bool matches(const QString &selected) const
    {
        return field == allFields || field == selected;
    }

    // Whether a notebook or note row is inside the route's filters. startPage() applies it to the catalog rows, and
    // collect() applies it again to the fresh read, so a change between the two is not emitted.
    bool inScope(const QVariantMap &row, bool notebook) const
    {
        if (scopeNotebook && !access.withinNotebook(*scopeNotebook, row, notebook))
            return false;
        if (route == ReadRoute::Contents)
            return row.value(parentKey).toString() == id;
        if (route == ReadRoute::Notes)
            return !updatedSince || row.value(u"updated_time"_s).toLongLong() >= *updatedSince;
        return true;
    }

    static QMap<QString, QVariantMap> orderedTrash(const QVariantList &rows)
    {
        QMap<QString, QVariantMap> ordered;
        for (const auto &value : rows) {
            const auto row = value.toMap();
            const Candidate candidate{row.value(idKey).toString(), row.value(u"notebook"_s).toBool()};
            ordered.insert(candidate.position(), row);
        }
        return ordered;
    }

    void startTrash(QVariantList rows)
    {
        if (!context)
            return;
        if (const auto status = currentStatus(); status != Status::Confirmed)
            return reject(status);
        trashRows = orderedTrash(rows);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        for (const auto &row : std::as_const(trashRows))
            hash.addData(QJsonDocument::fromVariant(row).toJson(QJsonDocument::Compact));
        trashSnapshot = hash.result();
        if (!parsePage({}))
            return;
        for (auto it = trashRows.upperBound(lastPosition); it != trashRows.cend(); ++it)
            candidates.append({it->value(idKey).toString(), it->value(u"notebook"_s).toBool()});
        advance();
    }

    QJsonObject trashItem(const Candidate &candidate, const QVariantMap &row, const QByteArray &etag) const
    {
        const auto summary = trashRows.value(candidate.position());
        const auto stamp = row.value(u"deleted_time"_s).toLongLong();
        if (row.value(idKey).toString() != candidate.id || stamp <= 0 || stamp != summary.value(u"deleted_time"_s).toLongLong()
            || row.value(parentKey).toString() != summary.value(parentKey).toString())
            return {};
        const auto projection = summary.value(u"projection"_s).toMap();
        const auto parent = projection.value(u"parent"_s).toString();
        return {{u"kind"_s, candidate.notebook ? u"notebook"_s : u"note"_s},
                {idKey, candidate.id},
                {titleKey, row.value(titleKey).toString()},
                {u"originalParentId"_s, parent.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(parent)},
                {u"path"_s, QJsonObject::fromVariantMap(projection.value(u"path"_s).toMap())},
                {u"trashedAt"_s, QDateTime::fromMSecsSinceEpoch(stamp, QTimeZone::UTC).toString(Qt::ISODateWithMs)},
                {u"etag"_s, QString::fromLatin1(etag.isEmpty() ? LibrarySource::noteETag(row) : etag)}};
    }

    void startPage(const QVariantMap &attachmentNote = {})
    {
        if (!context)
            return;
        const auto status = currentStatus();
        if (status != Status::Confirmed)
            return reject(status);
        if (!parsePage(attachmentNote))
            return;
        if (route == ReadRoute::Attachments) {
            for (const auto &resource : FaristolResourceLinks::ids(attachmentNote))
                candidates.append({resource, false});
        } else {
            // The note listing has no notebook items, but its note paths use the catalog.
            loadNotebooks();
            if (route != ReadRoute::Notes) {
                for (auto it = notebooks.cbegin(); it != notebooks.cend(); ++it) {
                    if (route == ReadRoute::Search ? matches(notebookTitle) && inScope(it.value(), true) : it.value().value(parentKey).toString() == id)
                        candidates.append({it.key(), true});
                }
            }
            if (route == ReadRoute::Contents || route == ReadRoute::Notes || (route == ReadRoute::Search && (matches(noteTitle) || matches(noteBody)))) {
                for (const auto &value : access.noteSummaries()) {
                    const auto row = value.toMap();
                    if (inScope(row, false))
                        candidates.append({row.value(idKey).toString(), false});
                }
            }
        }
        std::sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
            return a.position() < b.position();
        });
        nextCandidate = std::upper_bound(candidates.cbegin(),
                                         candidates.cend(),
                                         lastPosition,
                                         [](const QString &position, const Candidate &item) {
                                             return position < item.position();
                                         })
            - candidates.cbegin();
        advance();
    }

    void advance()
    {
        if (!context)
            return;
        const auto status = currentStatus();
        if (status != Status::Confirmed)
            return reject(status);
        if (nextCandidate == candidates.size())
            return page(false);
        const auto candidate = candidates.at(nextCandidate++);
        auto collected = [self = shared_from_this(), candidate](LibrarySource::WriteResult result) {
            self->collect(candidate, std::move(result));
        };
        if (route == ReadRoute::Attachments)
            access.readAttachment(id, candidate.id, false, [collected](Status status, QVariantMap metadata, std::unique_ptr<QFile>) {
                collected({status, std::move(metadata), {}});
            });
        else if (route == ReadRoute::Trash)
            access.readTrashEntry(candidate.notebook, candidate.id, client->grant->root, std::move(collected));
        else if (candidate.notebook)
            access.readNotebook(candidate.id, std::move(collected));
        else
            access.readNote(candidate.id, std::move(collected));
    }

    void collect(const Candidate &candidate, LibrarySource::WriteResult result)
    {
        if (!context)
            return;
        const auto status = currentStatus();
        if (status != Status::Confirmed)
            return reject(status);
        if (result.status != Status::Confirmed && result.status != Status::ItemNotFound)
            return reject(result.status);
        if (route == ReadRoute::Trash && result.status != Status::Confirmed)
            return reject(Status::BackendUnavailable);
        if (result.status == Status::Confirmed && inScope(result.note, candidate.notebook)) {
            const auto item = route == ReadRoute::Attachments ? projectAttachment(id, result.note)
                : route == ReadRoute::Search                  ? searchHit(result.note, candidate.notebook)
                : route == ReadRoute::Trash                   ? trashItem(candidate, result.note, result.etag)
                                                              : project(result.note, candidate.notebook);
            if (route == ReadRoute::Trash && item.isEmpty())
                return reject(Status::BackendUnavailable);
            if (!item.isEmpty()) {
                // Verify one more visible match before offering a continuation.
                if (items.size() == limit)
                    return page(true);
                items.append(item);
                lastPosition = candidate.position();
            }
        }
        QTimer::singleShot(0, context, [self = shared_from_this()] {
            self->advance();
        });
    }

    QJsonObject searchHit(const QVariantMap &row, bool notebook) const
    {
        QJsonArray fields;
        const auto titleField = notebook ? notebookTitle : noteTitle;
        if (matches(titleField) && row.value(titleKey).toString().contains(query, Qt::CaseInsensitive))
            fields.append(titleField);
        const auto body = row.value(bodyKey).toString();
        const bool bodyMatch = !notebook && matches(noteBody) && body.contains(query, Qt::CaseInsensitive);
        if (bodyMatch)
            fields.append(noteBody);
        if (fields.isEmpty())
            return {};
        QJsonObject hit{{u"item"_s, project(row, notebook)}, {u"matchedFields"_s, fields}};
        if (bodyMatch && items.size() < limit) {
            const auto excerpt = library->searchIndex()->bodyMatchExcerpt(query, body, row.value(u"markup_language"_s, 1).toInt());
            if (!excerpt.isEmpty())
                hit.insert(u"excerpt"_s, excerpt);
        }
        return hit;
    }

    void page(bool more)
    {
        if (route == ReadRoute::Trash && !confirmingTrashPage) {
            confirmingTrashPage = true;
            access.trashList([self = shared_from_this(), more](Status status, QVariantList rows) {
                if (!self->context)
                    return;
                if (status == Status::Confirmed)
                    status = self->currentStatus();
                if (status != Status::Confirmed)
                    return self->reject(status);
                if (orderedTrash(rows) != self->trashRows)
                    return self->reject(Status::BackendUnavailable);
                self->page(more);
            });
            return;
        }
        QJsonValue cursor(QJsonValue::Null);
        if (more) {
            const auto position = lastPosition.toLatin1();
            const QByteArray signedPosition = position + cursorSignature(position);
            cursor = QString::fromLatin1(signedPosition.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
        }
        finish({{u"items"_s, items}, {u"nextCursor"_s, cursor}});
    }
};

// The transfer ticket store of an MCP listener. now is the OAuth clock, so tickets and authorization codes
// expire on the same time source.
std::shared_ptr<FaristolTransferTickets> transferTicketStore(LibraryOperations &library,
                                                             FaristolClientCredentials &credentials,
                                                             const std::shared_ptr<FaristolMcpOAuth> &oauth,
                                                             FaristolTransferTickets::Clock::time_point (*now)())
{
    using Client = FaristolClientCredentials::Client;
    FaristolTransferTickets::ApprovedClient approved;
    if (oauth) {
        // A public client's tickets end with its OAuth session.
        approved = [session = std::weak_ptr(oauth)](const Client &issued) -> std::optional<Client> {
            const auto current = session.lock();
            return current ? current->publicClient(issued.id) : std::nullopt;
        };
    } else {
        // The fixture callers have no session to end. They keep the grant they had at issue.
        approved = [](const Client &issued) {
            return std::optional(issued);
        };
    }
    auto tickets = std::make_shared<FaristolTransferTickets>(library, credentials, std::move(approved), now);
    if (oauth) {
        oauth->setClientEnded([store = std::weak_ptr(tickets)](const QString &id) {
            if (const auto current = store.lock())
                current->dropApproved(id);
        });
    }
    return tickets;
}
} // namespace

FaristolServer::FaristolServer(LibraryOperations &library, Listener &listener, FaristolListenerSettings settings, FaristolServerPaths paths)
    : library(library)
    , listener(listener)
    , settings(std::move(settings))
    , paths(std::move(paths))
    , credentials(this->paths.credentials)
{
}

FaristolServer::~FaristolServer()
{
    stop();
}

QString FaristolServer::start()
{
    return start(settings);
}

QString FaristolServer::start(const FaristolListenerSettings &settings)
{
    if (running)
        return {};
    const auto error = listener.start(library, credentials, settings, paths);
    running = error.isEmpty();
    return error;
}

void FaristolServer::stop()
{
    if (running) {
        running = false;
        listener.stop();
        credentials.clearTokens();
    }
}

bool FaristolServer::isRunning() const
{
    return running;
}

FaristolClientCredentials &FaristolServer::clientCredentials()
{
    return credentials;
}

FaristolApiAccess FaristolServer::requestAccess(const QHttpHeaders &headers)
{
    return FaristolApiAccess(library, credentials, headers);
}

QVariantMap FaristolServer::createScopedClient(const QString &name, const QString &notebookId, QString &error)
{
    const auto *source = library.activeSource();
    if (!source || !library.apiMetadataReady() || !library.notebooks()->has(notebookId)) {
        error = QCoreApplication::translate("FaristolServer", "Select an available notebook for the client.");
        return {};
    }
    return credentials.createClient(name, {source->mutationIdentity(), notebookId}, error);
}

FaristolHttpsListener::FaristolHttpsListener(MutationSink mutationSink)
    : FaristolHttpsListener(std::move(mutationSink), McpClientResolver{})
{
}

FaristolHttpsListener::FaristolHttpsListener(MutationSink mutationSink, McpClientResolver fixtureMcpClient)
    : mutationSink(std::move(mutationSink))
    , fixtureMcpClient(std::move(fixtureMcpClient))
{
}
FaristolHttpsListener::FaristolHttpsListener(MutationSink mutationSink, FaristolMcpOAuth::Configuration oauthConfiguration)
    : mutationSink(std::move(mutationSink))
    , oauthConfiguration(std::move(oauthConfiguration))
{
}

FaristolHttpsListener::~FaristolHttpsListener() = default;

QString FaristolHttpsListener::start(LibraryOperations &library,
                                     FaristolClientCredentials &credentials,
                                     const FaristolListenerSettings &settings,
                                     const FaristolServerPaths &paths)
{
    if (httpServer)
        return {};

    const auto &address = settings.address;
    if (address.isNull() || address == QHostAddress::Any || address == QHostAddress::AnyIPv4 || address == QHostAddress::AnyIPv6 || address.isMulticast()
        || address.isBroadcast()) {
        return QCoreApplication::translate("FaristolServer", "Select a specific local address for the HTTPS listener.");
    }
    if (!QSslSocket::supportsSsl())
        return QCoreApplication::translate("FaristolServer", "HTTPS is unavailable. Check that the Qt TLS backend is installed.");
    static const auto filterInstalled = [] {
        previousLogFilter.store(QLoggingCategory::installFilter(filterHttpLogs));
        return true;
    }();
    Q_UNUSED(filterInstalled);
    auto http = std::make_unique<QHttpServer>();
    auto socket = std::make_unique<FaristolAttachmentIngress>();
    auto *const ingress = socket.get();
    auto *const context = http.get();
    const auto read = [context, &library, &credentials, cursorKey = newCursorKey()](ReadRoute route, const QHttpServerRequest &request, QString id = {}) {
        FaristolApiAccess access(library, credentials, request.headers());
        const auto url = request.url();
        // Keep query form decoding at the REST boundary. MCP receives literal JSON strings.
        const QUrlQuery query(QString(url.query(QUrl::FullyEncoded)).replace(u'+', u"%20"_s));
        return std::make_shared<LibraryRead>(context,
                                             library,
                                             std::move(access),
                                             route,
                                             std::move(id),
                                             url.path(),
                                             query.queryItems(QUrl::FullyDecoded),
                                             cursorKey)
            ->start()
            .then([](LibraryReadResult result) {
                return apiResponse(std::move(result.body), result.requestId, result.status, result.etag);
            });
    };
    const auto get = QHttpServerRequest::Method::Get;
    const auto download = [&library,
                           &credentials](const QString &note, const QString &resource, const QHttpServerRequest &request, QHttpServerResponder &responder) {
        downloadAttachment(FaristolApiAccess(library, credentials, request.headers()), note, resource, request.url().hasQuery(), std::move(responder));
    };
    if (!http->route(u"/v1/notebooks"_s,
                     get,
                     context,
                     [read](const QHttpServerRequest &request) {
                         return read(ReadRoute::Roots, request);
                     })
        || !http->route(u"/v1/notebooks/<arg>"_s,
                        get,
                        context,
                        [read](const QString &id, const QHttpServerRequest &request) {
                            return read(ReadRoute::Notebook, request, id);
                        })
        || !http->route(u"/v1/notebooks/<arg>/contents"_s,
                        get,
                        context,
                        [read](const QString &id, const QHttpServerRequest &request) {
                            return read(ReadRoute::Contents, request, id);
                        })
        || !http->route(u"/v1/notes/<arg>"_s,
                        get,
                        context,
                        [read](const QString &id, const QHttpServerRequest &request) {
                            return read(ReadRoute::Note, request, id);
                        })
        || !http->route(u"/v1/notes/<arg>/attachments"_s,
                        get,
                        context,
                        [read](const QString &id, const QHttpServerRequest &request) {
                            return read(ReadRoute::Attachments, request, id);
                        })
        || !http->route(u"/v1/notes/<arg>/attachments/<arg>"_s, get, context, download)
        || !http->route(u"/v1/notes"_s,
                        get,
                        context,
                        [read](const QHttpServerRequest &request) {
                            return read(ReadRoute::Notes, request);
                        })
        || !http->route(u"/v1/search"_s,
                        get,
                        context,
                        [read](const QHttpServerRequest &request) {
                            return read(ReadRoute::Search, request);
                        })
        || !http->route(u"/v1/trash"_s,
                        get,
                        context,
                        [read](const QHttpServerRequest &request) {
                            return read(ReadRoute::Trash, request);
                        })
        || !http->route(u"/v1/openapi.yaml"_s, get, context, [&library, &credentials](const QHttpServerRequest &request) {
               return openApiContract(FaristolApiAccess(library, credentials, request.headers()));
           })) {
        return QCoreApplication::translate("FaristolServer", "Could not register the HTTPS library read endpoints.");
    }
    const auto write =
        [&library, &credentials, sink = mutationSink](const QHttpServerRequest &request, bool notebook, std::optional<QString> id = std::nullopt) {
            const FaristolApiAccess access(library, credentials, request.headers());
            return mutateItem(library, access, access.clientId, sink, request, notebook, std::move(id));
        };
    const auto trash = [&library, &credentials, sink = mutationSink](bool notebook, bool restore) {
        return [&library, &credentials, sink, notebook, restore](const QString &id, const QHttpServerRequest &request) {
            const FaristolApiAccess access(library, credentials, request.headers());
            return mutateTrash(access, access.clientId, sink, request, id, notebook, restore);
        };
    };
    const auto post = QHttpServerRequest::Method::Post;
    if (!http->route(u"/v1/notes/<arg>/trash"_s, post, context, trash(false, false))
        || !http->route(u"/v1/notes/<arg>/restore"_s, post, context, trash(false, true))
        || !http->route(u"/v1/notebooks/<arg>/trash"_s, post, context, trash(true, false))
        || !http->route(u"/v1/notebooks/<arg>/restore"_s, post, context, trash(true, true))) {
        return QCoreApplication::translate("FaristolServer", "Could not register the HTTPS trash endpoints.");
    }
    const auto writeAttachment =
        [&library, &credentials, sink = mutationSink, ingress](const QString &note, const QString &resource, const QHttpServerRequest &request) {
            const FaristolApiAccess access(library, credentials, request.headers());
            auto upload = resource.isEmpty() ? ingress->takeUpload(request.remoteAddress(), request.remotePort()) : FaristolAttachmentIngress::Upload{};
            return mutateAttachment(library, access, access.clientId, sink, request, note, resource, std::move(upload));
        };
    if (!http->route(u"/v1/notes"_s,
                     QHttpServerRequest::Method::Post,
                     context,
                     [write](const QHttpServerRequest &request) {
                         return write(request, false);
                     })
        || !http->route(u"/v1/notes/<arg>"_s,
                        QHttpServerRequest::Method::Patch,
                        context,
                        [write](const QString &id, const QHttpServerRequest &request) {
                            return write(request, false, id);
                        })
        || !http->route(u"/v1/notes/<arg>/attachments"_s,
                        QHttpServerRequest::Method::Post,
                        context,
                        [writeAttachment](const QString &note, const QHttpServerRequest &request) {
                            return writeAttachment(note, {}, request);
                        })
        || !http->route(u"/v1/notes/<arg>/attachments/<arg>"_s, QHttpServerRequest::Method::Delete, context, writeAttachment)
        || !http->route(u"/v1/notebooks"_s,
                        QHttpServerRequest::Method::Post,
                        context,
                        [write](const QHttpServerRequest &request) {
                            return write(request, true);
                        })
        || !http->route(u"/v1/notebooks/<arg>"_s, QHttpServerRequest::Method::Patch, context, [write](const QString &id, const QHttpServerRequest &request) {
               return write(request, true, id);
           })) {
        return QCoreApplication::translate("FaristolServer", "Could not register the HTTPS write endpoints.");
    }
    socket->setProxy(QNetworkProxy::NoProxy);
    const auto url = httpsUrl(address, settings.port).toDisplayString();
    if (!socket->listen(address, settings.port)) {
        if (socket->serverError() == QAbstractSocket::AddressInUseError)
            return QCoreApplication::translate("FaristolServer",
                                               "Cannot listen on %1. Choose a different port "
                                               "or stop the service using it.")
                .arg(url);
        return QCoreApplication::translate("FaristolServer",
                                           "Cannot listen on %1. Check that the address is "
                                           "available on this device. %2")
            .arg(url, socket->errorString());
    }
    const bool servesMcp = oauthConfiguration || fixtureMcpClient;
    const auto origin = httpsUrl(socket->serverAddress(), socket->serverPort());
    // Registered clients can request a /mcp-bound token only from a listener that serves MCP.
    const auto resource = servesMcp ? FaristolMcpOAuth::resourceUrl(origin) : QUrl();
    if (!http->route(QStringLiteral("/oauth/token"), QHttpServerRequest::Method::Post, context, [&credentials, resource](const QHttpServerRequest &request) {
            return credentials.exchange(request, resource);
        })) {
        return QCoreApplication::translate("FaristolServer", "Could not register the HTTPS token endpoint.");
    }
    std::shared_ptr<FaristolMcpOAuth> oauth;
    std::shared_ptr<FaristolTransferTickets> tickets;
    if (servesMcp) {
        if (oauthConfiguration) {
            if (!FaristolMcpOAuth::valid(*oauthConfiguration))
                return QCoreApplication::translate("FaristolServer", "The local MCP client registration is incomplete.");
            // Registered clients sign in on every address. The public client has no secret and its code
            // goes to whoever sent the request, so FaristolMcpOAuth serves it only on loopback.
            oauth = std::make_shared<FaristolMcpOAuth>(origin, *oauthConfiguration, credentials, isLoopback(address));
            oauth->setEnabled(*mcpEnabled);
            if (!FaristolMcpOAuth::registerRoutes(*http, oauth))
                return QCoreApplication::translate("FaristolServer", "Could not register the HTTPS MCP authorization endpoints.");
        }
        const auto ticketClock = oauthConfiguration ? oauthConfiguration->now : FaristolTransferTickets::Clock::now;
        tickets = transferTicketStore(library, credentials, oauth, ticketClock);
        // The transfer endpoints take a ticket and nothing else: no bearer token, and no charge to the MCP budgets.
        // The ingress consumes an upload ticket before it stages any body byte.
        ingress->setUploadTickets([tickets](const QByteArrayList &values) {
            return tickets->consumeUploadHeader(values);
        });
        if (!http->route(u"/transfers/upload"_s,
                         QHttpServerRequest::Method::Put,
                         context,
                         [ingress, sink = mutationSink](const QHttpServerRequest &request) {
                             return uploadTransfer(sink, request.url().hasQuery(), ingress->takeUpload(request.remoteAddress(), request.remotePort()));
                         })
            || !http->route(u"/transfers/download"_s, get, context, [tickets](const QHttpServerRequest &request, QHttpServerResponder &responder) {
                   downloadTransfer(*tickets, request, std::move(responder));
               })) {
            return QCoreApplication::translate("FaristolServer", "Could not register the HTTPS transfer endpoints.");
        }
        const std::shared_ptr<const bool> enabled = mcpEnabled;
        const auto flow = oauth ? oauth->flow() : FaristolMcpOAuth::Flow::ClientCredentials;
        if (!FaristolMcpOAuth::registerMetadataRoutes(*http, origin, flow, enabled))
            return QCoreApplication::translate("FaristolServer", "Could not register the HTTPS MCP metadata endpoints.");
        const McpClientResolver approved = oauth ? McpClientResolver([oauth](const QHttpHeaders &headers) {
            return oauth->authenticatedClient(headers);
        })
                                                 : fixtureMcpClient;
        // Public-client (or fixture) callers first, then registered clients with a /mcp-bound token from
        // client_credentials or the authorization code flow. A transfer ticket keeps which of the two it was.
        const auto resolveHolder =
            [approved, credentials = QPointer(&credentials), resource](const QHttpHeaders &headers) -> std::optional<FaristolTransferTickets::Holder> {
            if (auto client = approved ? approved(headers) : std::nullopt)
                return FaristolTransferTickets::Holder{std::move(*client), false};
            if (auto client = credentials ? credentials->authenticatedClient(headers, resource) : std::nullopt)
                return FaristolTransferTickets::Holder{std::move(*client), true};
            return std::nullopt;
        };
        const auto readBudget = std::make_shared<McpBudget>(mcpReadBudget());
        const auto writeBudget = std::make_shared<McpBudget>(mcpWriteBudget());
        if (!http->route(u"/mcp"_s,
                         context,
                         [origin,
                          enabled,
                          resolveHolder,
                          tickets,
                          ticketClock,
                          &library,
                          context,
                          cursorKey = newCursorKey(),
                          readBudget,
                          writeBudget,
                          sink = mutationSink](const QHttpServerRequest &request) {
                             if (!*enabled)
                                 return QtFuture::makeReadyValueFuture(Response(HttpStatus::NotFound));
                             const auto headers = request.headers();
                             if (const auto status = faristolMcpHostStatus(headers, origin); status != HttpStatus::Ok)
                                 return QtFuture::makeReadyValueFuture(Response(status));

                             FaristolApiAccess access(library, [resolveHolder, headers]() -> std::optional<FaristolClientCredentials::Client> {
                                 auto holder = resolveHolder(headers);
                                 return holder ? std::optional(std::move(holder->client)) : std::nullopt;
                             });
                             const auto admission = mcpAdmission(access.status());
                             const auto challenge = FaristolMcpOAuth::challenge(origin, headers.contains(Header::Authorization));
                             // The resolvers already narrow the grant to the token scope. An absent client gets no write tools.
                             const auto client = access.authenticatedClient();
                             const auto grant = client ? client->grant : std::nullopt;
                             const FaristolMcpGrants grants{grant && grant->notesWrite, grant && grant->notebooksWrite};
                             // handleFaristolMcp calls this at most once, before it returns.
                             const auto callTool = [&](FaristolMcpRequest call) -> QFuture<FaristolMcpResult> {
                                 if (call.operation == FaristolMcpOperation::ReadAttachment || call.operation == FaristolMcpOperation::CreateAttachmentUpload) {
                                     const bool upload = call.operation == FaristolMcpOperation::CreateAttachmentUpload;
                                     auto slot = admitMcpCall(upload ? writeBudget : readBudget);
                                     if (!slot)
                                         return mcpBusy();
                                     McpTransfers transfers{
                                         tickets,
                                         origin,
                                         ticketClock,
                                         [enabled, resolveHolder, headers, clientId = access.clientId]() -> std::optional<FaristolTransferTickets::Holder> {
                                             // Turning MCP off clears the store. A call that finishes later gets no ticket.
                                             auto holder = *enabled ? resolveHolder(headers) : std::nullopt;
                                             return holder && holder->client.id == clientId ? holder : std::nullopt;
                                         }};
                                     auto result = upload ? createMcpUpload(library, access, std::move(transfers), std::move(call))
                                                          : readMcpAttachment(access, std::move(transfers), call.id, call.resourceId);
                                     return result.then([slot](FaristolMcpResult reply) mutable {
                                         slot.reset();
                                         return reply;
                                     });
                                 }
                                 const auto route = readRoute(call.operation);
                                 if (!route) {
                                     auto slot = admitMcpCall(writeBudget);
                                     if (!slot)
                                         return mcpBusy();
                                     return writeMcpTool(library, access, access.clientId, sink, std::move(call)).then([slot](WriteOutcome outcome) mutable {
                                         slot.reset();
                                         return mcpResult(std::move(outcome.body), outcome.status, outcome.etag, true);
                                     });
                                 }
                                 auto slot = admitMcpCall(readBudget);
                                 if (!slot)
                                     return mcpBusy();
                                 const bool withRevision = *route == ReadRoute::Note || *route == ReadRoute::Notebook;
                                 // Scope the cursor to both the operation and its target notebook.
                                 const QString path = QString::number(int(call.operation)) + u'/' + call.id;
                                 return std::make_shared<LibraryRead>(context,
                                                                      library,
                                                                      std::move(access),
                                                                      *route,
                                                                      std::move(call.id),
                                                                      path,
                                                                      std::move(call.parameters),
                                                                      cursorKey,
                                                                      QDeadlineTimer(30'000))
                                     ->start()
                                     .then([slot, withRevision](LibraryReadResult result) mutable {
                                         slot.reset();
                                         return mcpResult(std::move(result.body), result.status, result.etag, withRevision);
                                     });
                             };
                             return handleFaristolMcp(request, admission, challenge, grants, callTool);
                         })) {
            return QCoreApplication::translate("FaristolServer", "Could not register the HTTPS MCP endpoint.");
        }
    }
    // Reserve the address before replacing its certificate. No connections are
    // handed to the HTTP server until TLS has been configured and the socket has
    // been bound.
    auto tls = settings.tls;
    if (const auto error = configureFaristolTls(address, paths, tls); !error.isEmpty())
        return error;
    // The ingress adapter frames HTTP/1 requests. Advertise the same protocol to TLS clients.
    tls.setAllowedNextProtocols({QByteArrayLiteral("http/1.1")});
    socket->setSslConfiguration(tls);
    if (!http->bind(socket.get()))
        return QCoreApplication::translate("FaristolServer", "Could not attach the HTTP server to %1.").arg(url);
    // QHttpServer takes ownership of the bound QSslServer and its connections.
    socket.release();
    mcpOAuth = std::move(oauth);
    transferTickets = std::move(tickets);
    mcpResource = resource;
    httpServer = std::move(http);
    return {};
}

void FaristolHttpsListener::stop()
{
    // Tickets never outlive the listener that issued them.
    if (transferTickets)
        transferTickets->clear();
    if (mcpOAuth)
        mcpOAuth->revoke();
    httpServer.reset();
    mcpOAuth.reset();
    transferTickets.reset();
    mcpResource.clear();
}

QUrl FaristolHttpsListener::listeningUrl() const
{
    if (!httpServer)
        return {};
    const auto *socket = httpServer->servers().constFirst();
    return httpsUrl(socket->serverAddress(), socket->serverPort());
}

QUrl FaristolHttpsListener::mcpUrl() const
{
    return *mcpEnabled ? mcpResource : QUrl();
}

void FaristolHttpsListener::setMcpEnabled(bool enabled)
{
    *mcpEnabled = enabled;
    // Only MCP tool calls issue tickets, so turning MCP off ends all of them.
    if (!enabled && transferTickets)
        transferTickets->clear();
    if (mcpOAuth)
        mcpOAuth->setEnabled(enabled);
}

QJsonObject FaristolHttpsListener::connectionSettings() const
{
    if (!httpServer)
        return {};
    const auto *socket = static_cast<const QSslServer *>(httpServer->servers().constFirst());
    const auto certificate = socket->sslConfiguration().localCertificate();
    return {{QStringLiteral("url"), listeningUrl().toString(QUrl::FullyEncoded)}, {QStringLiteral("certificate"), QString::fromLatin1(certificate.toPem())}};
}
