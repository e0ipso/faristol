#include "ApiCreateJournal.h"
#include "FaristolTrashTree.h"
#include "LibraryOperations.h"
#include <QCborValue>
#include <QCryptographicHash>
#include <QDateTime>
#include <QPointer>
#include <QTimer>
#include <QUuid>

using namespace Qt::StringLiterals;

namespace
{
const auto trashParent = u"parent_id"_s;
const auto trashStamp = u"deleted_time"_s;
const auto trashSteps = u"steps"_s;
using Step = LibrarySource::TrashStep;
using Status = LibrarySource::WriteStatus;
}

class LibraryOperations::ApiTrash : public std::enable_shared_from_this<ApiTrash>
{
public:
    ApiTrash(LibraryOperations *owner,
             quint64 operationId,
             QByteArray identity,
             TrashRequest write,
             TrashAuthorization authorize,
             ApiWriteDone done,
             ApiCreateJournal::Admission request)
        : owner(owner)
        , operationId(operationId)
        , identity(std::move(identity))
        , write(std::move(write))
        , authorize(std::move(authorize))
        , done(std::move(done))
        , request(std::move(request))
        , itemKey(FaristolTrashTree::key(this->write.notebook, this->write.id))
    {
    }

    void start(LibrarySource *source, LibrarySource::StillCurrent current, MutationDone settled)
    {
        this->source = source;
        sharesEnforced = source->capabilities().sourceEnforcesShares;
        this->current = std::move(current);
        this->settled = std::move(settled);
        const auto self = shared_from_this();
        source->readTrashTree(this->current, [self](Status status, LibrarySource::NotebookTree rows) {
            if (self->owner)
                self->inspect(status, rows);
        });
    }

    void reply(Status status, const QVariantMap &item = {}, const QByteArray &revision = {})
    {
        request.lock.reset();
        done({operationId, status, item, revision, {}});
        if (settled)
            settled();
    }

private:
    QPointer<LibraryOperations> owner;
    quint64 operationId;
    QByteArray identity;
    TrashRequest write;
    TrashAuthorization authorize;
    ApiWriteDone done;
    ApiCreateJournal::Admission request;
    QString itemKey;
    QPointer<LibrarySource> source;
    // The source enforces share permissions (LibrarySource::Capabilities::sourceEnforcesShares).
    bool sharesEnforced = false;
    LibrarySource::StillCurrent current;
    MutationDone settled;
    std::optional<FaristolTrashTree> tree;
    QStringList items;
    QMap<QString, qint64> missingMembers;
    QList<Step> steps;
    QVariantMap plan;
    QVariantMap resultItem;
    QByteArray resultTag;
    QList<QVariantMap> confirmed;
    QString destination;
    bool started = false;
    bool replay = false;
    bool noop = false;
    qsizetype position = 0;

    // Permission to change notebook trash covers the affected notes as part of the tree.
    Status checkAccess(const TrashAccess &access) const
    {
        if (access.status != Status::Confirmed)
            return access.status;
        if (!tree->visible(access.root, itemKey))
            return Status::ItemNotFound;
        if (!access.writable)
            return started && !replay ? Status::RecoveryRequired : Status::PermissionDenied;
        for (const auto &key : items) {
            if (!tree->visible(access.root, key) || (!replay && !FaristolTrashTree::writable(tree->item(key), sharesEnforced)))
                return started && !replay ? Status::RecoveryRequired : (key == itemKey ? Status::ReadOnly : Status::PermissionDenied);
        }
        if (write.restore && (!noop || write.parent) && !replay) {
            const auto checked = tree->restoreDestination(access.root, itemKey, destination, write.parent.has_value(), sharesEnforced);
            if (checked != Status::Confirmed)
                return started ? Status::RecoveryRequired : checked;
        }
        if (started && !replay && !access.root.isEmpty() && !plan.value(u"sourcePath"_s).toStringList().contains(access.root))
            return Status::RecoveryRequired;
        const auto responseParent = request.record.outcome.value(u"responseParent"_s).toString();
        if (replay && !responseParent.isEmpty() && !tree->visible(access.root, FaristolTrashTree::key(true, responseParent)))
            return Status::PermissionDenied;
        return Status::Confirmed;
    }

