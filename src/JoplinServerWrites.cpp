#include "JoplinServerRequests.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QFile>
#include <QTimer>
#include <QUuid>
#include <utility>

// The writes of JoplinServerSource. docs/research/joplin-server-sync.md ("Writes and conflicts",
// "Resources" and "What Faristol must do") is the contract.

using namespace Qt::StringLiterals;

namespace
{
using JoplinItemCodec::editedNoteContent;
using JoplinItemCodec::folderType;
using JoplinItemCodec::Item;
using JoplinItemCodec::itemId;
using JoplinItemCodec::joplinTime;
using JoplinItemCodec::newFolderContent;
using JoplinItemCodec::newNoteContent;
using JoplinItemCodec::newResourceContent;
using JoplinItemCodec::nextTime;
using JoplinItemCodec::noteType;
using JoplinItemCodec::parseItem;
using JoplinItemCodec::resourceType;
using JoplinItemCodec::serializeItem;
using JoplinItemCodec::setItemProperty;
using JoplinItemCodec::splitItem;
using JoplinItemCodec::validTitle;
using JoplinServerRequests::contentPath;
using JoplinServerRequests::flag;
using JoplinServerRequests::itemPath;
using JoplinServerRequests::maxItemSize;
using WriteResult = LibrarySource::WriteResult;
using WriteStatus = LibrarySource::WriteStatus;

// The read-back compares parsed items, not bytes. Joplin Server keeps the properties of an item and
// serializes it again for each read (ItemModel.loadAsSerializedJoplinItem in Joplin Server), so its
// bytes can differ from the uploaded ones. These are the properties that Faristol writes and those
// that decide where and how an item shows.
const QStringList confirmedText{u"id"_s, u"title"_s, u"body"_s, u"parent_id"_s, u"share_id"_s, u"mime"_s, u"file_extension"_s, u"size"_s};
const QStringList confirmedNumbers{u"type_"_s, u"updated_time"_s, u"user_updated_time"_s, u"deleted_time"_s, u"encryption_applied"_s};

// The type and the confirmed properties of `item`, which the read-back compares.
QVariantList confirmedValues(const Item &item)
{
    QVariantList values{item.type};
    for (const auto &key : confirmedText)
        values.append(item.fields.value(key).toString());
    for (const auto &key : confirmedNumbers)
        values.append(item.fields.value(key).toLongLong());
    return values;
}

bool sameItem(const Item &planned, const Item &stored)
{
    return confirmedValues(planned) == confirmedValues(stored);
}

// A digest of the values that sameItem compares, so equal digests mean the same item.
QByteArray itemDigest(const Item &item)
{
    QByteArray values;
    QDataStream stream(&values, QIODevice::WriteOnly);
    stream << confirmedValues(item);
    return QCryptographicHash::hash(values, QCryptographicHash::Sha256);
}

// A notebook that takes new items, as SyncFolderSource::writableNotebook checks it: it is not in
// the Trash, encrypted or in a share. A notebook write also refuses a shared or locked parent.
bool writableNotebook(const std::optional<Item> &item, bool notebookWrite)
{
    if (!item || item->type != folderType)
        return false;
    const auto &fields = item->fields;
    return !flag(fields, u"deleted_time"_s) && !flag(fields, u"encryption_applied"_s)
        && (!notebookWrite || (!flag(fields, u"is_shared"_s) && !flag(fields, u"is_locked"_s))) && fields.value(u"share_id"_s).toString().isEmpty();
}

QString newItemId()
{
    return QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex());
}

// The resource item of a planned attachment, as SyncFolderSource::storePlannedResource checks it.
bool matchesPlannedResource(const std::optional<Item> &item, const LibrarySource::PlannedCreate &plan)
{
    if (!item || item->type != resourceType)
        return false;
    const auto &fields = item->fields;
    return fields.value(u"title"_s).toString() == plan.title && fields.value(u"mime"_s).toString() == plan.mime
        && fields.value(u"file_extension"_s).toString() == plan.extension && fields.value(u"size"_s).toLongLong() == plan.dataSize()
        && !flag(fields, u"encryption_applied"_s) && !flag(fields, u"encryption_blob_encrypted"_s) && !flag(fields, u"is_locked"_s)
        && fields.value(u"share_id"_s).toString().isEmpty();
}
}

struct JoplinServerSource::PendingWrite {
    WriteDone done;
    // An upload was sent, so the server may hold the change.
    bool uploaded = false;
};

// One write of the item `id` that writeItem carries out.
struct JoplinServerSource::ItemWrite {
    // What the write does with the item as the server has it now.
    struct Plan {
        // The item to upload.
        QByteArray content;
        // The server holds the planned item already: nothing is uploaded, and it is the answer.
        bool keep = false;
        // The answer instead of an upload.
        std::optional<WriteResult> refusal;
    };
    static Plan upload(QByteArray content)
    {
        return {std::move(content), false, std::nullopt};
    }
    static Plan keepStored()
    {
        return {{}, true, std::nullopt};
    }
    static Plan refuse(WriteStatus status, QString reason = {})
    {
        return {{}, false, WriteResult{status, {}, std::move(reason)}};
    }

