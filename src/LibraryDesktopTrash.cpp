#include "Api.h"
#include "FaristolTrashTree.h"
#include "Library.h"
#include <QMetaEnum>
#include <QPointer>
#include <QUuid>

using namespace Qt::StringLiterals;

namespace
{
using Status = LibrarySource::WriteStatus;

// The local desktop has its own journal namespace, as in createChildNotebook.
const auto desktopClient = u"00000000000000000000000000000000"_s;

QString newRequestId(const QString &retryKey)
{
    return retryKey.isEmpty() ? QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex()) : retryKey;
}

// A retry with the same key replays a confirmed result or continues an unsettled one. Any other
// result is final, and a new attempt reads the item again.
bool retryable(Status status)
{
    return status == Status::Confirmed || status == Status::WriteUnconfirmed || status == Status::OperationInProgress || status == Status::RecoveryRequired
        || status == Status::LibraryChanged || status == Status::BackendUnavailable;
}
}

bool Library::canTrash() const
{
    const auto *source = activeSource();
    return source && source->supportsApiWrites() && !syncFolderReadOnly();
}

LibrarySource::WriteStatus Library::trashRefusal(const QString &id) const
{
    if (!canTrash())
        return activeSource() ? Status::ReadOnly : Status::BackendUnavailable;
    return LibrarySource::validResourceId(id) ? Status::Confirmed : Status::ItemNotFound;
}

LibrarySource::StillCurrent Library::stillCurrent(quint64 libraryId) const
{
    // The service is not owned by Library, so its reply can arrive after Library is gone.
    return [self = QPointer(this), libraryId] {
        return self && libraryId == self->mutationLibraryId();
    };
}

QString Library::moveToTrash(bool notebook, const QString &id, const QString &retryKey, const QString &revision)
{
    const auto requestId = newRequestId(retryKey);
    const auto libraryId = mutationLibraryId();
    TrashRequest request{notebook, false, id, std::nullopt, {}};
    if (const auto refused = trashRefusal(id); refused != Status::Confirmed) {
        finishTrash(requestId, request, {}, {0, refused, {}, {}, {}});
        return requestId;
    }
    if (!revision.isEmpty())
        trashRevisions.insert(requestId, revision.toLatin1());
    auto read = [self = QPointer(this), libraryId, requestId, request](LibrarySource::WriteResult item) mutable {
        if (!self)
            return;
        const auto title = item.note.value(u"title"_s).toString();
        if (item.status != Status::Confirmed)
            return self->finishTrash(requestId, request, title, {0, item.status, {}, {}, {}});
        // The pipeline compares ifMatch with the etag of this same read of the item.
        const auto etag = item.etag.isEmpty() ? LibrarySource::noteETag(item.note) : item.etag;
        request.ifMatch = self->trashRevisions.value(requestId, etag);
        self->trashRevisions.insert(requestId, request.ifMatch);
        Q_EMIT self->trashRevisionRead(requestId, QString::fromLatin1(request.ifMatch));
        self->changeTrash(libraryId, requestId, std::move(request), title);
    };
    activeSource()->readTrashItem(notebook, id, stillCurrent(libraryId), std::move(read));
    return requestId;
}

QString Library::restoreFromTrash(bool notebook, const QString &id, const QString &etag, const QString &retryKey)
{
    const auto requestId = newRequestId(retryKey);
    // A trash result's etag is the trashed item's revision, which restore checks as ifMatch.
    changeTrash(mutationLibraryId(), requestId, {notebook, true, id, std::nullopt, etag.toLatin1()}, {});
    return requestId;
}

void Library::changeTrash(quint64 libraryId, const QString &requestId, TrashRequest request, const QString &title)
{
    const auto authorize = [this, libraryId] {
        if (libraryId != mutationLibraryId())
            return TrashAccess{Status::LibraryChanged, {}, false};
        if (syncFolderReadOnly())
            return TrashAccess{Status::ReadOnly, {}, false};
        // An empty root is the whole library.
        return TrashAccess{Status::Confirmed, {}, true};
    };
    const auto done = [this, requestId, request, title](ApiWriteResult result) {
        if (!retryable(result.status))
            trashRevisions.remove(requestId);
        finishTrash(requestId, request, title, result);
    };
    changeTrashFromApi(libraryId, desktopClient, requestId.toLatin1(), std::move(request), authorize, done);
}

void Library::finishTrash(const QString &requestId, const TrashRequest &request, const QString &title, const ApiWriteResult &result)
{
    const bool ok = result.status == Status::Confirmed;
    QVariantMap entry{{u"ok"_s, ok},
                      {u"restore"_s, request.restore},
                      {u"notebook"_s, request.notebook},
                      {u"id"_s, request.id},
                      {u"etag"_s, QString::fromLatin1(result.etag)},
                      {u"title"_s, title},
                      {u"status"_s, QString::fromLatin1(QMetaEnum::fromType<Status>().valueToKey(int(result.status)))},
                      {u"reason"_s, trashReason(result.status)},
                      {u"unconfirmed"_s, result.status == Status::WriteUnconfirmed}};
    if (result.note.contains(u"changedCount"_s))
        entry.insert(u"changedCount"_s, result.note.value(u"changedCount"_s).toInt());
    // A restored item is in the library rows again.
    if (title.isEmpty() && ok && request.restore)
        entry.insert(u"title"_s, (request.notebook ? notebooks() : notes())->get(request.id).toMap().value(u"title"_s).toString());
    QMetaObject::invokeMethod(
        this,
        [this, requestId, entry] {
            Q_EMIT trashFinished(requestId, entry);
        },
        Qt::QueuedConnection);
}