    void inspect(Status status, const LibrarySource::NotebookTree &rows)
    {
        if (!current() || status != Status::Confirmed)
            return reply(current() ? status : Status::LibraryChanged);
        tree.emplace(rows);
        if (!tree->valid())
            return reply(Status::BackendUnavailable);
        started = request.record.writeStarted;
        replay = !request.record.outcome.isEmpty();
        if (started)
            plan = QCborValue::fromCbor(request.record.writeProof).toVariant().toMap();
        const auto access = authorize();
        if (access.status != Status::Confirmed)
            return reply(access.status);
        if (!tree->visible(access.root, itemKey)) {
            const bool knownPendingItem = started && !replay && tree->item(itemKey).isEmpty()
                && (access.root.isEmpty() || plan.value(u"sourcePath"_s).toStringList().contains(access.root));
            return reply(knownPendingItem ? Status::RecoveryRequired : Status::ItemNotFound);
        }

        const auto item = tree->item(itemKey);
        const auto parent = item.value(trashParent).toString();
        destination = write.parent.value_or(parent);
        auto &journal = *owner->createJournal;
        if (started) {
            if (!plan.contains(trashSteps))
                return reply(Status::RecoveryRequired);
            noop = plan.value(u"noop"_s).toBool();
            destination = plan.value(u"destination"_s).toString();
            const auto progress = replay ? std::optional(ApiCreateJournal::TrashProgress{}) : journal.trashProgress(request.key);
            if (!progress)
                return reply(Status::BackendUnavailable);
            for (const auto &value : plan.value(trashSteps).toList()) {
                auto step = FaristolTrashTree::decode(value.toMap());
                const auto key = FaristolTrashTree::key(step.notebook, step.id);
                step.confirmed = progress->value(key);
                items.append(key);
                if (!replay && write.restore && !rows.completeTrashInventory && tree->item(key).isEmpty())
                    missingMembers.insert(key, step.deletedTime);
                steps.append(std::move(step));
            }
        } else {
            const bool trashed = FaristolTrashTree::trashed(item);
            noop = write.restore != trashed;
            if (noop && write.restore && write.parent && *write.parent != parent)
                return reply(Status::InvalidParent);
            if (!noop) {
                if (write.restore && write.notebook) {
                    const auto batch = journal.trashBatch(identity, itemKey, item.value(trashStamp).toLongLong());
                    if (!batch)
                        return reply(Status::BackendUnavailable);
                    items = tree->restoreSubtree(itemKey, *batch, missingMembers);
                } else if (write.restore) {
                    items = {itemKey};
                } else {
                    if (write.notebook && !rows.completeTrashInventory)
                        return reply(Status::PermissionDenied);
                    if ((!write.notebook || !parent.isEmpty()) && !tree->livePath(parent))
                        return reply(Status::InvalidState);
                    items = tree->liveSubtree(itemKey);
                }
            }
        }
        if (started && !replay && !noop && write.notebook && !write.restore && !rows.completeTrashInventory)
            return reply(Status::RecoveryRequired);
        if (!rows.completeTrashInventory && !missingMembers.isEmpty())
            return verifyMissingMembers();
        continueInspection();
    }

