#include "Library.h"
#include "LibraryDesktopRequests.h"
#include "NotebookMove.h"
#include <QMetaEnum>
#include <QPointer>
#include <memory>

using namespace Qt::StringLiterals;

namespace
{
using Status = LibrarySource::WriteStatus;
using LibraryDesktopRequests::newRequestId;
using LibraryDesktopRequests::retryable;
using NotebookMove::Refusal;

const auto parentKey = u"parent_id"_s;
const auto titleKey = u"title"_s;

// The status of a check, and why it refuses a move, or empty for Confirmed.
struct Checked {
    Status status;
    QString reason;
};

Checked refuse(Status status)
{
    return {status, Library::notebookMoveReason(status)};
}

// The refusal of a notebook that Faristol may not write, with its own reason for a shared one.
Checked refuseUnwritable(const QVariantMap &notebook, bool sharesEnforced, Status status)
{
    const bool shared = notebook.value(u"is_shared"_s).toBool() || (!sharesEnforced && !notebook.value(u"share_id"_s).toString().isEmpty());
    return shared ? Checked{status, Library::tr("Faristol cannot move a shared notebook in this library, or move a notebook into one.")} : refuse(status);
}

// The rules of NotebookMove for a move of the notebook `id` into `parentId`, with the reason that
// the person reads.
Checked checkMove(const LibrarySource::NotebookTree &tree, const QString &id, const QString &parentId, bool sharesEnforced)
{
    const auto notebooks = NotebookMove::liveNotebooks(tree);
    if (!notebooks)
        return refuse(Status::BackendUnavailable);
    const auto notebook = notebooks->rows.value(id);
    if (notebook.isEmpty())
        return refuse(Status::ItemNotFound);
    // checkSubtree covers the notebook too, but its reason is about the contents.
    if (!NotebookMove::writable(notebook, sharesEnforced) || notebook.value(u"is_shared"_s).toBool())
        return refuseUnwritable(notebook, sharesEnforced, Status::ReadOnly);
    switch (NotebookMove::checkDestination(*notebooks, id, parentId, sharesEnforced)) {
    case Refusal::None:
        break;
    case Refusal::DestinationInsideNotebook:
        return {Status::InvalidParent, Library::tr("A notebook cannot move into itself or into a notebook inside it.")};
    case Refusal::CrossShare:
        return {Status::ReadOnly, LibrarySource::crossShareReason()};
    case Refusal::UnwritableDestination:
    case Refusal::UnwritableSubtree:
        return refuseUnwritable(notebooks->rows.value(parentId), sharesEnforced, Status::InvalidParent);
    }
    if (NotebookMove::checkSubtree(*notebooks, tree.notes, id, sharesEnforced) != Refusal::None)
        return {Status::ReadOnly, Library::tr("Faristol cannot move this notebook. A note or notebook inside it is locked, encrypted or shared.")};
    return {Status::Confirmed, {}};
}
}

QString Library::moveNotebook(const QString &notebookId, const QString &parentId, const QString &retryKey)
{
    const auto requestId = newRequestId(retryKey);
    const auto libraryId = mutationLibraryId();
    const auto row = notebooks()->get(notebookId).toMap();
    NotebookMoveRequest request{notebookId, parentId, row.value(titleKey).toString()};
    if (!canTrash()) {
        const auto refused = activeSource() ? Status::ReadOnly : Status::BackendUnavailable;
        finishNotebookMove(requestId, request, refused, notebookMoveReason(refused));
        return requestId;
    }
    // The rows can be older than the source, so verifyNotebookMove checks a fresh tree again.
    if (const auto checked = checkMove({notebooks()->rows(), notes()->rows()}, notebookId, parentId, canEditShared()); checked.status != Status::Confirmed) {
        finishNotebookMove(requestId, request, checked.status, checked.reason);
        return requestId;
    }
    // A retry of a known request continues it, even when the rows show the notebook in its new place.
    if (!notebookMoveRevisions.contains(requestId) && row.value(parentKey).toString() == parentId) {
        finishNotebookMove(requestId,
                           request,
                           Status::InvalidParent,
                           parentId.isEmpty() ? tr("The notebook is already at the top level.") : tr("The notebook is already in that notebook."));
        return requestId;
    }
    // The source can already have the notebook in the trash, and would then report it as missing.
    if (const auto pending = notebookMovePending(notebookId, parentId); pending != Status::Confirmed) {
        finishNotebookMove(requestId, request, pending, notebookMoveReason(pending));
        return requestId;
    }
    auto read = [self = QPointer(this), libraryId, requestId, request](LibrarySource::WriteResult item) mutable {
        if (!self)
            return;
        if (item.status != Status::Confirmed)
            return self->finishNotebookMove(requestId, request, item.status, notebookMoveReason(item.status));
        if (const auto title = item.note.value(titleKey).toString(); !title.isEmpty())
            request.title = title;
        // As in moveNote, the journal ties the key to the first etag, so a retry sends it again.
        const auto etag = item.etag.isEmpty() ? LibrarySource::noteETag(item.note) : item.etag;
        const auto ifMatch = self->notebookMoveRevisions.value(requestId, etag);
        self->notebookMoveRevisions.insert(requestId, ifMatch);
        self->changeNotebookParent(libraryId, requestId, request, ifMatch);
    };
    activeSource()->readNotebookForWrite(notebookId, stillCurrent(libraryId), std::move(read));
    return requestId;
}

