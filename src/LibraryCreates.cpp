#include "ApiCreateJournal.h"
#include "FolioResourceLinks.h"
#include "LibraryOperations.h"
#include <QCborValue>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QJsonDocument>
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
    const QVariantList arguments{int(request.kind),
                                 request.target,
                                 request.title,
                                 request.markdown,
                                 request.ifMatch,
                                 request.mediaType,
                                 request.stagedFile.file ? request.stagedFile.digest : digest(request.fileBytes)};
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

struct JournalRequest {
    QByteArray key;
    std::unique_ptr<QLockFile> lock;
    ApiCreateJournal::Record record;
    Status status;
    QString reason;
};

JournalRequest reserveRequest(ApiCreateJournal &journal,
                              const QString &clientId,
                              const QByteArray &identity,
                              const QByteArray &key,
                              const QByteArray &hash,
                              QString itemId = {})
{
    const auto unavailable = [](const QString &reason) -> JournalRequest {
        return {{}, {}, {}, Status::BackendUnavailable, reason};
    };
    if (!journal.open())
        return unavailable(LibraryOperations::tr("Folio could not open the request journal."));
    const auto scopedKey = digest(QCborValue::fromVariant(QVariantList{clientId, identity, key}).toCbor()).toHex();
    auto lock = journal.lock(scopedKey);
    const bool acquired = lock->tryLock(0);
    auto previous = journal.find(scopedKey);
    if (!previous)
        return unavailable(LibraryOperations::tr("Folio could not read the request journal."));
    if (!previous->itemId.isEmpty() && previous->fingerprint != hash)
        return {{}, {}, {}, Status::IdempotencyKeyReused, LibraryOperations::tr("This request key belongs to a different mutation.")};
    if (!acquired) {
        if (lock->error() == QLockFile::LockFailedError)
            return {{}, {}, {}, Status::OperationInProgress, LibraryOperations::tr("This mutation is still running.")};
        return unavailable(LibraryOperations::tr("Folio could not lock the request journal."));
    }
    if (previous->itemId.isEmpty()) {
        previous->itemId = itemId.isEmpty() ? QUuid::createUuid().toString(QUuid::Id128) : std::move(itemId);
        previous->fingerprint = hash;
        if (!journal.reserve(scopedKey, *previous))
            return unavailable(LibraryOperations::tr("Folio could not record the planned item."));
    }
    return {scopedKey, std::move(lock), std::move(*previous), Status::Confirmed, {}};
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
              CreateNoteAuthorization authorizeNote,
              SnapshotNotePath snapshotPath)
        : owner(owner)
        , operationId(operationId)
        , request(std::move(request))
        , authorize(std::move(authorize))
        , authorizeNote(std::move(authorizeNote))
        , snapshotPath(std::move(snapshotPath))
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
        plan = {request.kind, record.itemId, request.target, title, request.markdown, mime, extension, request.fileBytes, request.stagedFile};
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
               const QString &location = {},
               const QVariantMap &notebookPath = {})
    {
        lock.reset();
        done({operationId, status, item, etag, noteEtag, location, reason, notebookPath});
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
              saved.value(u"location"_s).toString(),
              saved.value(u"notebook_path"_s).toMap());
    }

    QPointer<LibraryOperations> owner;
    const quint64 operationId;
    const ApiCreateRequest request;
    const CreateAuthorization authorize;
    const CreateNoteAuthorization authorizeNote;
    const SnapshotNotePath snapshotPath;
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
        QVariantMap notebookPath;
        if (!current() && status != Status::WriteUnconfirmed) {
            status = Status::LibraryChanged;
            reason = tr("The selected library changed.");
        }
        if (status == Status::Confirmed) {
            if (request.kind == Kind::Notebook) {
                owner->addNotebook(item);
                location = u"/v1/notebooks/"_s + plan.id;
                etag = LibrarySource::noteETag(item);
                if (owner && snapshotPath)
                    notebookPath = snapshotPath(item);
            } else {
                const bool upload = request.kind == Kind::Attachment;
                const auto &note = upload ? linkedNote : item;
                owner->reconcileSavedNote(note, true);
                if (upload) {
                    location = u"/v1/notes/"_s + request.target + u"/attachments/"_s + plan.id;
                    noteEtag = LibrarySource::noteETag(note);
                    item = {{u"id"_s, plan.id},
                            {u"title"_s, plan.title},
                            {u"mediaType"_s, plan.mime},
                            {u"sizeBytes"_s, plan.dataSize()},
                            {u"downloadPath"_s, location}};
                } else {
                    location = u"/v1/notes/"_s + plan.id;
                    etag = LibrarySource::noteETag(item);
                    if (snapshotPath)
                        notebookPath = snapshotPath(item);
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
                                                {u"notebook_path"_s, notebookPath},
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
            reply(status, reason, item, etag, noteEtag, location, notebookPath);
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
            if (record.writeStarted && result.status == Status::ItemNotFound)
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
            finish(record.writeStarted ? Status::RecoveryRequired : Status::ReadOnly, tr("Folio cannot edit the attachment's note."));
            return;
        }
        const auto original = note.value(u"body"_s).toString();
        const bool linked = record.writeProof == digest(original.toUtf8());
        if (!linked && LibrarySource::noteETag(note) != request.ifMatch) {
            finish(record.writeStarted ? Status::RecoveryRequired : Status::StaleRevision, tr("The attachment's note changed."));
            return;
        }
        const auto body = linked ? original : attachmentBody(original, plan.title, plan.id);
        if ((!linked && original.contains(u":/"_s + plan.id, Qt::CaseInsensitive)) || !hasAttachmentParagraph(body, plan.id)) {
            finish(record.writeStarted ? Status::RecoveryRequired : Status::InvalidRequest, tr("The note cannot accept the planned attachment link."));
            return;
        }
        if (!record.writeStarted) {
            record.writeStarted = true;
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
                && digest(result.note.value(u"body"_s).toString().toUtf8()) == self->record.writeProof) {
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
        const bool firstLinkAttempt = record.writeProof.isEmpty();
        record.writeProof = digest(body.toUtf8());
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
                          [self, resource, firstLinkAttempt](LibrarySource::WriteResult result) {
                              if (!self->owner)
                                  return;
                              if (result.status == Status::Confirmed)
                                  self->finish(Status::Confirmed, {}, resource, result.note);
                              else if (pending(result.status))
                                  self->finish(result.status, result.reason);
                              else if (firstLinkAttempt && result.status == Status::StaleRevision)
                                  self->cleanAfterStaleLink(result.reason);
                              else
                                  self->finish(Status::RecoveryRequired, result.reason);
                          });
    }

    void cleanAfterStaleLink(const QString &reason)
    {
        const auto self = shared_from_this();
        source->readNoteForWrite(request.target, writeAllowed(), [self, reason](LibrarySource::WriteResult note) {
            if (!self->owner)
                return;
            // StaleRevision on the first attempt means the guarded write stopped
            // before changing the note. Confirm absence before the source's
            // separate checks for other saved or unconfirmed notes.
            if (self->current() && note.status == Status::Confirmed && note.note.contains(u"body"_s)
                && !note.note.value(u"body"_s).toString().contains(u":/"_s + self->plan.id, Qt::CaseInsensitive))
                self->source->deleteUnlinkedResource(self->plan.id, {});
            self->finish(Status::RecoveryRequired, reason);
        });
    }
};