    void verifyMissingMembers()
    {
        if (!current())
            return reply(Status::LibraryChanged);
        const auto access = authorize();
        if (access.status != Status::Confirmed)
            return reply(access.status);
        if (!tree->visible(access.root, itemKey))
            return reply(Status::ItemNotFound);
        if (!access.writable)
            return reply(started ? Status::RecoveryRequired : Status::PermissionDenied);
        if (missingMembers.isEmpty())
            return continueInspection();

        const auto key = missingMembers.firstKey();
        const auto stamp = missingMembers.take(key);
        const auto self = shared_from_this();
        source->readTrashMember(FaristolTrashTree::notebook(key), FaristolTrashTree::id(key), current, [self, stamp](LibrarySource::WriteResult result) {
            if (!self->owner)
                return;
            if (!self->current() || result.status == Status::LibraryChanged)
                return self->reply(Status::LibraryChanged);
            // An admitted plan cannot drop a member. A temporary backend error
            // keeps the outcome unconfirmed, while a missing or changed member
            // requires reconciliation.
            if (self->started)
                return self->reply(result.status == Status::BackendUnavailable || result.status == Status::BackendSignInRequired ? Status::WriteUnconfirmed
                                                                                                                                 : Status::RecoveryRequired);
            const bool purged = result.status == Status::ItemNotFound;
            const bool outsideBatch = result.status == Status::Confirmed && result.note.value(trashStamp).toLongLong() != stamp;
            if (!purged && !outsideBatch)
                return self->reply(Status::PermissionDenied);
            QTimer::singleShot(0, self->owner, [self] {
                self->verifyMissingMembers();
            });
        });
    }

    void continueInspection()
    {
        const auto access = authorize();
        if (const auto checked = checkAccess(access); checked != Status::Confirmed)
            return reply(checked);
        if (replay) {
            const auto outcome = request.record.outcome;
            return reply(Status(outcome.value(u"status"_s).toInt()), outcome.value(u"item"_s).toMap(), outcome.value(u"etag"_s).toByteArray());
        }
        if (const auto conflict = checkPending(); conflict != Status::Confirmed)
            return reply(conflict);
        if (!noop) {
            const auto checked = source->trashWriteStatus();
            if (checked != Status::Confirmed)
                return reply(started && checked == Status::ReadOnly ? Status::RecoveryRequired : checked);
        }
        if (started)
            return execute();
        plan = {{u"noop"_s, noop},
                {u"sourcePath"_s, tree->itemPath(itemKey)},
                {u"destinationPath"_s, tree->path(destination)},
                {u"destination"_s, destination},
                {u"batch"_s, QUuid::createUuid().toString(QUuid::Id128)}};
        preflight();
    }

    Status checkPending() const
    {
        const auto intents = owner->createJournal->trashIntents(identity);
        if (!intents)
            return Status::BackendUnavailable;
        const QSet<QString> wanted(items.cbegin(), items.cend());
        for (auto it = intents->cbegin(); it != intents->cend(); ++it) {
            if (it.key() == request.key)
                continue;
            const auto existing = it.value();
            if (write.notebook
                && (existing.value(u"sourcePath"_s).toStringList().contains(write.id)
                    || existing.value(u"destinationPath"_s).toStringList().contains(write.id)))
                return Status::WriteUnconfirmed;
            for (const auto &value : existing.value(trashSteps).toList()) {
                const auto step = FaristolTrashTree::decode(value.toMap());
                const auto key = FaristolTrashTree::key(step.notebook, step.id);
                if (key == itemKey || wanted.contains(key)
                    || (step.notebook && (tree->itemPath(itemKey).contains(step.id) || tree->path(destination).contains(step.id))))
                    return Status::WriteUnconfirmed;
            }
        }
        return Status::Confirmed;
    }

    void preflight()
    {
        if (!current())
            return reply(Status::LibraryChanged);
        if (!noop && position == items.size())
            return admit();

        const auto key = noop ? itemKey : items.at(position);
        const auto self = shared_from_this();
        source->readTrashItem(FaristolTrashTree::notebook(key), FaristolTrashTree::id(key), current, [self, key](LibrarySource::WriteResult result) {
            if (self->owner)
                self->planned(key, std::move(result));
        });
    }