LibrarySource::WriteStatus Library::notebookMovePending(const QString &notebookId, const QString &parentId) const
{
    auto pending = pendingTrash({}, notebookId, TrashIntersection::WriteTree);
    if (pending == Status::Confirmed && !parentId.isEmpty())
        pending = pendingTrash({}, parentId, TrashIntersection::Notebook);
    // As in changeParent, the move itself has not started.
    return pending == Status::WriteUnconfirmed ? Status::OperationInProgress : pending;
}

void Library::changeNotebookParent(quint64 libraryId, const QString &requestId, const NotebookMoveRequest &request, const QByteArray &ifMatch)
{
    const auto self = QPointer(this);
    const auto authorize = [self, libraryId, id = request.id, parentId = request.parentId](const QVariantMap &) {
        if (!self || libraryId != self->mutationLibraryId())
            return Status::LibraryChanged;
        if (self->syncFolderReadOnly())
            return Status::ReadOnly;
        return self->notebookMovePending(id, parentId);
    };
    // Why verifyNotebookMove refused the move. One status can have more than one reason.
    const auto refusal = std::make_shared<QString>();
    const auto verify = [self, libraryId, request, refusal](const QStringList &notebookIds, std::function<void(Status)> done) {
        if (!self)
            return done(Status::LibraryChanged);
        self->verifyNotebookMove(libraryId, request, notebookIds, [refusal, done = std::move(done)](Status checked, const QString &reason) {
            *refusal = reason;
            done(checked);
        });
    };
    const auto done = [self, requestId, request, refusal](ApiWriteResult result) {
        if (!self)
            return;
        if (!retryable(result.status))
            self->notebookMoveRevisions.remove(requestId);
        self->finishNotebookMove(requestId, request, result.status, refusal->isEmpty() ? notebookMoveReason(result.status) : *refusal);
    };
    patchFromApi(libraryId,
                 LibraryDesktopRequests::desktopClient(),
                 requestId.toLatin1(),
                 {true, request.id, {{parentKey, request.parentId}}, ifMatch, authorize},
                 verify,
                 {},
                 done);
}

void Library::verifyNotebookMove(quint64 libraryId,
                                 const NotebookMoveRequest &request,
                                 const QStringList &notebookIds,
                                 const std::function<void(LibrarySource::WriteStatus, const QString &)> &done)
{
    const auto checkTree = [self = QPointer(this), libraryId, request, done](Status read, const LibrarySource::NotebookTree &tree) {
        if (!self || libraryId != self->mutationLibraryId())
            return done(Status::LibraryChanged, {});
        if (read != Status::Confirmed)
            return done(read, {});
        const auto checked = checkMove(tree, request.id, request.parentId, self->canEditShared());
        done(checked.status, checked.reason);
    };
    verifyNotebookPaths(libraryId, notebookIds, [self = QPointer(this), libraryId, checkTree, done](Status verified) {
        if (!self || libraryId != self->mutationLibraryId())
            return done(Status::LibraryChanged, {});
        if (verified == Status::ItemNotFound)
            return done(Status::InvalidParent, tr("Faristol cannot confirm where the notebook or its target is now. Check the library, then try again."));
        if (verified != Status::Confirmed)
            return done(verified, {});
        self->activeSource()->readNotebookTree(self->stillCurrent(libraryId), checkTree);
    });
}

void Library::finishNotebookMove(const QString &requestId, const NotebookMoveRequest &request, Status status, const QString &reason)
{
    const QVariantMap entry{{u"ok"_s, status == Status::Confirmed},
                            {u"id"_s, request.id},
                            {titleKey, request.title},
                            {u"parentId"_s, request.parentId},
                            {u"status"_s, QString::fromLatin1(QMetaEnum::fromType<Status>().valueToKey(int(status)))},
                            {u"reason"_s, reason},
                            {u"unconfirmed"_s, status == Status::WriteUnconfirmed}};
    QMetaObject::invokeMethod(
        this,
        [this, requestId, entry] {
            Q_EMIT notebookMoveFinished(requestId, entry);
        },
        Qt::QueuedConnection);
}

QString Library::notebookMoveReason(Status status)
{
    switch (status) {
    case Status::Confirmed:
        return {};
    case Status::StaleRevision:
        return tr("The notebook changed after Faristol read it. Try again.");
    case Status::ItemNotFound:
        return tr("The notebook is no longer in this library.");
    case Status::InvalidParent:
        return tr("Faristol cannot move the notebook there. The target notebook may be missing, read-only, encrypted, shared or in the Trash.");
    case Status::ReadOnly:
    case Status::PermissionDenied:
    case Status::RestoreParentUnavailable:
        return tr("Faristol cannot move this notebook. It may be read-only, encrypted, shared or in the Trash.");
    case Status::InvalidState:
        return tr("The notebook cannot move in its current state.");
    case Status::BackendUnavailable:
        return tr("The library is unavailable. Try again later.");
    case Status::WriteUnconfirmed:
        return tr("Faristol could not confirm that the move finished.");
    case Status::LibraryChanged:
        return tr("The library changed before the move finished.");
    case Status::OperationInProgress:
        return tr("A change to one of these notebooks is still running. Try again in a moment.");
    case Status::RecoveryRequired:
        return tr("An earlier move of this notebook was interrupted, and Faristol cannot finish it safely. Check the notebook in Joplin.");
    case Status::AuthenticationRequired:
        return tr("Faristol is not connected to the library.");
    case Status::BackendSignInRequired:
        return tr("Sign in to the library again, then try again.");
    case Status::PreconditionRequired:
    case Status::InvalidRequest:
    case Status::IdempotencyKeyReused:
    case Status::PayloadTooLarge:
    case Status::AttachmentTooLarge:
        return tr("Faristol could not move the notebook.");
    }
    return tr("Faristol could not move the notebook.");
}
