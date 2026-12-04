#include "ApiCreateJournal.h"
#include "LibraryOperations.h"
#include <QCborValue>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QUuid>

using namespace Qt::StringLiterals;

namespace
{
using Kind = LibrarySource::CreateKind;
using Status = LibrarySource::WriteStatus;

QByteArray digest(QByteArrayView data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

QByteArray fingerprint(const LibraryOperations::ApiCreateRequest &request)
{
    // The operation identifies the POST route. Target includes its path or parent argument.
    // Hash the file bytes separately so the multipart encoding never enters the comparison.
    const QVariantList
        arguments{int(request.kind), request.target, request.title, request.markdown, request.ifMatch, request.mediaType, digest(request.fileBytes)};
    return digest(QCborValue::fromVariant(arguments).toCbor());
}

QString attachmentName(QString filename)
{
    filename.replace(u'\\', u'/');
    return filename.section(u'/', -1);
}

QString attachmentBody(const QString &body, const QString &filename, const QString &id)
{
    auto label = filename.toHtmlEscaped();
    label.replace(u'\\', u"&#92;"_s).replace(u'[', u"&#91;"_s).replace(u']', u"&#93;"_s);
    label.replace(u'`', u"&#96;"_s).replace(u'*', u"&#42;"_s).replace(u'_', u"&#95;"_s);
    const QString link = u"["_s + label + u"](:/"_s + id + u')';
    return body.isEmpty() ? link : body + u"\n\n"_s + link;
}

bool hasAttachmentParagraph(const QString &body, const QString &id)
{
    // Use the reader's interpretation of a standalone attachment link, including code blocks.
    static const auto source = []() {
        QFile script(u":/folio/search/MarkdownSections.js"_s);
        return script.open(QIODevice::ReadOnly) ? QString::fromUtf8(script.readAll()) : QString();
    }();
    QJSEngine engine;
    engine.evaluate(source);
    auto links = engine.globalObject().property(u"attachmentLinkIds"_s);
    if (!links.isCallable())
        return false;
    return links.call({body, 1}).toVariant().toList().contains(id);
}

bool pending(Status status)
{
    return status == Status::WriteUnconfirmed || status == Status::RecoveryRequired || status == Status::BackendUnavailable || status == Status::LibraryChanged
        || status == Status::PermissionDenied;
}
}

class LibraryOperations::ApiCreate : public std::enable_shared_from_this<ApiCreate>
{
public:
    ApiCreate(LibraryOperations *owner,
              quint64 operationId,
              ApiCreateRequest request,
              CreateAuthorization authorize,
              ApiCreateDone done,
              CreateNoteAuthorization authorizeNote)
        : owner(owner)
        , operationId(operationId)
        , request(std::move(request))
        , authorize(std::move(authorize))
        , authorizeNote(std::move(authorizeNote))
        , done(std::move(done))
    {
    }

    void start(LibrarySource *backend, LibrarySource::StillCurrent current, MutationDone settled)
    {
        source = backend;
        this->settled = std::move(settled);
        this->current = [current = std::move(current), backend, identity = identity]() {
            return current() && backend->mutationIdentity() == identity;
        };
        if (!this->current()) {
            finish(Status::LibraryChanged, tr("The selected library changed."));
            return;
        }
        if (!authorize({})) {
            finish(Status::PermissionDenied, tr("The client cannot write to this library."));
            return;
        }
        const auto title = request.kind == Kind::Attachment ? attachmentName(request.title) : request.title;
        const auto mime = request.mediaType.isEmpty() ? u"application/octet-stream"_s : request.mediaType;
        static const QRegularExpression extensionPattern(u"\\A[A-Za-z0-9]{1,16}\\z"_s);
        const auto suffix = QFileInfo(title).suffix().toLower();
        const auto extension = extensionPattern.match(suffix).hasMatch() ? suffix : QString();
        plan = {request.kind, record.itemId, request.target, title, request.markdown, mime, extension, request.fileBytes};
        const auto self = shared_from_this();
        if (request.kind == Kind::Attachment) {
            source->readNoteForWrite(request.target, writeAllowed(), [self](LibrarySource::WriteResult note) {
                if (self->owner)
                    self->upload(std::move(note));
            });
        } else {
            source->writePlannedCreate(plan, false, writeAllowed(), [self](LibrarySource::WriteResult result) {
                if (self->owner)
                    self->finish(result.status, result.reason, result.note);
            });
        }
    }

    void reply(Status status,
               const QString &reason,
               const QVariantMap &item = {},
               const QByteArray &etag = {},
               const QByteArray &noteEtag = {},
               const QString &location = {})
    {
        lock.reset();
        done({operationId, status, item, etag, noteEtag, location, reason});
    }