    void planned(const QString &key, LibrarySource::WriteResult result)
    {
        if (!current() || result.status != Status::Confirmed)
            return reply(current() ? result.status : Status::LibraryChanged);
        const auto item = tree->item(key);
        const auto parent = result.note.value(trashParent).toString();
        const auto before = LibrarySource::noteETag(result.note);
        if (parent != item.value(trashParent).toString() || result.note.value(trashStamp).toLongLong() != item.value(trashStamp).toLongLong())
            return reply(Status::StaleRevision);
        const auto etag = result.etag.isEmpty() ? before : result.etag;
        if (key == itemKey && etag != write.ifMatch)
            return reply(Status::StaleRevision);
        if (noop) {
            resultTag = etag;
            return admit();
        }
        if (!FaristolTrashTree::writable(result.note, sharesEnforced))
            return reply(key == itemKey ? Status::ReadOnly : Status::PermissionDenied);
        const auto lastUpdated = std::max(result.note.value(u"updated_time"_s).toLongLong(), result.note.value(u"user_updated_time"_s).toLongLong());
        if (lastUpdated >= 8640000000000000LL)
            return reply(Status::InvalidState);
        const auto stamp = std::max(QDateTime::currentMSecsSinceEpoch(), lastUpdated + 1);
        Step step{FaristolTrashTree::notebook(key),
                  FaristolTrashTree::id(key),
                  parent,
                  key == itemKey ? destination : parent,
                  write.restore ? 0 : stamp,
                  stamp,
                  result.note.value(u"updated_time"_s).toLongLong(),
                  before,
                  {},
                  {}};
        step.after = source->plannedTrashProof(result.note, step);
        steps.append(std::move(step));
        ++position;
        QTimer::singleShot(0, owner, [self = shared_from_this()] {
            self->preflight();
        });
    }

    void admit()
    {
        const auto access = authorize();
        if (const auto checked = checkAccess(access); checked != Status::Confirmed)
            return reply(checked);
        if (!noop && write.restore && !tree->validRestore(steps))
            return reply(Status::InvalidState);
        QVariantList saved;
        for (const auto &step : std::as_const(steps))
            saved.append(FaristolTrashTree::encode(step));
        plan.insert(trashSteps, saved);
        plan.insert(u"revision"_s, resultTag);
        // The per-request lock also covers replay. A short library lock keeps
        // overlap detection and publication together across Faristol processes.
        {
            const auto libraryKey = QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex();
            const auto admission = owner->createJournal->lock("trash-" + libraryKey);
            if (!admission->tryLock(0))
                return reply(Status::BackendUnavailable);
            if (const auto conflict = checkPending(); conflict != Status::Confirmed)
                return reply(conflict);
            if (!owner->createJournal->beginTrash(identity, request.key, request.record, plan))
                return reply(Status::BackendUnavailable);
        }
        started = true;
        const auto self = shared_from_this();
        source->readTrashTree(current, [self](Status status, LibrarySource::NotebookTree rows) {
            if (!self->owner)
                return;
            if (status != Status::Confirmed)
                return self->reply(Status::WriteUnconfirmed);
            self->tree.emplace(rows);
            if (!self->tree->valid())
                return self->reply(Status::WriteUnconfirmed);
            self->execute();
        });
    }

    bool recordStep(const QVariantMap &row)
    {
        auto &step = steps[position];
        if (!step.confirmed.isEmpty())
            return true;
        step.confirmed = LibrarySource::noteETag(row);
        return owner->createJournal->recordTrashStep(request.key, FaristolTrashTree::key(step.notebook, step.id), step.confirmed);
    }