    QString id;
    StillCurrent current;
    std::shared_ptr<PendingWrite> pending;
    // Runs after the target check, before the item is read: the check of a destination notebook,
    // or the upload of a resource's file.
    std::function<void(WriteNext next)> before;
    // `stored` is the item as the server has it, or nothing when the server has no item `id`
    // (`found` false) or holds one that is not valid (`found` true). `content` is its raw item.
    std::function<Plan(const std::optional<Item> &stored, bool found, const QByteArray &content)> plan;
    // Runs once the library and the cache have the confirmed item, with its raw item.
    std::function<void(const QByteArray &content)> accepted;
    // The answer when the server does not confirm the upload.
    QString unconfirmed;
};

std::shared_ptr<JoplinServerSource::PendingWrite> JoplinServerSource::startWrite(WriteDone done)
{
    auto pending = std::make_shared<PendingWrite>(PendingWrite{std::move(done)});
    pendingWrites.append(pending);
    return pending;
}

void JoplinServerSource::finishWrite(const std::shared_ptr<PendingWrite> &pending, WriteResult result)
{
    if (!pending->done)
        return;
    pendingWrites.removeOne(pending);
    std::exchange(pending->done, {})(std::move(result));
}

void JoplinServerSource::abandonWrites()
{
    for (const auto &pending : std::exchange(pendingWrites, {})) {
        QTimer::singleShot(0, this, [pending]() {
            const auto done = std::exchange(pending->done, {});
            if (!done)
                return;
            if (pending->uploaded)
                done({WriteStatus::WriteUnconfirmed, {}, tr("The library closed before the Joplin Server confirmed the change. Check the item in Joplin.")});
            else
                done({WriteStatus::LibraryChanged, {}, tr("The library changed before Faristol could write to the Joplin Server.")});
        });
    }
}

std::optional<LibrarySource::WriteResult> JoplinServerSource::writeRefusal() const
{
    if (!writable())
        return WriteResult{WriteStatus::BackendUnavailable, {}, tr("No Joplin Server account is open.")};
    if (encrypted)
        return WriteResult{WriteStatus::ReadOnly,
                           {},
                           tr("This Joplin Server library uses end-to-end encryption, so Faristol opens it read-only. Edit these notes in Joplin.")};
    return std::nullopt;
}

void JoplinServerSource::reportProblem(const Problem &problem)
{
    if (!goOffline(problem))
        connectionProblem(problem);
}

LibrarySource::WriteResult JoplinServerSource::readFailure(const Problem &problem)
{
    reportProblem(problem);
    return {resultStatus(problem), {}, problem.reason};
}

LibrarySource::WriteStatus JoplinServerSource::resultStatus(const Problem &problem)
{
    return problem.status == WriteStatus::AuthenticationRequired ? WriteStatus::BackendSignInRequired : problem.status;
}

LibrarySource::WriteResult JoplinServerSource::uploadFailure(const Problem &problem, const QString &unconfirmed)
{
    // Joplin reads 409, 413 and 422 as a permanent refusal of the item and isReadOnly as a
    // read-only share. Neither is a conflict, and the server stored nothing.
    if (problem.status == WriteStatus::ReadOnly || problem.httpStatus == 409 || problem.httpStatus == 422)
        return {WriteStatus::ReadOnly,
                {},
                tr("The Joplin Server refused this change. The item may be read-only for you, for example in a notebook that someone shared with you.")};
    if (problem.httpStatus == 413)
        return {WriteStatus::PayloadTooLarge, {}, tr("The Joplin Server refused this change because it is too large.")};
    if (problem.status == WriteStatus::AuthenticationRequired || problem.httpStatus / 100 == 4)
        return readFailure(problem);
    // No answer, or a server failure: the upload may have reached the server.
    reportProblem(problem);
    return {WriteStatus::WriteUnconfirmed, {}, unconfirmed};
}

void JoplinServerSource::checkTarget(WriteNext next)
{
    Request request;
    request.path = contentPath(u"info.json"_s);
    request.maxBytes = SyncTarget::maxSyncInfoSize;
    call(
        request,
        [this, next](const Reply &reply) {
            const auto info = SyncTarget::checkInfo(reply.body);
            if (const auto reason = JoplinServerRequests::infoProblemReason(info.problem, account.serverUrl); !reason.isEmpty())
                next(WriteResult{WriteStatus::BackendUnavailable, {}, reason});
            else if (info.encrypted)
                next(WriteResult{WriteStatus::ReadOnly,
                                 {},
                                 tr("The Joplin Server account at %1 uses end-to-end encryption, so Faristol opens it read-only. Edit these notes in Joplin.")
                                     .arg(account.serverUrl)});
            else
                next(std::nullopt);
        },
        [this, next](const Problem &problem) {
            // Joplin reads a missing info.json as a new or damaged target.
            if (problem.httpStatus == 404)
                next(WriteResult{WriteStatus::BackendUnavailable,
                                 {},
                                 tr("The Joplin Server account at %1 has no info.json, so Faristol does not write to it. Sync it once with Joplin Desktop, "
                                    "then try again.")
                                     .arg(account.serverUrl)});
            else
                next(readFailure(problem));
        });
}