class LibraryOperations::ApiPatch : public std::enable_shared_from_this<ApiPatch>
{
public:
    ApiPatch(LibraryOperations *owner,
             quint64 operationId,
             ApiPatchRequest write,
             VerifyNoteParents verifyParents,
             SnapshotNotePath snapshotPath,
             ApiWriteDone done,
             JournalRequest request)
        : owner(owner)
        , operationId(operationId)
        , write(std::move(write))
        , verifyParents(std::move(verifyParents))
        , snapshotPath(std::move(snapshotPath))
        , done(std::move(done))
        , request(std::move(request))
    {
    }

    void start(LibrarySource *source, LibrarySource::StillCurrent current, MutationDone settled)
    {
        this->source = source;
        this->current = std::move(current);
        this->settled = std::move(settled);
        const auto self = shared_from_this();
        if (const auto allowed = write.authorize({}); allowed != Status::Confirmed) {
            reply(allowed);
            return;
        }
        const auto read = write.notebook ? &LibrarySource::readNotebookForWrite : &LibrarySource::readNoteForWrite;
        (source->*read)(write.id, this->current, [self](LibrarySource::WriteResult result) {
            if (self->owner)
                self->checkParents(std::move(result));
        });
    }

    void reply(Status status, const QVariantMap &note = {}, const QByteArray &etag = {}, const QVariantMap &notebookPath = {})
    {
        request.lock.reset();
        done({operationId, status, note, etag, {}, notebookPath, originalParent});
        if (settled)
            settled();
    }

private:
    QPointer<LibraryOperations> owner;
    const quint64 operationId;
    const ApiPatchRequest write;
    const VerifyNoteParents verifyParents;
    const SnapshotNotePath snapshotPath;
    const ApiWriteDone done;
    JournalRequest request;
    LibrarySource *source = nullptr;
    LibrarySource::StillCurrent current;
    MutationDone settled;
    QString originalParent;