    void execute()
    {
        if (noop) {
            const auto self = shared_from_this();
            source->readTrashItem(write.notebook, write.id, current, [self](LibrarySource::WriteResult result) {
                if (!self->owner)
                    return;
                if (result.status != Status::Confirmed)
                    return self->reply(result.status);
                self->resultTag = result.etag.isEmpty() ? LibrarySource::noteETag(result.note) : result.etag;
                if (self->resultTag == self->plan.value(u"revision"_s).toByteArray())
                    return self->finish();
                const QVariantMap outcome{{u"status"_s, int(Status::StaleRevision)}};
                self->reply(self->owner->createJournal->finishTrash(self->identity, self->request.key, self->plan, outcome) ? Status::StaleRevision
                                                                                                                            : Status::WriteUnconfirmed);
            });
            return;
        }
        if (!write.restore) {
            const QSet<QString> wanted(items.cbegin(), items.cend());
            const auto subtree = tree->liveSubtree(itemKey, wanted);
            if (QSet<QString>(subtree.cbegin(), subtree.cend()) != wanted)
                return reply(Status::RecoveryRequired);
        } else if (!tree->validRestore(steps)) {
            return reply(Status::RecoveryRequired);
        }
        position = 0;
        // Inspect every revision before resuming any write, even if a later item
        // is the one that changed outside Faristol.
        inspectStep(false);
    }

    void inspectStep(bool final)
    {
        if (!current())
            return reply(Status::LibraryChanged);
        if (const auto allowed = checkAccess(authorize()); allowed != Status::Confirmed)
            return reply(allowed);
        if (position == steps.size()) {
            position = 0;
            return final ? finish() : apply();
        }
        const auto step = steps.at(position);
        const auto self = shared_from_this();
        source->readTrashItem(step.notebook, step.id, current, [self, step, final](LibrarySource::WriteResult result) {
            if (!self->owner)
                return;
            if (result.status != Status::Confirmed)
                return self->reply(result.status == Status::ItemNotFound ? Status::RecoveryRequired : Status::WriteUnconfirmed);
            const auto applied = self->source->matchesTrashStep(result.note, step);
            if (!applied && (final || !step.confirmed.isEmpty() || LibrarySource::noteETag(result.note) != step.before))
                return self->reply(Status::RecoveryRequired);
            if (final) {
                if (self->position == 0)
                    self->resultTag = result.etag.isEmpty() ? LibrarySource::noteETag(result.note) : result.etag;
                result.note.remove(u"body"_s);
                self->confirmed.append(std::move(result.note));
            } else {
                if (applied && !self->recordStep(result.note))
                    return self->reply(Status::WriteUnconfirmed);
                self->completed.append(applied);
            }
            ++self->position;
            QTimer::singleShot(0, self->owner, [self, final] {
                self->inspectStep(final);
            });
        });
    }

    void apply()
    {
        if (!current())
            return reply(Status::LibraryChanged);
        if (const auto allowed = checkAccess(authorize()); allowed != Status::Confirmed)
            return reply(allowed);
        while (position < steps.size() && completed.at(position))
            ++position;
        if (position == steps.size()) {
            position = 0;
            return verifyTree();
        }
        const auto step = steps.at(position);
        const auto self = shared_from_this();
        source->writeTrashItem(step, current, [self](LibrarySource::WriteResult result) {
            if (!self->owner)
                return;
            if (result.status != Status::Confirmed)
                return self->reply(result.status == Status::RecoveryRequired || result.status == Status::StaleRevision || result.status == Status::ReadOnly
                                       ? Status::RecoveryRequired
                                       : Status::WriteUnconfirmed);
            if (!self->recordStep(result.note))
                return self->reply(Status::WriteUnconfirmed);
            ++self->position;
            QTimer::singleShot(0, self->owner, [self] {
                self->apply();
            });
        });
    }

    QList<bool> completed;

    void verifyTree()
    {
        const auto self = shared_from_this();
        source->readTrashTree(current, [self](Status status, LibrarySource::NotebookTree rows) {
            if (!self->owner)
                return;
            if (status != Status::Confirmed)
                return self->reply(Status::WriteUnconfirmed);
            self->tree.emplace(rows);
            if (!self->tree->valid())
                return self->reply(Status::WriteUnconfirmed);
            if (!self->write.restore) {
                const QSet<QString> affected(self->items.cbegin(), self->items.cend());
                const auto subtree = self->tree->liveSubtree(self->itemKey, affected);
                if (QSet<QString>(subtree.cbegin(), subtree.cend()) != affected)
                    return self->reply(Status::RecoveryRequired);
            } else if (!self->tree->validRestore(self->steps)) {
                return self->reply(Status::RecoveryRequired);
            }
            self->inspectStep(true);
        });
    }