void JoplinServerSource::checkParent(const QString &id, bool notebookWrite, WriteNext next)
{
    const WriteResult refused{WriteStatus::InvalidParent, {}, tr("The destination notebook could not be verified on the Joplin Server.")};
    if (!itemId().match(id).hasMatch()) {
        next(refused);
        return;
    }
    fetchItem(
        id,
        [next, notebookWrite, refused](std::optional<Item> item, bool, const QByteArray &) {
            next(writableNotebook(item, notebookWrite) ? std::nullopt : std::optional(refused));
        },
        [this, next](const Problem &problem) {
            next(readFailure(problem));
        });
}

void JoplinServerSource::writeItem(const std::shared_ptr<ItemWrite> &write)
{
    if (!write->current()) {
        finishWrite(write->pending, {WriteStatus::LibraryChanged, {}, tr("The library changed before Faristol could write to the Joplin Server.")});
        return;
    }
    const auto read = [this, write]() {
        // The revision check: the item as the server has it now.
        fetchItem(
            write->id,
            [this, write](std::optional<Item> stored, bool found, const QByteArray &content) {
                auto plan = write->plan(stored, found, content);
                if (plan.refusal)
                    finishWrite(write->pending, std::move(*plan.refusal));
                else if (plan.keep && stored)
                    finishWrite(write->pending, acceptItem(write->id, *stored, content));
                else
                    uploadItem(write, plan.content);
            },
            [this, write](const Problem &problem) {
                finishWrite(write->pending, readFailure(problem));
            });
    };
    checkTarget([this, write, read](std::optional<WriteResult> refused) {
        if (refused) {
            finishWrite(write->pending, std::move(*refused));
        } else if (write->before) {
            write->before([this, write, read](std::optional<WriteResult> stopped) {
                if (stopped)
                    finishWrite(write->pending, std::move(*stopped));
                else
                    read();
            });
        } else {
            read();
        }
    });
}

void JoplinServerSource::uploadItem(const std::shared_ptr<ItemWrite> &write, const QByteArray &content)
{
    const auto planned = parseItem(content, write->id);
    if (!planned) {
        finishWrite(write->pending, {WriteStatus::InvalidRequest, {}, tr("Faristol could not prepare this change for the Joplin Server.")});
        return;
    }
    if (content.size() > maxItemSize) {
        finishWrite(write->pending, {WriteStatus::PayloadTooLarge, {}, tr("The item is too large for the Joplin Server.")});
        return;
    }
    if (!write->current()) {
        finishWrite(write->pending, {WriteStatus::LibraryChanged, {}, tr("The library changed before Faristol could write to the Joplin Server.")});
        return;
    }
    write->pending->uploaded = true;
    upload(
        write->id + u".md"_s,
        content,
        [this, write, item = *planned]() {
            confirmItem(write, item);
        },
        [this, write](const Problem &problem) {
            finishWrite(write->pending, uploadFailure(problem, write->unconfirmed));
        });
}

void JoplinServerSource::confirmItem(const std::shared_ptr<ItemWrite> &write, const Item &planned)
{
    fetchItem(
        write->id,
        [this, write, planned](std::optional<Item> stored, bool, const QByteArray &content) {
            if (!stored || !sameItem(planned, *stored)) {
                finishWrite(write->pending, {WriteStatus::WriteUnconfirmed, {}, write->unconfirmed});
                return;
            }
            auto result = acceptItem(write->id, *stored, content);
            if (write->accepted)
                write->accepted(content);
            finishWrite(write->pending, std::move(result));
        },
        [this, write](const Problem &problem) {
            reportProblem(problem);
            finishWrite(write->pending, {WriteStatus::WriteUnconfirmed, {}, write->unconfirmed});
        });
}

LibrarySource::WriteResult JoplinServerSource::acceptItem(const QString &id, const Item &item, const QByteArray &content)
{
    // The next walk skips the item: the delta lists it with the update time that the library has.
    QVariantList folderRows;
    QVariantList noteRows;
    QStringList removed;
    applyItem(id, item, false, folderRows, noteRows, removed);
    unsaved = true;
    JoplinServerCache::Batch batch;
    if (item.type == noteType)
        batch.items.insert(id, content);
    saveToCache(std::move(batch), true);
    if (item.type == noteType)
        return {WriteStatus::Confirmed, forReader(item.fields), {}};
    return {WriteStatus::Confirmed, item.fields, {}};
}

void JoplinServerSource::upload(const QString &name, const QByteArray &content, std::function<void()> stored, ProblemDone failed)
{
    Request request;
    request.method = "PUT";
    request.path = contentPath(name);
    request.body = content;
    request.contentType = "application/octet-stream";
    call(
        request,
        [stored = std::move(stored)](const Reply &) {
            stored();
        },
        std::move(failed));
}

void JoplinServerSource::uploadBlob(const QString &name, const QByteArray &data, const QString &unconfirmed, WriteNext next)
{
    upload(
        name,
        data,
        [this, name, data, unconfirmed, next]() {
            Request request;
            request.path = contentPath(name);
            request.maxBytes = data.size();
            call(
                request,
                [data, unconfirmed, next](const Reply &reply) {
                    next(reply.body == data ? std::nullopt : std::optional(WriteResult{WriteStatus::WriteUnconfirmed, {}, unconfirmed}));
                },
                [this, unconfirmed, next](const Problem &problem) {
                    reportProblem(problem);
                    next(WriteResult{WriteStatus::WriteUnconfirmed, {}, unconfirmed});
                });
        },
        [this, unconfirmed, next](const Problem &problem) {
            next(uploadFailure(problem, unconfirmed));
        });
}

