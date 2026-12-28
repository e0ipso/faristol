#include "FaristolTrashTree.h"
#include "Library.h"
#include "LibraryDesktopRequests.h"
#include <QMetaEnum>
#include <QPointer>

using namespace Qt::StringLiterals;

namespace
{
using Status = LibrarySource::WriteStatus;
using LibraryDesktopRequests::newRequestId;
using LibraryDesktopRequests::retryable;

const auto titleKey = u"title"_s;

// The notebooks that Faristol keeps out of its writes, as for the Trash.
bool writable(const QVariantMap &notebook, bool sharesEnforced)
{
    return !FaristolTrashTree::trashed(notebook) && FaristolTrashTree::writable(notebook, sharesEnforced);
}
}

QString Library::renameNotebook(const QString &notebookId, const QString &title, const QString &retryKey)
{
    const auto requestId = newRequestId(retryKey);
    const auto libraryId = mutationLibraryId();
    RenameRequest request{notebookId, title.trimmed()};
    if (const auto refused = renameRefusal(notebookId, request.title); refused != Status::Confirmed) {
        const auto reason = refused != Status::InvalidRequest ? renameReason(refused)
            : request.title.isEmpty()                         ? tr("Enter a name for the notebook.")
                                                              : tr("A notebook name cannot contain a line break.");
        finishRename(requestId, request, refused, reason);
        return requestId;
    }
    auto read = [self = QPointer(this), libraryId, requestId, request](LibrarySource::WriteResult item) mutable {
        if (!self)
            return;
        if (item.status != Status::Confirmed)
            return self->finishRename(requestId, request, item.status, renameReason(item.status));
        // As in moveNote, the journal ties the key to the first etag, so a retry sends it again.
        const auto etag = item.etag.isEmpty() ? LibrarySource::noteETag(item.note) : item.etag;
        const auto ifMatch = self->renameRevisions.value(requestId, etag);
        self->renameRevisions.insert(requestId, ifMatch);
        self->changeTitle(libraryId, requestId, std::move(request), ifMatch);
    };
    activeSource()->readNotebookForWrite(notebookId, stillCurrent(libraryId), std::move(read));
    return requestId;
}

LibrarySource::WriteStatus Library::renameRefusal(const QString &notebookId, const QString &title)
{
    if (!canTrash())
        return activeSource() ? Status::ReadOnly : Status::BackendUnavailable;
    if (!LibrarySource::validResourceId(notebookId) || !notebooks()->has(notebookId))
        return Status::ItemNotFound;
    if (title.isEmpty() || title.contains(u'\n') || title.contains(u'\r'))
        return Status::InvalidRequest;
    return writable(notebooks()->get(notebookId).toMap(), capabilities().sourceEnforcesShares) ? Status::Confirmed : Status::ReadOnly;
}

void Library::changeTitle(quint64 libraryId, const QString &requestId, RenameRequest request, const QByteArray &ifMatch)
{
    const auto self = QPointer(this);
    const auto authorize = [self, libraryId, notebookId = request.id](const QVariantMap &notebook) {
        if (!self || libraryId != self->mutationLibraryId())
            return Status::LibraryChanged;
        if (self->syncFolderReadOnly() || (!notebook.isEmpty() && !writable(notebook, self->capabilities().sourceEnforcesShares)))
            return Status::ReadOnly;
        // As in changeParent: a trash batch that touches the notebook is still running.
        const auto pending = self->pendingTrash({}, notebookId, TrashIntersection::Notebook);
        return pending == Status::WriteUnconfirmed ? Status::OperationInProgress : pending;
    };
    // A rename does not change the notebook's path. The pipeline asks only for the path that an
    // earlier attempt of the same request recorded.
    const auto verify = [self, libraryId](const QStringList &notebookIds, std::function<void(Status)> done) {
        if (!self)
            return done(Status::LibraryChanged);
        if (notebookIds.isEmpty())
            return done(Status::Confirmed);
        self->verifyNotebookPaths(libraryId, notebookIds, done);
    };
    const auto done = [self, requestId, request](ApiWriteResult result) {
        if (!self)
            return;
        if (!retryable(result.status))
            self->renameRevisions.remove(requestId);
        self->finishRename(requestId, request, result.status, renameReason(result.status));
    };
    patchFromApi(libraryId,
                 LibraryDesktopRequests::desktopClient(),
                 requestId.toLatin1(),
                 {true, request.id, {{titleKey, request.title}}, ifMatch, authorize},
                 verify,
                 {},
                 done);
}

void Library::finishRename(const QString &requestId, const RenameRequest &request, Status status, const QString &reason)
{
    const QVariantMap entry{{u"ok"_s, status == Status::Confirmed},
                            {u"id"_s, request.id},
                            {u"title"_s, request.title},
                            {u"status"_s, QString::fromLatin1(QMetaEnum::fromType<Status>().valueToKey(int(status)))},
                            {u"reason"_s, reason},
                            {u"unconfirmed"_s, status == Status::WriteUnconfirmed}};
    QMetaObject::invokeMethod(
        this,
        [this, requestId, entry] {
            Q_EMIT notebookRenameFinished(requestId, entry);
        },
        Qt::QueuedConnection);
}

QString Library::renameReason(Status status)
{
    switch (status) {
    case Status::Confirmed:
        return {};
    case Status::StaleRevision:
        return tr("The notebook changed after Faristol read it. Try again.");
    case Status::ItemNotFound:
        return tr("The notebook is no longer in this library.");
    case Status::ReadOnly:
    case Status::PermissionDenied:
    case Status::InvalidParent:
    case Status::RestoreParentUnavailable:
        return tr("Faristol cannot rename this notebook. It may be read-only, encrypted, shared or in the Trash.");
    case Status::InvalidState:
        return tr("The notebook cannot be renamed in its current state.");
    case Status::BackendUnavailable:
        return tr("The library is unavailable. Try again later.");
    case Status::WriteUnconfirmed:
        return tr("Faristol could not confirm that the rename finished.");
    case Status::LibraryChanged:
        return tr("The library changed before the rename finished.");
    case Status::OperationInProgress:
        return tr("A change to this notebook is still running. Try again in a moment.");
    case Status::RecoveryRequired:
        return tr("An earlier rename of this notebook was interrupted, and Faristol cannot finish it safely. Check the notebook in Joplin.");
    case Status::AuthenticationRequired:
        return tr("Faristol is not connected to the library.");
    case Status::BackendSignInRequired:
        return tr("Sign in to the library again, then try again.");
    case Status::InvalidRequest:
        return tr("Faristol cannot use that notebook name.");
    case Status::PreconditionRequired:
    case Status::IdempotencyKeyReused:
    case Status::PayloadTooLarge:
    case Status::AttachmentTooLarge:
        return tr("Faristol could not rename the notebook.");
    }
    return tr("Faristol could not rename the notebook.");
}