    void finish()
    {
        const auto access = authorize();
        if (const auto checked = checkAccess(access); checked != Status::Confirmed)
            return reply(checked);
        const auto parent = tree->projectParent(access.root, destination).value(u"parent"_s).toString();
        resultItem = {{u"kind"_s, write.notebook ? u"notebook"_s : u"note"_s},
                      {u"id"_s, write.id},
                      {u"state"_s, write.restore ? u"live"_s : u"trashed"_s},
                      {u"parentId"_s, parent.isEmpty() ? QVariant() : QVariant(parent)},
                      {u"changedCount"_s, steps.size()}};
        const QVariantMap outcome{{u"status"_s, int(Status::Confirmed)}, {u"item"_s, resultItem}, {u"etag"_s, resultTag}, {u"responseParent"_s, parent}};
        if (!owner->createJournal->finishTrash(identity, request.key, plan, outcome))
            return reply(Status::WriteUnconfirmed);

        for (qsizetype i = 0; i < steps.size(); ++i) {
            const auto &step = steps.at(i);
            const auto &row = confirmed.at(i);
            if (step.notebook) {
                if (step.deletedTime)
                    owner->notebookModel.remove({step.id});
                else
                    owner->notebookModel.upsert(row);
            } else if (step.deletedTime) {
                owner->noteModel.remove({step.id});
                owner->index.remove({step.id});
                Q_EMIT owner->apiNoteChanged(row);
            } else {
                owner->noteModel.upsert(row);
            }
        }
        position = 0;
        indexRestoredNotes();
    }

    void indexRestoredNotes()
    {
        while (position < steps.size() && (steps.at(position).notebook || steps.at(position).deletedTime))
            ++position;
        if (!current() || position == steps.size())
            return reply(Status::Confirmed, resultItem, resultTag);
        // Keep only metadata for the subtree until it is confirmed. Read restored
        // note bodies individually for the index and open editor notification.
        const auto step = steps.at(position++);
        const auto self = shared_from_this();
        source->readTrashItem(false, step.id, current, [self, step](LibrarySource::WriteResult result) {
            if (!self->owner)
                return;
            if (self->current() && result.status == Status::Confirmed && LibrarySource::noteETag(result.note) == step.confirmed)
                self->owner->reconcileSavedNote(result.note, true);
            QTimer::singleShot(0, self->owner, [self] {
                self->indexRestoredNotes();
            });
        });
    }
};

void LibraryOperations::changeTrashFromApi(quint64 expectedLibrary,
                                           const QString &clientId,
                                           const QByteArray &key,
                                           TrashRequest write,
                                           TrashAuthorization authorize,
                                           ApiWriteDone done)
{
    const auto operationId = ++nextApiOperation;
    const auto identity = active ? active->mutationIdentity() : QByteArray();
    if (!active || expectedLibrary != mutationLibraryId() || !active->supportsApiWrites() || identity.isEmpty()) {
        done({operationId, Status::BackendUnavailable, {}, {}, {}});
        return;
    }
    const QVariantList
        arguments{u"POST trash state"_s, write.notebook, write.restore, write.id, write.parent.has_value(), write.parent.value_or(QString()), write.ifMatch};
    const auto hash = QCryptographicHash::hash(QCborValue::fromVariant(arguments).toCbor(), QCryptographicHash::Sha256);
    auto admission = createJournal->admit(clientId, identity, key, hash, write.id, false);
    if (admission.status != Status::Confirmed) {
        done({operationId, admission.status, {}, {}, admission.reason});
        return;
    }
    auto operation = std::make_shared<ApiTrash>(this, operationId, identity, std::move(write), std::move(authorize), std::move(done), std::move(admission));
    enqueueMutation(
        expectedLibrary,
        [operation, identity](LibrarySource *source, LibrarySource::StillCurrent current, MutationDone settled) {
            const auto sameLibrary = [source, identity, current] {
                return current() && source->mutationIdentity() == identity;
            };
            operation->start(source, sameLibrary, std::move(settled));
        },
        [operation] {
            operation->reply(Status::LibraryChanged);
        });
}