void JoplinServerSource::removeItem(const QString &name, std::function<void()> then)
{
    Request request;
    request.method = "DELETE";
    request.path = itemPath(name);
    call(
        request,
        [then](const Reply &) {
            then();
        },
        [then](const Problem &problem) {
            if (problem.httpStatus == 404)
                then();
        });
}

void JoplinServerSource::readForWrite(const QString &id, int type, bool live, StillCurrent current, WriteDone done)
{
    const auto pending = startWrite(std::move(done));
    const WriteResult missing{WriteStatus::ItemNotFound, {}, tr("Joplin Server has no such item.")};
    if (!current()) {
        finishWrite(pending, {WriteStatus::LibraryChanged, {}, tr("The selected library changed.")});
        return;
    }
    if (!writable() || !itemId().match(id).hasMatch()) {
        finishWrite(pending, missing);
        return;
    }
    fetchItem(
        id,
        [this, pending, type, live, current, missing](std::optional<Item> item, bool found, const QByteArray &) {
            if (!current())
                finishWrite(pending, {WriteStatus::LibraryChanged, {}, tr("The selected library changed.")});
            else if (item && item->type == type && !(live && flag(item->fields, u"deleted_time"_s)))
                finishWrite(pending, {WriteStatus::Confirmed, type == noteType ? forReader(item->fields) : item->fields, {}});
            else if (found && !item)
                finishWrite(pending, {WriteStatus::BackendUnavailable, {}, tr("The item could not be verified on the Joplin Server.")});
            else
                finishWrite(pending, missing);
        },
        [this, pending](const Problem &problem) {
            finishWrite(pending, readFailure(problem));
        });
}

void JoplinServerSource::readNoteForWrite(const QString &id, StillCurrent current, WriteDone done)
{
    readForWrite(id, noteType, false, std::move(current), std::move(done));
}

void JoplinServerSource::readNotebookForWrite(const QString &id, StillCurrent current, WriteDone done)
{
    readForWrite(id, folderType, true, std::move(current), std::move(done));
}

void JoplinServerSource::readTrashItem(bool notebook, const QString &id, StillCurrent current, WriteDone done)
{
    readForWrite(id, notebook ? folderType : noteType, false, std::move(current), std::move(done));
}

void JoplinServerSource::readTrashMember(bool notebook, const QString &id, StillCurrent current, WriteDone done)
{
    readTrashItem(notebook, id, std::move(current), [done = std::move(done)](WriteResult result) {
        if (result.status == WriteStatus::Confirmed && (flag(result.note, u"encryption_applied"_s) || flag(result.note, u"is_locked"_s)))
            result = {WriteStatus::ReadOnly, {}, {}};
        done(std::move(result));
    });
}

void JoplinServerSource::verifyApiNotebookPath(NotebookPath path, StillCurrent current, PathVerified done)
{
    // The pending write answers once, also when close drops the requests.
    const auto pending = startWrite([done = std::move(done)](const WriteResult &result) {
        done(result.status);
    });
    if (!writable()) {
        finishWrite(pending, {WriteStatus::BackendUnavailable, {}, {}});
        return;
    }
    verifyPathFrom(std::move(path), std::move(current), pending);
}

void JoplinServerSource::verifyPathFrom(NotebookPath path, StillCurrent current, const std::shared_ptr<PendingWrite> &pending)
{
    if (!current()) {
        finishWrite(pending, {WriteStatus::LibraryChanged, {}, {}});
        return;
    }
    if (path.isEmpty()) {
        finishWrite(pending, {WriteStatus::Confirmed, {}, {}});
        return;
    }
    const auto entry = path.takeFirst();
    const auto &id = entry.first;
    const auto parent = entry.second;
    if (!itemId().match(id).hasMatch()) {
        finishWrite(pending, {WriteStatus::ItemNotFound, {}, {}});
        return;
    }
    fetchItem(
        id,
        [this, parent, path, current, pending](std::optional<Item> item, bool, const QByteArray &) {
            if (!item || item->type != folderType || flag(item->fields, u"deleted_time"_s) || item->fields.value(u"parent_id"_s).toString() != parent)
                finishWrite(pending, {WriteStatus::ItemNotFound, {}, {}});
            else
                verifyPathFrom(path, current, pending);
        },
        [this, pending](const Problem &problem) {
            finishWrite(pending, readFailure(problem));
        });
}

void JoplinServerSource::writeNote(NoteWrite write, StillCurrent current, WriteDone done)
{
    if (const auto refused = writeRefusal()) {
        done(*refused);
        return;
    }
    // The editor saves the title and the body; a move goes through moveNote. The API may move a
    // note in the same write.
    if (!write.fromApi) {
        write.edits.remove(u"parent_id"_s);
        if (!write.edits.contains(u"title"_s) && !write.edits.contains(u"body"_s))
            write.edits.clear();
    }
    const auto title = write.edits.value(u"title"_s);
    const auto body = write.edits.value(u"body"_s);
    const bool creating = !write.fromApi && write.original.isEmpty();
    if (write.edits.isEmpty() || (!creating && write.id.isEmpty()) || ((creating || title.isValid()) && title.typeId() != QMetaType::QString)
        || ((creating || body.isValid()) && body.typeId() != QMetaType::QString)) {
        done({WriteStatus::InvalidRequest, {}, tr("The draft is missing its original note or edited content.")});
        return;
    }
    if (!validTitle(title.toString())) {
        done({WriteStatus::InvalidRequest, {}, tr("A note title cannot contain a line break.")});
        return;
    }
    if (creating)
        createNote(write.notebook, title.toString(), body.toString(), std::move(current), std::move(done));
    else
        updateNote(write, std::move(current), std::move(done));
}