    void replay(LibrarySource *backend, const LibrarySource::StillCurrent &current, MutationDone settled)
    {
        const auto status = Status(record.outcome.value(u"status"_s).toInt());
        if (status != Status::Confirmed || !authorizeNote || request.kind == Kind::Notebook) {
            replyToReplay();
            settled();
            return;
        }
        if (!authorize(record.itemId)) {
            reply(Status::PermissionDenied, tr("The client cannot access this item."));
            settled();
            return;
        }
        const bool upload = request.kind == Kind::Attachment;
        const auto self = shared_from_this();
        backend->readNoteForWrite(upload ? request.target : record.itemId, current, [self, settled, upload](LibrarySource::WriteResult result) {
            if (!self->owner)
                return;
            if (result.status == Status::Confirmed && self->authorizeNote(result.note, upload ? self->record.itemId : QString()))
                self->replyToReplay();
            else
                self->reply(Status::PermissionDenied, tr("The client cannot access this item."));
            settled();
        });
    }

    void replyToReplay()
    {
        const auto &saved = record.outcome;
        const auto status = Status(saved.value(u"status"_s).toInt());
        if (status == Status::Confirmed && !authorize(record.itemId)) {
            reply(Status::PermissionDenied, tr("The client cannot access this item."));
            return;
        }
        reply(status,
              saved.value(u"reason"_s).toString(),
              saved.value(u"item"_s).toMap(),
              saved.value(u"etag"_s).toByteArray(),
              saved.value(u"note_etag"_s).toByteArray(),
              saved.value(u"location"_s).toString());
    }

    QPointer<LibraryOperations> owner;
    const quint64 operationId;
    const ApiCreateRequest request;
    const CreateAuthorization authorize;
    const CreateNoteAuthorization authorizeNote;
    ApiCreateDone done;
    QByteArray identity;
    QByteArray key;
    ApiCreateJournal::Record record;
    std::unique_ptr<QLockFile> lock;

private:
    LibrarySource *source = nullptr;
    LibrarySource::StillCurrent current;
    MutationDone settled;
    LibrarySource::PlannedCreate plan{};

    LibrarySource::StillCurrent writeAllowed()
    {
        return [weak = weak_from_this()]() {
            const auto operation = weak.lock();
            return operation && operation->current() && operation->authorize({});
        };
    }

    void finish(Status status, QString reason = {}, QVariantMap item = {}, const QVariantMap &linkedNote = {})
    {
        QByteArray etag;
        QByteArray noteEtag;
        QString location;
        if (!current() && status != Status::WriteUnconfirmed) {
            status = Status::LibraryChanged;
            reason = tr("The selected library changed.");
        }
        if (status == Status::Confirmed) {
            if (request.kind == Kind::Notebook) {
                owner->addNotebook(item);
                location = u"/v1/notebooks/"_s + plan.id;
                etag = LibrarySource::noteETag(item);
            } else {
                const bool upload = request.kind == Kind::Attachment;
                const auto &note = upload ? linkedNote : item;
                owner->reconcileSavedNote(note);
                Q_EMIT owner->apiNoteChanged(note);
                if (upload) {
                    location = u"/v1/notes/"_s + request.target + u"/attachments/"_s + plan.id;
                    noteEtag = LibrarySource::noteETag(note);
                    item = {{u"id"_s, plan.id},
                            {u"title"_s, plan.title},
                            {u"mediaType"_s, plan.mime},
                            {u"sizeBytes"_s, plan.data.size()},
                            {u"downloadPath"_s, location}};
                } else {
                    location = u"/v1/notes/"_s + plan.id;
                    etag = LibrarySource::noteETag(item);
                }
            }
        } else {
            item.clear();
        }
        if (!owner)
            return;
        if (!pending(status)
            && !owner->createJournal->complete(key,
                                               {{u"status"_s, int(status)},
                                                {u"item"_s, item},
                                                {u"etag"_s, etag},
                                                {u"note_etag"_s, noteEtag},
                                                {u"location"_s, location},
                                                {u"reason"_s, reason}})) {
            reply(Status::WriteUnconfirmed, tr("Folio could not record the result of the write."));
        } else if (!authorize({})
                   || (status == Status::Confirmed && authorizeNote
                       && (!authorize(plan.id)
                           || (request.kind != Kind::Notebook
                               && !authorizeNote(request.kind == Kind::Attachment ? linkedNote : item,
                                                 request.kind == Kind::Attachment ? plan.id : QString()))))) {
            reply(Status::PermissionDenied, tr("The client cannot write to this library."));
        } else {
            reply(status, reason, item, etag, noteEtag, location);
        }
        settled();
    }