LibrarySource::WriteStatus LibraryOperations::pendingTrash(const QString &root, const QString &id, TrashIntersection intersection) const
{
    if (!active || !createJournal->open())
        return Status::BackendUnavailable;
    const auto pending = createJournal->trashIntents(active->mutationIdentity());
    if (!pending)
        return Status::BackendUnavailable;
    for (const auto &plan : *pending) {
        const auto sourcePath = plan.value(u"sourcePath"_s).toStringList();
        const auto destinationPath = plan.value(u"destinationPath"_s).toStringList();
        const auto visibleOnPath = [&root, &id](const QStringList &path) {
            const auto position = path.indexOf(id);
            if (position < 0)
                return false;
            const auto scope = path.indexOf(root);
            return root.isEmpty() || (scope >= 0 && position >= scope);
        };
        const bool seesSource = root.isEmpty() || sourcePath.contains(root);
        const bool seesDestination = root.isEmpty() || destinationPath.contains(root);
        const bool scopedBelow = !seesSource && !seesDestination;
        bool insideGrantedSubtree = false;
        const auto steps = plan.value(trashSteps).toList();
        QHash<QString, QString> folderParents;
        for (const auto &value : steps) {
            const auto step = FaristolTrashTree::decode(value.toMap());
            if (step.notebook)
                folderParents.insert(step.id, step.originalParent);
        }
        const auto includes = [&](QString parent) {
            QSet<QString> seen;
            while (!parent.isEmpty() && !seen.contains(parent)) {
                if (parent == root)
                    return true;
                seen.insert(parent);
                parent = folderParents.value(parent);
            }
            return false;
        };
        const bool readsItem = intersection == TrashIntersection::Notebook || intersection == TrashIntersection::Note;
        const bool readsFolder = intersection == TrashIntersection::Notebook;
        for (const auto &value : steps) {
            const auto step = FaristolTrashTree::decode(value.toMap());
            const bool visible = !scopedBelow || includes(step.notebook ? step.id : step.originalParent);
            if (!visible)
                continue;
            insideGrantedSubtree = true;
            if (intersection == TrashIntersection::ScopedList || (readsItem && step.notebook == readsFolder && step.id == id)
                || (intersection == TrashIntersection::Roots && step.notebook
                    && (step.id == root || ((step.originalParent.isEmpty() || step.parent.isEmpty()) && root.isEmpty()))))
                return Status::WriteUnconfirmed;
            if (intersection == TrashIntersection::Contents && !id.isEmpty()
                && ((step.notebook && id == step.id)
                    || ((id == step.originalParent || id == step.parent)
                        && (visibleOnPath(sourcePath) || visibleOnPath(destinationPath) || (folderParents.contains(id) && (!scopedBelow || includes(id)))))))
                return Status::WriteUnconfirmed;
        }
        if (insideGrantedSubtree && intersection == TrashIntersection::WriteTree
            && ((folderParents.contains(id) && (!scopedBelow || includes(id))) || visibleOnPath(sourcePath) || visibleOnPath(destinationPath)))
            return Status::WriteUnconfirmed;
        if (insideGrantedSubtree && readsItem && !id.isEmpty()) {
            const auto &model = readsFolder ? notebookModel : noteModel;
            auto parent = model.get(id).toMap().value(trashParent).toString();
            QSet<QString> seen;
            while (!parent.isEmpty() && !seen.contains(parent)) {
                if (folderParents.contains(parent) && (!scopedBelow || includes(parent)))
                    return Status::WriteUnconfirmed;
                seen.insert(parent);
                parent = notebookModel.get(parent).toMap().value(trashParent).toString();
            }
        }
    }
    return Status::Confirmed;
}