void JoplinServerSource::updateNote(const NoteWrite &write, StillCurrent current, WriteDone done)
{
    auto item = std::make_shared<ItemWrite>();
    item->id = write.id;
    item->current = std::move(current);
    item->pending = startWrite(std::move(done));
    item->unconfirmed =
        tr("Faristol could not confirm the save on the Joplin Server. Your draft stays available. Check the note in Joplin before you save again.");
    // Only the API moves a note in a write (see writeNote).
    const auto destination = write.edits.value(u"parent_id"_s).toString();
    if (!destination.isEmpty()) {
        item->before = [this, destination](WriteNext next) {
            checkParent(destination, false, std::move(next));
        };
    }
    item->plan = [this, write, destination](const std::optional<Item> &stored, bool, const QByteArray &content) {
        const auto unverified = tr("The draft’s original note could not be verified in its notebook.");
        if (!stored || stored->type != noteType)
            return ItemWrite::refuse(WriteStatus::ItemNotFound, unverified);
        const auto &fields = stored->fields;
        const auto reader = forReader(fields);
        if (write.authorize) {
            if (const auto status = write.authorize(reader); status != WriteStatus::Confirmed)
                return ItemWrite::refuse(status);
        }
        if (flag(fields, u"encryption_applied"_s))
            return ItemWrite::refuse(WriteStatus::ReadOnly, tr("This note is encrypted, so Faristol cannot save it. Edit it in Joplin."));
        if (!write.fromApi && write.original.value(u"parent_id"_s).toString() != write.notebook)
            return ItemWrite::refuse(WriteStatus::InvalidRequest, unverified);
        if (!write.fromApi && fields.value(u"parent_id"_s).toString() != write.notebook)
            return ItemWrite::refuse(WriteStatus::StaleRevision,
                                     tr("This note moved on the Joplin Server. Reload to see the current version. Your draft stays available."));
        // Another client that moves the note to the Trash, or out of it, changes the note too, also
        // when it keeps the update time. So the revision check comes before the Trash check.
        const bool trashChanged = !write.fromApi && fields.value(u"deleted_time"_s).toLongLong() != write.original.value(u"deleted_time"_s).toLongLong();
        if (trashChanged || !matchesRevision(write, reader))
            return ItemWrite::refuse(
                WriteStatus::StaleRevision,
                tr("This note changed on the Joplin Server, so Faristol did not save it. Reload to see the current version. Your draft stays available."));
        // The editor saves no draft of a note that was in the Trash when it opened.
        if (!write.fromApi && flag(fields, u"deleted_time"_s))
            return ItemWrite::refuse(WriteStatus::InvalidRequest, unverified);
        if (!reader.value(u"editable"_s).toBool())
            return ItemWrite::refuse(WriteStatus::ReadOnly, tr("Faristol cannot save this note. Edit it in Joplin."));
        // The server's item keeps every property that the write does not change.
        const auto title = write.edits.value(u"title"_s, fields.value(u"title"_s)).toString();
        const auto body = write.edits.value(u"body"_s, fields.value(u"body"_s)).toString();
        const auto edited = editedNoteContent(content, title, body, nextTime(fields), destination);
        return edited ? ItemWrite::upload(*edited) : ItemWrite::refuse(WriteStatus::InvalidRequest, unverified);
    };
    writeItem(item);
}