    static QByteArray stateHash(QVariantMap note)
    {
        note.remove(u"updated_time"_s);
        note.remove(u"user_updated_time"_s);
        return digest(QJsonDocument::fromVariant(note).toJson(QJsonDocument::Compact));
    }

    QVariantList proof() const
    {
        return QCborValue::fromCbor(request.record.writeProof).toVariant().toList();
    }

    void checkParents(LibrarySource::WriteResult result)
    {
        if (!current()) {
            reply(Status::LibraryChanged);
            return;
        }
        if (result.status != Status::Confirmed) {
            finish(result.status);
            return;
        }
        if (const auto allowed = write.authorize(result.note); allowed != Status::Confirmed) {
            reply(allowed);
            return;
        }
        const auto parent = result.note.value(u"parent_id"_s).toString();
        const bool moving = write.edits.contains(u"parent_id"_s);
        QStringList parents;
        if (!write.notebook || moving)
            parents.append(parent);
        if (moving)
            parents.append(write.edits.value(u"parent_id"_s).toString());
        if (request.record.writeStarted) {
            const auto planned = proof();
            if (planned.size() != 3 || (!(write.notebook && planned.at(0).toString().isEmpty()) && !LibrarySource::validResourceId(planned.at(0).toString()))) {
                reply(Status::RecoveryRequired);
                return;
            }
            originalParent = planned.at(0).toString();
            if (!write.notebook || moving)
                parents.append(originalParent);
        } else {
            originalParent = parent;
        }
        if (write.notebook) {
            const auto path = request.record.outcome.value(u"notebook_path"_s).toMap().value(u"entries"_s).toList();
            for (const auto &entry : path)
                parents.append(entry.toMap().value(u"id"_s).toString());
        }
        const auto self = shared_from_this();
        verifyParents(parents, [self, note = std::move(result.note)](Status checked) {
            if (!self->owner)
                return;
            if (checked != Status::Confirmed)
                self->reply(checked);
            else
                self->apply(note);
        });
    }