QString Library::inspectTrash(bool notebook, const QString &id)
{
    const auto requestId = newRequestId({});
    const auto libraryId = mutationLibraryId();
    const auto inspected = [self = QPointer(this), requestId, notebook, id](Status status, const LibrarySource::NotebookTree &rows) {
        if (!self)
            return;
        QMetaObject::invokeMethod(
            self,
            [self, requestId, result = trashInspection(status, rows, notebook, id)] {
                Q_EMIT self->trashInspected(requestId, result);
            },
            Qt::QueuedConnection);
    };
    if (const auto refused = trashRefusal(id); refused != Status::Confirmed)
        inspected(refused, {});
    else
        activeSource()->readTrashTree(stillCurrent(libraryId), inspected);
    return requestId;
}

QVariantMap Library::trashInspection(Status status, const LibrarySource::NotebookTree &rows, bool notebook, const QString &id)
{
    QVariantMap result{{u"notebooks"_s, 0}, {u"notes"_s, 0}, {u"blockedReason"_s, QString()}};
    const auto block = [&result](const QString &reason) {
        result.insert(u"blockedReason"_s, reason);
        return result;
    };
    if (status != Status::Confirmed)
        return block(trashReason(status));
    const FaristolTrashTree tree(rows);
    const auto itemKey = FaristolTrashTree::key(notebook, id);
    const auto item = tree.item(itemKey);
    if (!tree.valid())
        return block(trashReason(Status::BackendUnavailable));
    if (item.isEmpty())
        return block(trashReason(Status::ItemNotFound));
    // Trashing an item in the trash changes nothing.
    if (FaristolTrashTree::trashed(item))
        return result;

    const auto members = tree.liveSubtree(itemKey);
    int notebooks = 0;
    for (const auto &key : members) {
        if (key != itemKey && FaristolTrashTree::notebook(key))
            ++notebooks;
    }
    result.insert(u"notebooks"_s, notebooks);
    result.insert(u"notes"_s, int(members.size()) - 1 - notebooks);

    // The pipeline refuses these before it writes anything (docs/api/README.md, "Trash and restore").
    if (notebook && !rows.completeTrashInventory)
        return block(incompleteInventoryRefusal());
    const auto parent = item.value(u"parent_id"_s).toString();
    if ((!notebook || !parent.isEmpty()) && !tree.livePath(parent))
        return block(trashReason(Status::InvalidState));
    for (const auto &key : members) {
        const auto member = tree.item(key);
        if (FaristolTrashTree::writable(member))
            continue;
        if (key == itemKey)
            return block(trashReason(Status::ReadOnly));
        const auto title = member.value(u"title"_s).toString();
        return block(title.isEmpty() ? tr("An item in this notebook is locked, shared, encrypted or a conflict copy, so Faristol cannot move the notebook.")
                                     : tr("Faristol cannot move “%1”, which is in this notebook, so it cannot move the notebook.").arg(title));
    }
    return result;
}

QString Library::incompleteInventoryRefusal()
{
    return tr(
        "Joplin's Web Clipper service can leave locked notes out of a notebook, so Faristol cannot move a notebook to the Trash there. "
        "Move it to the Trash in Joplin.");
}

QString Library::notebookTrashRefusal() const
{
    return canTrash() && activeSource() == service ? incompleteInventoryRefusal() : QString();
}

QString Library::trashReason(Status status)
{
    switch (status) {
    case Status::Confirmed:
        return {};
    case Status::StaleRevision:
        return tr("The item changed after Faristol read it. Try again.");
    case Status::ItemNotFound:
        return tr("The item is no longer in this library.");
    case Status::ReadOnly:
        return tr("Faristol cannot change this item, because it or its library is read-only.");
    case Status::PermissionDenied:
        return tr("Faristol cannot change one of the items involved, so nothing changed.");
    case Status::RestoreParentUnavailable:
        return tr("The item's original notebook is gone or in the Trash. Restore that notebook first, or restore the item in Joplin.");
    case Status::InvalidParent:
        return tr("The item cannot go back to its original notebook.");
    case Status::InvalidState:
        return tr("The item cannot move to or from the Trash in its current state.");
    case Status::BackendUnavailable:
        return tr("The library is unavailable. Try again later.");
    case Status::WriteUnconfirmed:
        return tr("Faristol could not confirm that the change finished.");
    case Status::LibraryChanged:
        return tr("The library changed before the change finished.");
    case Status::OperationInProgress:
        return tr("The change is still running. Try again in a moment.");
    case Status::RecoveryRequired:
        return tr("An earlier change to these items was interrupted, and Faristol cannot finish it safely. Check the items in Joplin.");
    case Status::AuthenticationRequired:
        return tr("Faristol is not connected to the library.");
    case Status::PreconditionRequired:
    case Status::InvalidRequest:
    case Status::IdempotencyKeyReused:
    case Status::PayloadTooLarge:
    case Status::AttachmentTooLarge:
        return tr("Faristol could not change the Trash.");
    }
    return tr("Faristol could not change the Trash.");
}