void JoplinServerSource::createNote(const QString &folder, const QString &title, const QString &body, StillCurrent current, WriteDone done)
{
    const bool retrying = !unconfirmedCreate.isEmpty();
    const auto id = retrying ? unconfirmedCreate : newItemId();
    if (!retrying)
        unconfirmedUploads.clear();
    auto item = std::make_shared<ItemWrite>();
    item->id = id;
    item->current = std::move(current);
    item->pending = startWrite([this, id, done = std::move(done)](WriteResult result) {
        if (result.status == WriteStatus::Confirmed && unconfirmedCreate == id) {
            unconfirmedCreate.clear();
            unconfirmedUploads.clear();
        }
        done(std::move(result));
    });
    item->unconfirmed = tr("Faristol could not confirm the new note on the Joplin Server. Your draft stays available. Save again to check it.");
    item->before = [this, folder](WriteNext next) {
        checkParent(folder, false, std::move(next));
    };
    item->plan = [this, id, folder, title, body, retrying](const std::optional<Item> &stored, bool found, const QByteArray &content) {
        std::optional<QByteArray> planned;
        if (!found) {
            unconfirmedCreate = id;
            planned = newNoteContent(id, folder, title, body, QDateTime::currentMSecsSinceEpoch());
        } else if (!retrying) {
            return ItemWrite::refuse(WriteStatus::WriteUnconfirmed,
                                     tr("Faristol could not save the new note because the Joplin Server holds another item with its ID. Copy your draft, "
                                        "then open the library again."));
        } else {
            // Only an earlier save of this draft can have stored the note, but another client can
            // have changed it since then. The note is ours only while the server holds an item
            // that an earlier save uploaded.
            const bool ours = stored && unconfirmedUploads.contains(itemDigest(*stored)) && stored->type == noteType
                && stored->fields.value(u"parent_id"_s).toString() == folder && forReader(stored->fields).value(u"editable"_s).toBool();
            if (!ours)
                return ItemWrite::refuse(WriteStatus::StaleRevision,
                                         tr("The new note changed on the Joplin Server after an earlier save stored it, so Faristol did not replace it. "
                                            "Your draft stays available. Copy your draft, then check the note in Joplin."));
            planned = editedNoteContent(content, title, body, nextTime(stored->fields));
        }
        const auto parsed = planned ? parseItem(*planned, id) : std::nullopt;
        if (!parsed)
            return ItemWrite::refuse(WriteStatus::InvalidRequest, tr("Faristol could not prepare this change for the Joplin Server."));
        // The server can hold this upload even when Faristol cannot confirm it.
        unconfirmedUploads.insert(itemDigest(*parsed));
        return ItemWrite::upload(*planned);
    };
    writeItem(item);
}

void JoplinServerSource::writePlannedCreate(PlannedCreate plan, bool confirmOnly, StillCurrent current, WriteDone done)
{
    if (!current()) {
        done({WriteStatus::LibraryChanged, {}, tr("The selected library changed.")});
        return;
    }
    if (const auto refused = writeRefusal()) {
        done(*refused);
        return;
    }
    if (!validTitle(plan.title)) {
        done({WriteStatus::InvalidRequest, {}, tr("An item title cannot contain a line break.")});
        return;
    }
    if (!itemId().match(plan.id).hasMatch()) {
        done({WriteStatus::InvalidRequest, {}, tr("The planned item ID is not a Joplin item ID.")});
        return;
    }
    if (plan.kind == CreateKind::Attachment) {
        createPlannedResource(plan, confirmOnly, std::move(current), std::move(done));
        return;
    }
    const bool notebook = plan.kind == CreateKind::Notebook;
    auto item = std::make_shared<ItemWrite>();
    item->id = plan.id;
    item->current = std::move(current);
    item->pending = startWrite(std::move(done));
    item->unconfirmed = notebook ? tr("Faristol could not confirm notebook creation on the Joplin Server. Check the notebook in Joplin before you try again.")
                                 : tr("Faristol could not confirm the new note on the Joplin Server. Check the note in Joplin before you try again.");
    if (!notebook || !plan.parent.isEmpty()) {
        item->before = [this, parent = plan.parent, notebook](WriteNext next) {
            checkParent(parent, notebook, std::move(next));
        };
    }
    item->plan = [this, plan, notebook](const std::optional<Item> &stored, bool found, const QByteArray &) {
        const auto time = QDateTime::currentMSecsSinceEpoch();
        if (!found)
            return ItemWrite::upload(notebook ? newFolderContent(plan.id, plan.parent, plan.title, time)
                                              : newNoteContent(plan.id, plan.parent, plan.title, plan.body, time));
        // An earlier try of the same plan stored the item.
        const auto &fields = stored ? stored->fields : QVariantMap();
        const bool matches = stored && stored->type == (notebook ? folderType : noteType) && fields.value(u"parent_id"_s).toString() == plan.parent
            && fields.value(u"title"_s).toString() == plan.title && !flag(fields, u"deleted_time"_s) && !flag(fields, u"encryption_applied"_s)
            && fields.value(u"share_id"_s).toString().isEmpty()
            && (notebook ? !flag(fields, u"is_shared"_s) && !flag(fields, u"is_locked"_s)
                         : forReader(fields).value(u"editable"_s).toBool() && fields.value(u"body"_s).toString() == plan.body);
        if (matches)
            return ItemWrite::keepStored();
        return ItemWrite::refuse(WriteStatus::RecoveryRequired, tr("The planned item ID is occupied by a different item on the Joplin Server."));
    };
    writeItem(item);
}

