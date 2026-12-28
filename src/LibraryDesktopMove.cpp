#include "Library.h"
#include "LibraryDesktopRequests.h"
#include <QMetaEnum>
#include <QPointer>
#include <memory>

using namespace Qt::StringLiterals;

namespace
{
using Status = LibrarySource::WriteStatus;
using LibraryDesktopRequests::newRequestId;
using LibraryDesktopRequests::retryable;

const auto parentKey = u"parent_id"_s;

bool live(const QVariantMap &item)
{
    return !item.isEmpty() && item.value(u"deleted_time"_s).toLongLong() == 0;
}
}

QString Library::moveNote(const QString &noteId, const QString &notebookId, const QString &retryKey)
{
    const auto requestId = newRequestId(retryKey);
    const auto libraryId = mutationLibraryId();
    const auto row = notes()->get(noteId).toMap();
    MoveRequest request{noteId, notebookId, row.value(u"title"_s).toString()};
    if (const auto refused = moveRefusal(noteId, notebookId); refused != Status::Confirmed) {
        finishMove(requestId, request, refused, moveReason(refused));
        return requestId;
    }
    // A source without the capability refuses every shared item already, with its own reason.
    if (canEditShared() && LibrarySource::movesAcrossShares(row, notebookId, notebooks()->get(notebookId).toMap())) {
        finishMove(requestId, request, Status::ReadOnly, LibrarySource::crossShareReason());
        return requestId;
    }
    // A retry of a known request continues it, even when the rows show the note in its new notebook.
    if (!moveRevisions.contains(requestId) && row.value(parentKey).toString() == notebookId) {
        finishMove(requestId, request, Status::InvalidParent, tr("The note is already in that notebook."));
        return requestId;
    }
    auto read = [self = QPointer(this), libraryId, requestId, request](LibrarySource::WriteResult item) mutable {
        if (!self)
            return;
        if (const auto title = item.note.value(u"title"_s).toString(); !title.isEmpty())
            request.title = title;
        if (item.status != Status::Confirmed)
            return self->finishMove(requestId, request, item.status, moveReason(item.status));
        // The pipeline compares ifMatch with the etag of this same read of the note. The journal ties
        // the key to the first etag, so a retry with the same key sends that etag again.
        const auto etag = item.etag.isEmpty() ? LibrarySource::noteETag(item.note) : item.etag;
        const auto ifMatch = self->moveRevisions.value(requestId, etag);
        self->moveRevisions.insert(requestId, ifMatch);
        self->changeParent(libraryId, requestId, std::move(request), ifMatch);
    };
    activeSource()->readNoteForWrite(noteId, stillCurrent(libraryId), std::move(read));
    return requestId;
}

LibrarySource::WriteStatus Library::moveRefusal(const QString &noteId, const QString &notebookId) const
{
    if (!canTrash())
        return activeSource() ? Status::ReadOnly : Status::BackendUnavailable;
    if (!LibrarySource::validResourceId(noteId))
        return Status::ItemNotFound;
    return LibrarySource::validResourceId(notebookId) ? Status::Confirmed : Status::InvalidParent;
}

void Library::changeParent(quint64 libraryId, const QString &requestId, MoveRequest request, const QByteArray &ifMatch)
{
    const auto self = QPointer(this);
    const auto authorize = [self, libraryId, noteId = request.id, notebookId = request.notebookId](const QVariantMap &) {
        if (!self || libraryId != self->mutationLibraryId())
            return Status::LibraryChanged;
        if (self->syncFolderReadOnly())
            return Status::ReadOnly;
        // An empty root is the whole library. pendingTrash answers WriteUnconfirmed while a trash batch
        // that touches the note or the destination is unsettled. The move itself has not started, so
        // report a change that is still running instead of a move that may have landed.
        const auto pending = [](Status status) {
            return status == Status::WriteUnconfirmed ? Status::OperationInProgress : status;
        };
        if (const auto note = pending(self->pendingTrash({}, noteId, TrashIntersection::Note)); note != Status::Confirmed)
            return note;
        return pending(self->pendingTrash({}, notebookId, TrashIntersection::Notebook));
    };
    // The pipeline verifies the note's notebook and the destination together, so a missing path is
    // reported as a refusal of the destination.
    const auto pathRefused = std::make_shared<bool>(false);
    const auto verify = [self, libraryId, pathRefused](const QStringList &notebookIds, std::function<void(Status)> done) {
        if (!self)
            return done(Status::LibraryChanged);
        self->verifyNotebookPaths(libraryId, notebookIds, [pathRefused, done = std::move(done)](Status checked) {
            if (checked == Status::ItemNotFound)
                *pathRefused = true;
            done(checked);
        });
    };
    const auto done = [self, requestId, request, pathRefused](ApiWriteResult result) {
        if (!self)
            return;
        if (!retryable(result.status))
            self->moveRevisions.remove(requestId);
        const bool destination = *pathRefused && result.status == Status::ItemNotFound;
        self->finishMove(requestId, request, result.status, moveReason(destination ? Status::InvalidParent : result.status));
    };
    patchFromApi(libraryId,
                 LibraryDesktopRequests::desktopClient(),
                 requestId.toLatin1(),
                 {false, request.id, {{parentKey, request.notebookId}}, ifMatch, authorize},
                 verify,
                 {},
                 done);
}