    void upload(LibrarySource::WriteResult result)
    {
        if (!current() || !authorize({})) {
            finish(Status::PermissionDenied, tr("The client cannot write to this library."));
            return;
        }
        if (result.status != Status::Confirmed) {
            if (record.resourceStarted && result.status == Status::ItemNotFound)
                finish(Status::RecoveryRequired, tr("The attachment's note is no longer available."));
            else
                finish(result.status, result.reason);
            return;
        }
        const auto &note = result.note;
        if (authorizeNote && !authorizeNote(note, {})) {
            finish(Status::PermissionDenied, tr("The client cannot access this item."));
            return;
        }
        if (!source->editable(note)) {
            finish(record.resourceStarted ? Status::RecoveryRequired : Status::ReadOnly, tr("Folio cannot edit the attachment's note."));
            return;
        }
        const auto original = note.value(u"body"_s).toString();
        const bool linked = record.linkedBodyHash == digest(original.toUtf8());
        if (!linked && LibrarySource::noteETag(note) != request.ifMatch) {
            finish(record.resourceStarted ? Status::RecoveryRequired : Status::StaleRevision, tr("The attachment's note changed."));
            return;
        }
        const auto body = linked ? original : attachmentBody(original, plan.title, plan.id);
        if ((!linked && original.contains(u":/"_s + plan.id, Qt::CaseInsensitive)) || !hasAttachmentParagraph(body, plan.id)) {
            finish(record.resourceStarted ? Status::RecoveryRequired : Status::InvalidRequest, tr("The note cannot accept the planned attachment link."));
            return;
        }
        if (!record.resourceStarted) {
            record.resourceStarted = true;
            if (!owner->createJournal->saveProgress(key, record)) {
                finish(Status::WriteUnconfirmed, tr("Folio could not record the attachment intent."));
                return;
            }
        }
        const auto self = shared_from_this();
        source->writePlannedCreate(plan, linked, writeAllowed(), [self, linked, body](LibrarySource::WriteResult resource) {
            if (!self->owner)
                return;
            if (resource.status != Status::Confirmed)
                self->finish(resource.status, resource.reason);
            else if (linked)
                self->confirmRecoveredLink(resource.note);
            else
                self->link(body, resource.note);
        });
    }

    void confirmRecoveredLink(const QVariantMap &resource)
    {
        const auto self = shared_from_this();
        source->readNoteForWrite(request.target, writeAllowed(), [self, resource](LibrarySource::WriteResult result) {
            if (!self->owner)
                return;
            if (result.status == Status::Confirmed && self->source->editable(result.note)
                && digest(result.note.value(u"body"_s).toString().toUtf8()) == self->record.linkedBodyHash) {
                self->finish(Status::Confirmed, {}, resource, result.note);
            } else if (pending(result.status)) {
                self->finish(result.status, result.reason);
            } else {
                self->finish(Status::RecoveryRequired, tr("The note changed while Folio was verifying its attachment."));
            }
        });
    }