    void apply(const QVariantMap &note)
    {
        if (!current()) {
            reply(Status::LibraryChanged);
            return;
        }
        if (const auto allowed = write.authorize(note); allowed != Status::Confirmed) {
            reply(allowed);
            return;
        }
        if (!write.notebook && !source->editable(note)) {
            finish(Status::ReadOnly);
            return;
        }
        const auto &saved = request.record.outcome;
        if (!saved.isEmpty()) {
            reply(Status(saved.value(u"status"_s).toInt()),
                  saved.value(u"item"_s).toMap(),
                  saved.value(u"etag"_s).toByteArray(),
                  saved.value(u"notebook_path"_s).toMap());
            return;
        }
        if (request.record.writeStarted) {
            // Recover only an exact readback of the planned state. A diverged
            // revision requires recovery instead of another upstream write.
            const auto planned = proof();
            if (note.value(u"updated_time"_s).toLongLong() > planned.at(2).toLongLong() && stateHash(note) == planned.at(1).toByteArray()) {
                finish(Status::Confirmed, note);
                return;
            }
        }
        if (write.ifMatch != LibrarySource::noteETag(note)) {
            finish(request.record.writeStarted ? Status::RecoveryRequired : Status::StaleRevision);
            return;
        }
        auto edits = write.edits;
        if (!write.unlinkResource.isEmpty()) {
            if (!FolioResourceLinks::contains(note, write.unlinkResource)) {
                finish(Status::ItemNotFound);
                return;
            }
            const auto body = FolioResourceLinks::unlink(note, write.unlinkResource);
            if (!body) {
                finish(Status::InvalidRequest);
                return;
            }
            edits.insert(u"body"_s, *body);
        }
        if (!request.record.writeStarted) {
            auto expected = note;
            for (auto it = edits.cbegin(); it != edits.cend(); ++it)
                expected.insert(it.key(), it.value());
            if (write.notebook && expected == note) {
                finish(Status::Confirmed, note);
                return;
            }
            request.record.writeStarted = true;
            request.record.writeProof =
                QCborValue::fromVariant(QVariantList{originalParent, stateHash(expected), note.value(u"updated_time"_s).toLongLong()}).toCbor();
            if (!owner->createJournal->saveProgress(request.key, request.record)) {
                reply(Status::BackendUnavailable);
                return;
            }
        }
        const auto self = shared_from_this();
        const auto written = [self](LibrarySource::WriteResult result) {
            if (self->owner)
                self->finish(result.status, result.note);
        };
        if (write.notebook) {
            source->writeNotebook(
                write.id,
                write.edits,
                write.ifMatch,
                [self] {
                    return self->current() && self->write.authorize({}) == Status::Confirmed;
                },
                written);
            return;
        }
        const auto guard = [authorize = write.authorize, expected = note.value(u"parent_id"_s).toString()](const QVariantMap &head) {
            const auto allowed = authorize(head);
            if (allowed == Status::Confirmed && !head.isEmpty() && head.value(u"parent_id"_s).toString() != expected)
                return Status::StaleRevision;
            return allowed;
        };
        source->writeNote({{}, write.id, {}, std::move(edits), write.ifMatch, true, guard}, current, written);
    }

    void finish(Status status, const QVariantMap &note = {})
    {
        if (!current() && status != Status::WriteUnconfirmed) {
            reply(Status::LibraryChanged);
            return;
        }
        const bool confirmed = status == Status::Confirmed;
        const auto etag = confirmed ? LibrarySource::noteETag(note) : QByteArray();
        if (confirmed && write.notebook)
            owner->notebookModel.upsert(note, LibraryModel::Place::Last);
        if (!owner)
            return;
        const auto notebookPath = confirmed && snapshotPath ? snapshotPath(note) : QVariantMap();
        if (confirmed && !write.notebook)
            owner->reconcileSavedNote(note, true);
        if (!owner)
            return;
        if (request.record.outcome.isEmpty() && !pending(status)
            && !owner->createJournal->complete(request.key,
                                               {{u"status"_s, int(status)}, {u"item"_s, note}, {u"etag"_s, etag}, {u"notebook_path"_s, notebookPath}})) {
            reply(Status::WriteUnconfirmed);
            return;
        }
        const auto authorized = write.notebook ? write.authorize(note) : Status::Confirmed;
        if (authorized == Status::Confirmed)
            reply(status, note, etag, notebookPath);
        else
            reply(authorized);
    }
};