void Library::verifyNotebookPaths(quint64 libraryId, const QStringList &notebookIds, const std::function<void(LibrarySource::WriteStatus)> &done)
{
    // As FaristolApiAccess::verifyPaths, with the whole library in scope.
    LibrarySource::NotebookPath expected;
    QSet<QString> seen;
    for (auto id : notebookIds) {
        QSet<QString> ancestors;
        while (!id.isEmpty()) {
            const auto notebook = notebooks()->get(id).toMap();
            if (!LibrarySource::validResourceId(id) || !live(notebook) || !notebook.contains(parentKey) || ancestors.contains(id))
                return done(Status::ItemNotFound);
            ancestors.insert(id);
            const auto parent = notebook.value(parentKey).toString();
            if (!seen.contains(id)) {
                expected.append({id, parent});
                seen.insert(id);
            }
            id = parent;
        }
    }
    activeSource()->verifyApiNotebookPath(expected, stillCurrent(libraryId), [self = QPointer(this), libraryId, expected, done](Status verified) {
        if (!self || libraryId != self->mutationLibraryId())
            return done(Status::LibraryChanged);
        if (verified != Status::Confirmed)
            return done(verified);
        for (const auto &[id, parent] : expected) {
            const auto notebook = self->notebooks()->get(id).toMap();
            if (!live(notebook) || notebook.value(parentKey).toString() != parent)
                return done(Status::ItemNotFound);
        }
        done(Status::Confirmed);
    });
}

void Library::finishMove(const QString &requestId, const MoveRequest &request, Status status, const QString &reason)
{
    const QVariantMap entry{{u"ok"_s, status == Status::Confirmed},
                            {u"id"_s, request.id},
                            {u"title"_s, request.title},
                            {u"notebookId"_s, request.notebookId},
                            {u"status"_s, QString::fromLatin1(QMetaEnum::fromType<Status>().valueToKey(int(status)))},
                            {u"reason"_s, reason},
                            {u"unconfirmed"_s, status == Status::WriteUnconfirmed}};
    QMetaObject::invokeMethod(
        this,
        [this, requestId, entry] {
            Q_EMIT noteMoveFinished(requestId, entry);
        },
        Qt::QueuedConnection);
}

QString Library::moveReason(Status status)
{
    switch (status) {
    case Status::Confirmed:
        return {};
    case Status::StaleRevision:
        return tr("The note changed after Faristol read it. Try again.");
    case Status::ItemNotFound:
        return tr("The note is no longer in this library.");
    case Status::ReadOnly:
    case Status::PermissionDenied:
    case Status::InvalidParent:
    case Status::RestoreParentUnavailable:
        return tr("Faristol cannot move the note to that notebook. The note or the notebook may be read-only, encrypted, shared or in the Trash.");
    case Status::InvalidState:
        return tr("The note cannot move in its current state.");
    case Status::BackendUnavailable:
        return tr("The library is unavailable. Try again later.");
    case Status::WriteUnconfirmed:
        return tr("Faristol could not confirm that the move finished.");
    case Status::LibraryChanged:
        return tr("The library changed before the move finished.");
    case Status::OperationInProgress:
        return tr("The move is still running. Try again in a moment.");
    case Status::RecoveryRequired:
        return tr("An earlier move of this note was interrupted, and Faristol cannot finish it safely. Check the note in Joplin.");
    case Status::AuthenticationRequired:
        return tr("Faristol is not connected to the library.");
    case Status::BackendSignInRequired:
        return tr("Sign in to the library again, then try again.");
    case Status::PreconditionRequired:
    case Status::InvalidRequest:
    case Status::IdempotencyKeyReused:
    case Status::PayloadTooLarge:
    case Status::AttachmentTooLarge:
        return tr("Faristol could not move the note.");
    }
    return tr("Faristol could not move the note.");
}