    void link(const QString &body, const QVariantMap &resource)
    {
        if (!current() || !authorize({})) {
            finish(Status::PermissionDenied, tr("The client cannot write to this library."));
            return;
        }
        record.linkedBodyHash = digest(body.toUtf8());
        if (!owner->createJournal->saveProgress(key, record)) {
            finish(Status::WriteUnconfirmed, tr("Folio could not record the planned attachment link."));
            return;
        }
        const auto self = shared_from_this();
        source->writeNote({{},
                           request.target,
                           {},
                           {{u"body"_s, body}},
                           request.ifMatch,
                           true,
                           [self](const QVariantMap &note) {
                               return !self->authorizeNote || self->authorizeNote(note, {}) ? Status::Confirmed : Status::PermissionDenied;
                           }},
                          writeAllowed(),
                          [self, resource](LibrarySource::WriteResult result) {
                              if (!self->owner)
                                  return;
                              if (result.status == Status::Confirmed)
                                  self->finish(Status::Confirmed, {}, resource, result.note);
                              else if (pending(result.status))
                                  self->finish(result.status, result.reason);
                              else
                                  self->finish(Status::RecoveryRequired, result.reason);
                          });
    }
};

quint64 LibraryOperations::createFromApi(quint64 expectedLibrary,
                                         const QString &clientId,
                                         const QByteArray &key,
                                         ApiCreateRequest request,
                                         CreateAuthorization authorize,
                                         ApiCreateDone done,
                                         CreateNoteAuthorization authorizeNote)
{
    const auto id = ++nextApiOperation;
    const auto operation = std::make_shared<ApiCreate>(this, id, std::move(request), std::move(authorize), std::move(done), std::move(authorizeNote));
    const auto reject = [this, operation](Status status, const QString &reason) {
        QTimer::singleShot(0, this, [operation, status, reason]() {
            operation->reply(status, reason);
        });
    };
    const auto &input = operation->request;
    const bool upload = input.kind == Kind::Attachment;
    const bool root = input.kind == Kind::Notebook && input.target.isEmpty();
    static const QRegularExpression validKey(uR"(\A[A-Za-z0-9._~-]{1,128}\z)"_s);
    static const QRegularExpression revision(uR"(\A"[A-Za-z0-9_-]+"\z)"_s);
    static const QRegularExpression invalidPart(u"[\\x00-\\x1f\\x7f]"_s);
    const auto name = upload ? attachmentName(input.title) : QString();
    if (!active || expectedLibrary != mutationLibraryId() || !active->supportsApiWrites() || (operation->identity = active->mutationIdentity()).isEmpty()) {
        reject(Status::BackendUnavailable, tr("The selected library is unavailable."));
    } else if (!LibrarySource::validResourceId(clientId) || !operation->authorize || !operation->authorize({})) {
        reject(Status::PermissionDenied, tr("The client cannot write to this library."));
    } else if (!validKey.match(QString::fromLatin1(key)).hasMatch() || (!root && !LibrarySource::validResourceId(input.target))
               || (input.kind == Kind::Notebook && input.title.isEmpty())
               || (upload
                   && (name.isEmpty() || name == u"." || name == u".." || invalidPart.match(input.title).hasMatch()
                       || invalidPart.match(input.mediaType).hasMatch()))) {
        reject(Status::InvalidRequest, tr("The create request is invalid."));
    } else if (upload && input.ifMatch.isNull()) {
        reject(Status::PreconditionRequired, tr("The note revision is required."));
    } else if (upload && !revision.match(QString::fromLatin1(input.ifMatch)).hasMatch()) {
        reject(Status::InvalidRequest, tr("The note revision is invalid."));
    } else if (upload && input.fileBytes.size() > LibrarySource::maxResourceSize) {
        reject(Status::PayloadTooLarge, tr("The attachment exceeds 32 MiB."));
    } else if (!createJournal->open()) {
        reject(Status::BackendUnavailable, tr("Folio could not open the request journal."));
    } else {
        operation->key = digest(QCborValue::fromVariant(QVariantList{clientId, operation->identity, key}).toCbor()).toHex();
        operation->lock = createJournal->lock(operation->key);
        const bool acquired = operation->lock->tryLock(0);
        const auto previous = createJournal->find(operation->key);
        const auto hash = fingerprint(input);
        if (!previous) {
            reject(Status::BackendUnavailable, tr("Folio could not read the request journal."));
        } else if (!previous->itemId.isEmpty() && previous->fingerprint != hash) {
            reject(Status::IdempotencyKeyReused, tr("This request key belongs to a different mutation."));
        } else if (!acquired) {
            const bool busy = operation->lock->error() == QLockFile::LockFailedError;
            reject(busy ? Status::OperationInProgress : Status::BackendUnavailable,
                   busy ? tr("This mutation is still running.") : tr("Folio could not lock the request journal."));
        } else {
            operation->record = *previous;
            if (operation->record.itemId.isEmpty()) {
                operation->record.itemId = QUuid::createUuid().toString(QUuid::Id128);
                operation->record.fingerprint = hash;
                if (!createJournal->reserve(operation->key, operation->record)) {
                    reject(Status::BackendUnavailable, tr("Folio could not record the planned item."));
                    return id;
                }
            }
            enqueueMutation(
                expectedLibrary,
                [this, operation](LibrarySource *source, LibrarySource::StillCurrent current, MutationDone settled) {
                    QTimer::singleShot(0, this, [operation, source, current, settled]() {
                        if (!current())
                            operation->reply(Status::LibraryChanged, tr("The selected library changed."));
                        else if (operation->record.outcome.isEmpty()) {
                            operation->start(source, current, settled);
                            return;
                        } else if (source->mutationIdentity() != operation->identity) {
                            operation->reply(Status::LibraryChanged, tr("The selected library changed."));
                        } else if (!operation->authorize({})) {
                            operation->reply(Status::PermissionDenied, tr("The client cannot write to this library."));
                        } else {
                            operation->replay(source, current, settled);
                            return;
                        }
                        settled();
                    });
                },
                [this, operation]() {
                    QTimer::singleShot(0, this, [operation]() {
                        operation->reply(Status::LibraryChanged, tr("The selected library changed."));
                    });
                });
        }
    }
    return id;
}