void JoplinServerSource::createPlannedResource(const PlannedCreate &plan, bool confirmOnly, StillCurrent current, WriteDone done)
{
    const auto mismatch = tr("The planned attachment does not match the item on the Joplin Server.");
    auto item = std::make_shared<ItemWrite>();
    item->id = plan.id;
    item->current = std::move(current);
    item->pending = startWrite([plan, done = std::move(done)](WriteResult result) {
        // The answer of a sync folder: the attachment's ID, title and MIME type.
        if (result.status == WriteStatus::Confirmed)
            result.note = {{u"id"_s, plan.id}, {u"title"_s, plan.title}, {u"mime"_s, plan.mime}};
        done(std::move(result));
    });
    item->unconfirmed = tr("The Joplin Server did not confirm the planned attachment.");
    // The file goes first, as createResource sends it, so no client reads an item whose file is
    // missing. The item as the server has it decides whether a missing file may still go.
    item->before = [this, plan, confirmOnly, mismatch, current = item->current, pending = item->pending](WriteNext next) {
        fetchItem(
            plan.id,
            [this, plan, confirmOnly, mismatch, current, pending, next](std::optional<Item> stored, bool found, const QByteArray &) {
                if (found && !matchesPlannedResource(stored, plan))
                    next(WriteResult{WriteStatus::RecoveryRequired, {}, mismatch});
                else if (!current())
                    next(WriteResult{WriteStatus::LibraryChanged, {}, tr("The library changed before Faristol could write to the Joplin Server.")});
                else
                    storePlannedBlob(plan, confirmOnly, found, pending, next);
            },
            [this, next](const Problem &problem) {
                next(readFailure(problem));
            });
    };
    item->plan = [plan, confirmOnly, mismatch](const std::optional<Item> &stored, bool found, const QByteArray &) {
        if (found)
            return matchesPlannedResource(stored, plan) ? ItemWrite::keepStored() : ItemWrite::refuse(WriteStatus::RecoveryRequired, mismatch);
        if (confirmOnly)
            return ItemWrite::refuse(WriteStatus::RecoveryRequired, mismatch);
        return ItemWrite::upload(newResourceContent(plan.id, plan.title, plan.mime, plan.extension, plan.dataSize(), QDateTime::currentMSecsSinceEpoch()));
    };
    // The cache keeps a file that is in memory, so the note shows it offline too.
    if (!plan.staged.file) {
        item->accepted = [this, id = plan.id, data = plan.data](const QByteArray &content) {
            cache.storeResource(id, content, data);
        };
    }
    writeItem(item);
}

void JoplinServerSource::storePlannedBlob(const PlannedCreate &plan,
                                          bool confirmOnly,
                                          bool itemFound,
                                          const std::shared_ptr<PendingWrite> &pending,
                                          WriteNext next)
{
    const WriteResult mismatch{WriteStatus::RecoveryRequired, {}, tr("The planned attachment does not match the file on the Joplin Server.")};
    const auto unconfirmed = tr("The Joplin Server did not confirm the planned attachment.");
    const auto name = u".resource/"_s + plan.id;
    Request request;
    request.path = contentPath(name);
    // A larger file is not the planned one.
    request.maxBytes = plan.dataSize();
    call(
        request,
        [plan, mismatch, next](const Reply &reply) {
            const bool same = reply.body.size() == plan.dataSize() && QCryptographicHash::hash(reply.body, QCryptographicHash::Sha256) == plan.dataDigest();
            next(same ? std::nullopt : std::optional(mismatch));
        },
        [this, plan, confirmOnly, itemFound, pending, mismatch, unconfirmed, name, next](const Problem &problem) {
            if (problem.status == WriteStatus::PayloadTooLarge) {
                next(mismatch);
                return;
            }
            if (problem.httpStatus != 404) {
                next(readFailure(problem));
                return;
            }
            // An item without its file, or a confirmation, never uploads a file.
            if (confirmOnly || itemFound) {
                next(mismatch);
                return;
            }
            // An API upload is at most maxResourceSize bytes, so it fits in memory.
            auto data = plan.data;
            if (plan.staged.file) {
                QFile staged(plan.staged.file->fileName());
                if (!staged.open(QIODevice::ReadOnly)) {
                    next(WriteResult{WriteStatus::WriteUnconfirmed, {}, unconfirmed});
                    return;
                }
                data = staged.readAll();
            }
            if (data.size() != plan.dataSize()) {
                next(WriteResult{WriteStatus::WriteUnconfirmed, {}, unconfirmed});
                return;
            }
            pending->uploaded = true;
            uploadBlob(name, data, unconfirmed, next);
        });
}

void JoplinServerSource::writeNotebook(const QString &id, const QVariantMap &edits, const QByteArray &ifMatch, StillCurrent current, WriteDone done)
{
    if (!current()) {
        done({WriteStatus::LibraryChanged, {}, {}});
        return;
    }
    if (const auto refused = writeRefusal()) {
        done(*refused);
        return;
    }
    auto item = std::make_shared<ItemWrite>();
    item->id = id;
    item->current = std::move(current);
    item->pending = startWrite(std::move(done));
    item->unconfirmed = tr("Faristol could not confirm the notebook changes on the Joplin Server. Check the notebook in Joplin before you try again.");
    const auto parent = edits.value(u"parent_id"_s);
    if (!parent.toString().isEmpty()) {
        item->before = [this, parent = parent.toString()](WriteNext next) {
            checkParent(parent, true, std::move(next));
        };
    }
    item->plan = [edits, ifMatch, parent](const std::optional<Item> &stored, bool, const QByteArray &content) {
        if (!stored || stored->type != folderType)
            return ItemWrite::refuse(WriteStatus::ItemNotFound);
        const auto &fields = stored->fields;
        if (flag(fields, u"encryption_applied"_s))
            return ItemWrite::refuse(WriteStatus::ReadOnly);
        if (noteETag(fields) != ifMatch)
            return ItemWrite::refuse(WriteStatus::StaleRevision);
        auto text = splitItem(content);
        const auto title = edits.value(u"title"_s, fields.value(u"title"_s)).toString();
        if (!text || title.isEmpty() || !validTitle(title))
            return ItemWrite::refuse(WriteStatus::InvalidRequest);
        text->title = title;
        if (parent.isValid())
            setItemProperty(text->properties, u"parent_id"_s, parent.toString());
        const auto stamp = joplinTime(nextTime(fields));
        setItemProperty(text->properties, u"updated_time"_s, stamp);
        setItemProperty(text->properties, u"user_updated_time"_s, stamp);
        return ItemWrite::upload(serializeItem(*text));
    };
    writeItem(item);
}