quint64 LibraryOperations::createFromApi(quint64 expectedLibrary,
                                         const QString &clientId,
                                         const QByteArray &key,
                                         ApiCreateRequest request,
                                         CreateAuthorization authorize,
                                         ApiCreateDone done,
                                         CreateNoteAuthorization authorizeNote,
                                         VerifyNoteParents verifyParents,
                                         SnapshotNotePath snapshotPath)
{
    const auto id = ++nextApiOperation;
    const auto operation =
        std::make_shared<ApiCreate>(this, id, std::move(request), std::move(authorize), std::move(done), std::move(authorizeNote), std::move(snapshotPath));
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
    } else if (upload && (input.stagedFile.file ? input.stagedFile.file->size() : input.fileBytes.size()) > LibrarySource::maxResourceSize) {
        reject(Status::PayloadTooLarge, tr("The attachment exceeds 32 MiB."));
    } else {
        auto admission = reserveRequest(*createJournal, clientId, operation->identity, key, fingerprint(input));
        if (admission.status != Status::Confirmed) {
            reject(admission.status, admission.reason);
        } else {
            operation->key = std::move(admission.key);
            operation->lock = std::move(admission.lock);
            operation->record = std::move(admission.record);
            enqueueMutation(
                expectedLibrary,
                [this, operation, verifyParents](LibrarySource *source, LibrarySource::StillCurrent current, MutationDone settled) {
                    QTimer::singleShot(0, this, [operation, source, current, settled, verifyParents]() {
                        const auto begin = [operation, source, current, settled](Status verified) {
                            if (!current() || source->mutationIdentity() != operation->identity) {
                                operation->reply(Status::LibraryChanged, tr("The selected library changed."));
                            } else if (verified != Status::Confirmed) {
                                operation->reply(verified, tr("The destination notebook could not be verified."));
                            } else if (!operation->authorize({})) {
                                operation->reply(Status::PermissionDenied, tr("The client cannot write to this library."));
                            } else if (operation->record.outcome.isEmpty()) {
                                operation->start(source, current, settled);
                                return;
                            } else {
                                operation->replay(source, current, settled);
                                return;
                            }
                            settled();
                        };
                        if (current() && verifyParents)
                            verifyParents({operation->request.target}, begin);
                        else
                            begin(Status::Confirmed);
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

void LibraryOperations::patchFromApi(quint64 expectedLibrary,
                                     const QString &clientId,
                                     const QByteArray &key,
                                     ApiPatchRequest write,
                                     VerifyNoteParents verifyParents,
                                     SnapshotNotePath snapshotPath,
                                     ApiWriteDone done)
{
    const auto id = ++nextApiOperation;
    const auto identity = active ? active->mutationIdentity() : QByteArray();
    if (!active || expectedLibrary != mutationLibraryId() || !active->supportsApiWrites() || identity.isEmpty()) {
        done({id, Status::BackendUnavailable, {}, {}, {}});
        return;
    }
    const auto route = write.notebook ? u"PATCH /v1/notebooks"_s : u"PATCH"_s;
    const auto arguments = write.unlinkResource.isEmpty() ? QVariantList{route, write.id, write.ifMatch, write.edits}
                                                          : QVariantList{u"DELETE /v1/notes/attachments"_s, write.id, write.ifMatch, write.unlinkResource};
    const auto hash = digest(QCborValue::fromVariant(arguments).toCbor());
    auto admission = reserveRequest(*createJournal, clientId, identity, key, hash, write.id);
    if (admission.status != Status::Confirmed) {
        done({id, admission.status, {}, {}, admission.reason});
        return;
    }
    auto operation =
        std::make_shared<ApiPatch>(this, id, std::move(write), std::move(verifyParents), std::move(snapshotPath), std::move(done), std::move(admission));
    enqueueMutation(
        expectedLibrary,
        [this, operation, identity](LibrarySource *source, LibrarySource::StillCurrent current, MutationDone settled) {
            const auto sameLibrary = [source, identity, current] {
                return current() && source->mutationIdentity() == identity;
            };
            QTimer::singleShot(0, this, [operation, source, sameLibrary, settled] {
                if (sameLibrary())
                    operation->start(source, sameLibrary, settled);
                else {
                    operation->reply(Status::LibraryChanged);
                    settled();
                }
            });
        },
        [operation] {
            operation->reply(Status::LibraryChanged);
        });
}