LibrarySource::WriteStatus JoplinServerSource::trashWriteStatus() const
{
    const auto refused = writeRefusal();
    return refused ? refused->status : WriteStatus::Confirmed;
}

void JoplinServerSource::writeTrashItem(const TrashStep &step, StillCurrent current, WriteDone done)
{
    if (!current()) {
        done({WriteStatus::LibraryChanged, {}, {}});
        return;
    }
    if (const auto refused = writeRefusal()) {
        done({refused->status, {}, {}});
        return;
    }
    auto item = std::make_shared<ItemWrite>();
    item->id = step.id;
    item->current = std::move(current);
    item->pending = startWrite(std::move(done));
    item->unconfirmed = tr("Faristol could not confirm the Trash change on the Joplin Server.");
    item->plan = [this, step](const std::optional<Item> &stored, bool, const QByteArray &content) {
        const auto proof = [this, &step](const QVariantMap &fields) {
            return noteETag(step.notebook ? fields : forReader(fields));
        };
        if (!stored || stored->type != (step.notebook ? folderType : noteType) || proof(stored->fields) != step.before)
            return ItemWrite::refuse(WriteStatus::RecoveryRequired);
        if (flag(stored->fields, u"encryption_applied"_s))
            return ItemWrite::refuse(WriteStatus::ReadOnly);
        auto text = splitItem(content);
        if (!text)
            return ItemWrite::refuse(WriteStatus::RecoveryRequired);
        setItemProperty(text->properties, u"deleted_time"_s, QString::number(step.deletedTime));
        if (step.parent != step.originalParent)
            setItemProperty(text->properties, u"parent_id"_s, step.parent);
        const auto stamp = joplinTime(step.updatedTime);
        setItemProperty(text->properties, u"updated_time"_s, stamp);
        setItemProperty(text->properties, u"user_updated_time"_s, stamp);
        auto updated = serializeItem(*text);
        const auto planned = parseItem(updated, step.id);
        if (!planned || proof(planned->fields) != step.after)
            return ItemWrite::refuse(WriteStatus::RecoveryRequired);
        return ItemWrite::upload(std::move(updated));
    };
    writeItem(item);
}

void JoplinServerSource::createResource(QByteArray data, QVariantMap file, int requestId)
{
    const auto id = newItemId();
    // The uploads that were sent, so a failure deletes what they may have stored.
    struct Sent {
        bool file = false;
        bool item = false;
    };
    const auto sent = std::make_shared<Sent>();
    const auto pending = startWrite([this, id, requestId, sent, expected = generation](const WriteResult &result) {
        if (result.status == WriteStatus::Confirmed) {
            Q_EMIT resourceCreated(requestId, {{u"id"_s, id}, {u"title"_s, result.note.value(u"title"_s)}, {u"mime"_s, result.note.value(u"mime"_s)}});
            return;
        }
        if (expected == generation && sent->file) {
            // Joplin deletes the item of a resource before its file, so no client reads an item
            // whose file is gone.
            const auto removeFile = [this, id]() {
                removeItem(u".resource/"_s + id, [] { });
            };
            if (sent->item)
                removeItem(id + u".md"_s, removeFile);
            else
                removeFile();
        }
        Q_EMIT resourceCreateFailed(requestId, result.reason);
    });
    // The answer waits for the event loop, as from the other sources.
    later([this, id, data, file, pending, sent]() {
        if (const auto refused = writeRefusal()) {
            finishWrite(pending, {refused->status, {}, tr("Faristol cannot add attachments to this Joplin Server library.")});
            return;
        }
        const auto unsaved = tr("Faristol could not store the file on the Joplin Server. Your draft stays available.");
        auto item = std::make_shared<ItemWrite>();
        item->id = id;
        item->current = [] {
            return true;
        };
        item->pending = pending;
        item->unconfirmed = unsaved;
        // Joplin uploads the file before the item, so no client reads an item whose file is missing.
        item->before = [this, id, data, unsaved, pending, sent](WriteNext next) {
            pending->uploaded = true;
            sent->file = true;
            uploadBlob(u".resource/"_s + id, data, unsaved, std::move(next));
        };
        item->plan = [id, file, size = data.size(), unsaved, sent](const std::optional<Item> &, bool found, const QByteArray &) {
            if (found)
                return ItemWrite::refuse(WriteStatus::WriteUnconfirmed, unsaved);
            sent->item = true;
            return ItemWrite::upload(newResourceContent(id,
                                                        file.value(u"title"_s).toString(),
                                                        file.value(u"mime"_s).toString(),
                                                        file.value(u"extension"_s).toString(),
                                                        size,
                                                        QDateTime::currentMSecsSinceEpoch()));
        };
        // The cache keeps the file, so the note shows it offline too.
        item->accepted = [this, id, data](const QByteArray &content) {
            cache.storeResource(id, content, data);
        };
        writeItem(item);
    });
}
