#include "FaristolApiAccess.h"
#include "FaristolResourceLinks.h"
#include "FaristolTrashTree.h"

#include <QRegularExpression>
#include <QSet>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
using Status = FaristolApiAccess::Status;
using Kind = LibrarySource::CreateKind;
const auto idKey = u"id"_s;
const auto parentKey = u"parent_id"_s;

QVariantMap row(const LibraryModel *model, const QString &id)
{
    return LibrarySource::validResourceId(id) ? model->get(id).toMap() : QVariantMap();
}

bool live(const QVariantMap &item)
{
    return !item.isEmpty() && item.value(u"deleted_time"_s).toLongLong() == 0;
}

bool writable(const QVariantMap &item, bool sharesEnforced)
{
    return live(item) && !item.value(u"encryption_applied"_s).toBool() && !item.value(u"is_locked"_s).toBool()
        && (sharesEnforced || item.value(u"share_id"_s).toString().isEmpty());
}

template<typename Lookup>
bool visibleNotebookUsing(const QString &root, QString id, Lookup lookup)
{
    bool granted = root.isEmpty();
    QSet<QString> ancestors;
    while (!id.isEmpty()) {
        const auto item = lookup(id);
        if (!live(item) || !item.contains(parentKey) || ancestors.contains(id))
            return false;
        ancestors.insert(id);
        granted |= id == root;
        id = item.value(parentKey).toString();
    }
    return granted && !ancestors.isEmpty();
}

void addSnapshotParents(QStringList &parents, const QVariantMap &path)
{
    for (const auto &entry : path.value(u"entries"_s).toList())
        parents.append(entry.toMap().value(idKey).toString());
}

QVariantMap notebookWritePath(const LibrarySource::NotebookTree &tree, const QString &root, const QVariantMap &item)
{
    QHash<QString, QVariantMap> folders;
    for (const auto &value : tree.folders) {
        const auto folder = value.toMap();
        folders.insert(folder.value(idKey).toString(), folder);
    }
    QVariantList entries;
    auto current = item;
    QSet<QString> seen;
    while (!current.isEmpty()) {
        const auto id = current.value(idKey).toString();
        if (seen.contains(id))
            return {};
        seen.insert(id);
        entries.prepend(QVariantMap{{idKey, id}, {u"title"_s, current.value(u"title"_s)}});
        const auto parent = current.value(parentKey).toString();
        if (id == root || parent.isEmpty())
            return {{u"entries"_s, entries}, {u"complete"_s, parent.isEmpty()}};
        current = folders.value(parent);
    }
    return {};
}

}

FaristolApiAccess::FaristolApiAccess(LibraryOperations &library, FaristolClientCredentials &credentials, const QHttpHeaders &headers)
    : FaristolApiAccess(library, [credentials = QPointer(&credentials), headers] {
        // REST accepts only tokens issued without an audience.
        return credentials ? credentials->authenticatedClient(headers, {}) : std::nullopt;
    })
{
}

FaristolApiAccess::FaristolApiAccess(LibraryOperations &library, ClientResolver resolveClient)
    : library(&library)
    , resolveClient(std::move(resolveClient))
    , generation(library.mutationLibraryId())
    , identity(library.activeSource() ? library.activeSource()->mutationIdentity() : QByteArray())
{
    if (const auto client = this->resolveClient())
        clientId = client->id;
}

std::optional<FaristolClientCredentials::Client> FaristolApiAccess::authenticatedClient() const
{
    const auto client = resolveClient();
    return client && !clientId.isEmpty() && client->id == clientId ? client : std::nullopt;
}

FaristolApiAccess::Scope FaristolApiAccess::scope() const
{
    const auto client = authenticatedClient();
    if (!client)
        return {Status::AuthenticationRequired};
    if (!library || library->mutationLibraryId() != generation)
        return {Status::LibraryChanged};
    const auto *source = library->activeSource();
    if (!source || identity.isEmpty() || !library->apiMetadataReady())
        return {Status::BackendUnavailable};
    if (source->mutationIdentity() != identity)
        return {Status::LibraryChanged};
    if (!client->grant || client->grant->library != identity)
        return {Status::ItemNotFound};
    return {Status::Confirmed, *client->grant, source->capabilities().sourceEnforcesShares};
}

FaristolApiAccess::Status FaristolApiAccess::status() const
{
    return scope().status;
}

bool FaristolApiAccess::visibleNotebook(const FaristolClientCredentials::Grant &grant, QString id) const
{
    return visibleNotebookUsing(grant.root, std::move(id), [this](const QString &id) {
        return row(library->notebooks(), id);
    });
}

bool FaristolApiAccess::visibleNote(const FaristolClientCredentials::Grant &grant, const QVariantMap &note) const
{
    return live(note) && visibleNotebook(grant, note.value(parentKey).toString());
}

bool FaristolApiAccess::withinNotebook(const QString &notebookId, const QVariantMap &item, bool notebook) const
{
    // The ancestor walk reads an empty root as the whole library, so an empty filter matches nothing.
    if (notebookId.isEmpty() || !library)
        return false;
    return visibleNotebookUsing(notebookId, item.value(notebook ? idKey : parentKey).toString(), [this](const QString &id) {
        return row(library->notebooks(), id);
    });
}

void FaristolApiAccess::verifyPaths(const QStringList &notebookIds, Checked done) const
{
    const auto access = scope();
    if (access.status != Status::Confirmed) {
        done(access.status);
        return;
    }
    LibrarySource::NotebookPath expected;
    QSet<QString> seen;
    for (auto id : notebookIds) {
        if (!visibleNotebook(access.grant, id)) {
            done(Status::ItemNotFound);
            return;
        }
        while (!id.isEmpty() && !seen.contains(id)) {
            const auto parent = row(library->notebooks(), id).value(parentKey).toString();
            expected.append({id, parent});
            seen.insert(id);
            id = parent;
        }
    }
    library->activeSource()->verifyApiNotebookPath(
        expected,
        [request = *this] {
            return request.status() == Status::Confirmed;
        },
        [request = *this, notebookIds, expected, done = std::move(done)](Status verified) {
            const auto latest = request.scope();
            if (latest.status != Status::Confirmed) {
                done(latest.status);
                return;
            }
            if (verified != Status::Confirmed) {
                done(verified);
                return;
            }
            bool matches = true;
            for (const auto &id : notebookIds)
                matches &= request.visibleNotebook(latest.grant, id);
            for (const auto &[id, parent] : expected)
                matches &= row(request.library->notebooks(), id).value(parentKey).toString() == parent;
            done(matches ? Status::Confirmed : Status::ItemNotFound);
        });
}

QVariantMap FaristolApiAccess::projectNotebook(const FaristolClientCredentials::Grant &grant, QVariantMap notebook) const
{
    const auto id = notebook.value(idKey).toString();
    if (!visibleNotebook(grant, id))
        return {};
    if (id == grant.root)
        notebook.insert(parentKey, QString());
    return notebook;
}

void FaristolApiAccess::readNotebook(const QString &id, ReadDone done, bool withRevision) const
{
    if (const auto checked = checkPendingTrash(id, TrashIntersection::Notebook); checked != Status::Confirmed) {
        done({checked, {}, {}});
        return;
    }
    verifyPaths({id}, [request = *this, id, withRevision, done = std::move(done)](Status checked) {
        if (checked != Status::Confirmed) {
            done({checked, {}, {}});
            return;
        }
        const auto access = request.scope();
        if (access.status != Status::Confirmed) {
            done({access.status, {}, {}});
            return;
        }
        const auto summary = row(request.library->notebooks(), id);
        if (!withRevision) {
            auto item = request.projectNotebook(access.grant, summary);
            done({item.isEmpty() ? Status::ItemNotFound : Status::Confirmed, std::move(item), {}});
            return;
        }
        const auto parent = summary.value(parentKey).toString();
        request.library->activeSource()->readNotebookForWrite(
            id,
            [request] {
                return request.status() == Status::Confirmed;
            },
            [request, id, parent, done](LibrarySource::WriteResult result) {
                const auto access = request.scope();
                if (access.status != Status::Confirmed) {
                    done({access.status, {}, {}});
                    return;
                }
                if (result.status == Status::Confirmed) {
                    result.etag = LibrarySource::noteETag(result.note);
                    if (result.note.value(parentKey).toString() != parent || row(request.library->notebooks(), id).value(parentKey).toString() != parent)
                        result.note.clear();
                    else
                        result.note = request.projectNotebook(access.grant, std::move(result.note));
                    if (result.note.isEmpty())
                        result = {Status::ItemNotFound, {}, {}};
                }
                done(std::move(result));
            });
    });
}

QVariantMap FaristolApiAccess::noteSummary(const QString &id) const
{
    const auto access = scope();
    if (access.status != Status::Confirmed)
        return {};
    auto note = row(library->notes(), id);
    if (!visibleNote(access.grant, note))
        return {};
    note.remove(u"body"_s);
    return note;
}

QVariantList FaristolApiAccess::notebooks() const
{
    QVariantList visible;
    const auto access = scope();
    if (access.status != Status::Confirmed)
        return visible;
    for (const auto &value : library->notebooks()->rows()) {
        auto notebook = projectNotebook(access.grant, value.toMap());
        if (!notebook.isEmpty())
            visible.append(std::move(notebook));
    }
    return visible;
}

QVariantList FaristolApiAccess::noteSummaries() const
{
    QVariantList visible;
    const auto access = scope();
    if (access.status != Status::Confirmed)
        return visible;
    for (const auto &value : library->notes()->rows()) {
        auto note = value.toMap();
        if (visibleNote(access.grant, note)) {
            note.remove(u"body"_s);
            visible.append(std::move(note));
        }
    }
    return visible;
}

void FaristolApiAccess::readNote(const QString &id, ReadDone done) const
{
    if (const auto checked = checkPendingTrash(id, TrashIntersection::Note); checked != Status::Confirmed) {
        done({checked, {}, {}});
        return;
    }
    const auto access = scope();
    if (access.status != Status::Confirmed) {
        done({access.status, {}, {}});
        return;
    }
    const auto note = row(library->notes(), id);
    if (!visibleNote(access.grant, note)) {
        done({Status::ItemNotFound, {}, {}});
        return;
    }
    verifyPaths({note.value(parentKey).toString()}, [request = *this, id, done = std::move(done)](Status checked) {
        if (checked != Status::Confirmed) {
            done({checked, {}, {}});
            return;
        }
        request.library->activeSource()->readNoteForWrite(
            id,
            [request] {
                return request.status() == Status::Confirmed;
            },
            [request, id, done](LibrarySource::WriteResult result) {
                const auto access = request.scope();
                if (access.status != Status::Confirmed) {
                    done({access.status, {}, {}});
                    return;
                }
                if (!request.visibleNote(access.grant, row(request.library->notes(), id)) || result.status != Status::Confirmed
                    || result.note.value(idKey).toString() != id || !request.visibleNote(access.grant, result.note)) {
                    done({result.status == Status::Confirmed ? Status::ItemNotFound : result.status, {}, {}});
                    return;
                }
                const auto parent = result.note.value(parentKey).toString();
                request.verifyPaths({parent}, [done, result = std::move(result)](Status verified) mutable {
                    if (verified != Status::Confirmed)
                        result = {verified, {}, {}};
                    done(std::move(result));
                });
            });
    });
}

void FaristolApiAccess::readAttachment(const QString &noteId, const QString &resourceId, ResourceReader read, ReadDone done) const
{
    readNote(noteId, [request = *this, noteId, resourceId, read = std::move(read), done = std::move(done)](LibrarySource::WriteResult note) {
        if (note.status != Status::Confirmed || !FaristolResourceLinks::contains(note.note, resourceId)) {
            done({note.status == Status::Confirmed ? Status::ItemNotFound : note.status, {}, {}});
            return;
        }
        read(*request.library->activeSource(), resourceId, [request, noteId, resourceId, done](LibrarySource::WriteResult resource) {
            request.readNote(noteId, [resourceId, done, resource = std::move(resource)](LibrarySource::WriteResult note) mutable {
                if (note.status != Status::Confirmed || !FaristolResourceLinks::contains(note.note, resourceId))
                    done({note.status == Status::Confirmed ? Status::ItemNotFound : note.status, {}, {}});
                else if (resource.status != Status::Confirmed || resource.note.value(idKey).toString().compare(resourceId, Qt::CaseInsensitive) != 0)
                    done({resource.status == Status::Confirmed ? Status::ItemNotFound : resource.status, {}, {}});
                else
                    done(std::move(resource));
            });
        });
    });
}

void FaristolApiAccess::readAttachment(const QString &noteId, const QString &resourceId, bool download, LibrarySource::AttachmentDone done) const
{
    const auto file = std::make_shared<std::unique_ptr<QFile>>();
    readAttachment(
        noteId,
        resourceId,
        [request = *this, download, file](LibrarySource &source, const QString &id, ReadDone read) {
            source.readApiAttachment(
                id,
                download,
                [request] {
                    return request.status() == Status::Confirmed;
                },
                [file, read](Status status, QVariantMap metadata, std::unique_ptr<QFile> opened) {
                    *file = std::move(opened);
                    read({status, std::move(metadata), {}});
                });
        },
        [file, done = std::move(done)](LibrarySource::WriteResult result) {
            done(result.status, std::move(result.note), result.status == Status::Confirmed ? std::move(*file) : nullptr);
        });
}

FaristolApiAccess::Status FaristolApiAccess::writableParent(const Scope &access, const QString &id, bool rootAllowed) const
{
    if (id.isEmpty())
        return rootAllowed && access.grant.root.isEmpty() ? Status::Confirmed : Status::PermissionDenied;
    if (!visibleNotebook(access.grant, id))
        return Status::ItemNotFound;
    return writable(row(library->notebooks(), id), access.sharesEnforced) ? Status::Confirmed : Status::PermissionDenied;
}

FaristolApiAccess::Status FaristolApiAccess::noteWrite(const Scope &access, const QVariantMap &note, std::optional<QString> destination) const
{
    if (access.status != Status::Confirmed)
        return access.status;
    if (const auto checked = checkPendingTrash(note.value(idKey).toString(), TrashIntersection::Note); checked != Status::Confirmed)
        return checked;
    if (destination) {
        if (const auto checked = checkPendingTrash(*destination, TrashIntersection::Notebook); checked != Status::Confirmed)
            return checked;
    }
    if (!visibleNote(access.grant, note))
        return Status::ItemNotFound;
    if (!access.grant.notesWrite)
        return Status::PermissionDenied;
    if (!destination)
        return Status::Confirmed;
    if (const auto parent = writableParent(access, *destination, false); parent != Status::Confirmed)
        return parent;
    // A source without sharesEnforced refuses every shared item already.
    const bool crossShare = access.sharesEnforced && LibrarySource::movesAcrossShares(note, *destination, row(library->notebooks(), *destination));
    return crossShare ? Status::ReadOnly : Status::Confirmed;
}

FaristolApiAccess::Status FaristolApiAccess::notebookMutationScope(const Scope &access,
                                                                   const QString &id,
                                                                   const std::optional<QString> &destination,
                                                                   const LibrarySource::NotebookTree &tree,
                                                                   const QStringList &paths)
{
    if (access.status != Status::Confirmed)
        return access.status;

    QHash<QString, QVariantMap> folders;
    QMultiHash<QString, QString> children;
    for (const auto &value : tree.folders) {
        auto item = value.toMap();
        const auto id = item.value(idKey).toString();
        if (!live(item))
            continue;
        if (folders.contains(id))
            return Status::BackendUnavailable;
        children.insert(item.value(parentKey).toString(), id);
        folders.insert(id, std::move(item));
    }
    const auto lookup = [&folders](const QString &id) {
        return folders.value(id);
    };
    const auto visible = [&](const QString &id) {
        return visibleNotebookUsing(access.grant.root, id, lookup);
    };
    const auto canWrite = [&access](const QVariantMap &item) {
        return writable(item, access.sharesEnforced) && !item.value(u"is_shared"_s).toBool();
    };
    if (!visible(id))
        return Status::ItemNotFound;
    if (!access.grant.notebooksWrite)
        return Status::PermissionDenied;
    if (destination) {
        // Moving the grant root changes the hierarchy outside the granted tree,
        // even if the caller supplies another notebook it can read.
        if (id == access.grant.root)
            return Status::PermissionDenied;
        if (destination->isEmpty() && !access.grant.root.isEmpty())
            return Status::PermissionDenied;
        if (!destination->isEmpty() && !visible(*destination))
            return Status::ItemNotFound;
        if (!destination->isEmpty() && !canWrite(lookup(*destination)))
            return Status::PermissionDenied;
        for (auto parent = *destination; !parent.isEmpty(); parent = lookup(parent).value(parentKey).toString()) {
            if (parent == id)
                return Status::InvalidParent;
        }
        if (access.sharesEnforced && LibrarySource::movesAcrossShares(lookup(id), *destination, lookup(*destination)))
            return Status::ReadOnly;
    }
    for (const auto &parent : paths) {
        if (parent.isEmpty() && !access.grant.root.isEmpty())
            return Status::PermissionDenied;
        if (!parent.isEmpty() && !visible(parent))
            return Status::ItemNotFound;
    }

    QStringList pending{id};
    QSet<QString> seen;
    while (!pending.isEmpty()) {
        const auto id = pending.takeLast();
        if (seen.contains(id) || !canWrite(lookup(id)))
            return Status::PermissionDenied;
        seen.insert(id);
        pending.append(children.values(id));
    }
    for (const auto &value : tree.notes) {
        const auto note = value.toMap();
        if (live(note) && seen.contains(note.value(parentKey).toString()) && !canWrite(note))
            return Status::PermissionDenied;
    }
    return Status::Confirmed;
}

void FaristolApiAccess::manageNotebook(const QString &id, std::optional<QString> destination, Checked done) const
{
    verifyNotebookMutation(id, destination, {}, [done = std::move(done)](Status status, LibrarySource::NotebookTree) {
        done(status);
    });
}

void FaristolApiAccess::verifyNotebookMutation(const QString &id,
                                               const std::optional<QString> &destination,
                                               const QStringList &paths,
                                               LibrarySource::NotebookTreeDone done) const
{
    if (const auto allowed = checkPendingTrash(id, TrashIntersection::WriteTree); allowed != Status::Confirmed) {
        done(allowed, {});
        return;
    }
    if (destination && !destination->isEmpty()) {
        if (const auto allowed = checkPendingTrash(*destination, TrashIntersection::Notebook); allowed != Status::Confirmed) {
            done(allowed, {});
            return;
        }
    }
    library->activeSource()->readNotebookTree(
        [request = *this] {
            return request.status() == Status::Confirmed;
        },
        [request = *this, id, destination, paths, done = std::move(done)](Status status, LibrarySource::NotebookTree tree) {
            const auto access = request.scope();
            if (access.status != Status::Confirmed)
                status = access.status;
            else if (status == Status::Confirmed)
                status = notebookMutationScope(access, id, destination, tree, paths);
            done(status, std::move(tree));
        });
}

void FaristolApiAccess::patchNotebook(const QString &id,
                                      const QByteArray &key,
                                      const QByteArray &ifMatch,
                                      const QVariantMap &edits,
                                      LibraryOperations::ApiWriteDone done) const
{
    const auto access = scope();
    if (access.status != Status::Confirmed) {
        done({0, access.status, {}, {}, {}});
        return;
    }
    const auto destination = edits.contains(parentKey) ? std::optional(edits.value(parentKey).toString()) : std::nullopt;
    const auto authorize = [request = *this, root = access.grant.root](const QVariantMap &) {
        const auto latest = request.scope();
        if (latest.status != Status::Confirmed)
            return latest.status;
        return latest.grant.notebooksWrite && latest.grant.root == root ? Status::Confirmed : Status::PermissionDenied;
    };
    // Admission leaves denied requests uncached. Check again in the shared queue,
    // where earlier writes or Joplin itself may have changed the affected subtree.
    manageNotebook(id, destination, [request = *this, id, key, ifMatch, edits, destination, authorize, root = access.grant.root, done](Status verified) {
        if (verified == Status::Confirmed)
            verified = authorize({});
        if (verified != Status::Confirmed) {
            done({0, verified, {}, {}, {}});
            return;
        }
        const auto verifiedTree = std::make_shared<LibrarySource::NotebookTree>();
        request.library->patchFromApi(
            request.generation,
            request.clientId,
            key,
            {true, id, edits, ifMatch, authorize},
            [request, id, destination, verifiedTree](const QStringList &paths, Checked checked) {
                request.verifyNotebookMutation(id, destination, paths, [verifiedTree, checked](Status status, LibrarySource::NotebookTree tree) {
                    if (status == Status::Confirmed)
                        *verifiedTree = std::move(tree);
                    checked(status);
                });
            },
            [verifiedTree, root](const QVariantMap &item) {
                return notebookWritePath(*verifiedTree, root, item);
            },
            done);
    });
}

void FaristolApiAccess::updateNote(const QString &id, const QByteArray &ifMatch, const QVariantMap &edits, LibraryOperations::ApiWriteDone done) const
{
    const auto destination = edits.contains(parentKey) ? std::optional(edits.value(parentKey).toString()) : std::nullopt;
    const auto authorize = [request = *this, id, destination](const QVariantMap &note) {
        if (const auto checked = request.checkPendingTrash(id, TrashIntersection::Note); checked != Status::Confirmed)
            return checked;
        const auto access = request.scope();
        if (access.status != Status::Confirmed)
            return access.status;
        return request.noteWrite(access, note.isEmpty() ? row(request.library->notes(), id) : note, destination);
    };
    if (const auto allowed = authorize({}); allowed != Status::Confirmed) {
        done({0, allowed, {}, {}, {}});
        return;
    }
    const auto previousParent = row(library->notes(), id).value(parentKey).toString();
    QStringList parents{previousParent};
    if (destination)
        parents.append(*destination);
    verifyPaths(parents, [request = *this, id, ifMatch, edits, authorize, previousParent, done = std::move(done)](Status verified) {
        if (verified == Status::Confirmed)
            verified = authorize({});
        if (verified != Status::Confirmed) {
            done({0, verified, {}, {}, {}});
            return;
        }
        request.library->updateNoteFromApi(
            request.generation,
            id,
            ifMatch,
            edits,
            [request, authorize, done](LibraryOperations::ApiWriteResult result) {
                if (const auto allowed = authorize(result.note); allowed != Status::Confirmed) {
                    done({result.operationId, allowed, {}, {}, {}});
                    return;
                }
                if (result.status != Status::Confirmed) {
                    done(std::move(result));
                    return;
                }
                const auto parent = result.note.value(parentKey).toString();
                request.verifyPaths({parent}, [authorize, done, result = std::move(result)](Status verified) mutable {
                    if (verified == Status::Confirmed)
                        verified = authorize(result.note);
                    if (verified != Status::Confirmed)
                        result = {result.operationId, verified, {}, {}, {}};
                    done(std::move(result));
                });
            },
            [request, id, authorize, previousParent](const QVariantMap &note) {
                if (const auto allowed = authorize(note); allowed != Status::Confirmed)
                    return allowed;
                const auto current = note.isEmpty() ? row(request.library->notes(), id) : note;
                return current.value(parentKey).toString() == previousParent ? Status::Confirmed : Status::ItemNotFound;
            });
    });
}

void FaristolApiAccess::patchNote(const QString &id,
                                  const QByteArray &key,
                                  const QByteArray &ifMatch,
                                  const QVariantMap &edits,
                                  LibraryOperations::ApiWriteDone done,
                                  LibraryOperations::SnapshotNotePath snapshotPath,
                                  const QString &unlinkResource) const
{
    const auto destination = edits.contains(parentKey) ? std::optional(edits.value(parentKey).toString()) : std::nullopt;
    const auto authorize = [request = *this, id, destination](const QVariantMap &note) {
        if (const auto checked = request.checkPendingTrash(id, TrashIntersection::Note); checked != Status::Confirmed)
            return checked;
        const auto access = request.scope();
        if (access.status != Status::Confirmed)
            return access.status;
        return request.noteWrite(access, note.isEmpty() ? row(request.library->notes(), id) : note, destination);
    };
    if (const auto allowed = authorize({}); allowed != Status::Confirmed) {
        done({0, allowed, {}, {}, {}});
        return;
    }
    QStringList parents{row(library->notes(), id).value(parentKey).toString()};
    if (destination)
        parents.append(*destination);
    const auto verify = [request = *this](const QStringList &parents, Checked done) {
        request.verifyPaths(parents, std::move(done));
    };
    verify(parents,
           [request = *this, id, key, ifMatch, edits, authorize, verify, done = std::move(done), snapshotPath = std::move(snapshotPath), unlinkResource](
               Status checked) {
               if (checked == Status::Confirmed)
                   checked = authorize({});
               if (checked != Status::Confirmed) {
                   done({0, checked, {}, {}, {}});
                   return;
               }
               request.library->patchFromApi(
                   request.generation,
                   request.clientId,
                   key,
                   {false, id, edits, ifMatch, authorize, unlinkResource},
                   verify,
                   snapshotPath,
                   [request, id, authorize, verify, done](LibraryOperations::ApiWriteResult result) {
                       if (const auto allowed = authorize(result.note); allowed != Status::Confirmed) {
                           done({result.operationId, allowed, {}, {}, {}});
                           return;
                       }
                       if (result.status != Status::Confirmed) {
                           done(std::move(result));
                           return;
                       }
                       const auto current = row(request.library->notes(), id);
                       QStringList parents{result.sourceParent, current.value(parentKey).toString(), result.note.value(parentKey).toString()};
                       addSnapshotParents(parents, result.notebookPath);
                       verify(parents, [authorize, done, result = std::move(result)](Status checked) mutable {
                           if (checked == Status::Confirmed)
                               checked = authorize({});
                           if (checked == Status::Confirmed)
                               checked = authorize(result.note);
                           done(checked == Status::Confirmed ? std::move(result) : LibraryOperations::ApiWriteResult{result.operationId, checked, {}, {}, {}});
                       });
                   });
           });
}

FaristolApiAccess::Status FaristolApiAccess::createPermission(const LibraryOperations::ApiCreateRequest &request, const QString &resultId) const
{
    const auto access = scope();
    if (access.status != Status::Confirmed)
        return access.status;
    if (!request.target.isEmpty()) {
        if (const auto checked = checkPendingTrash(request.target, request.kind == Kind::Attachment ? TrashIntersection::Note : TrashIntersection::Notebook);
            checked != Status::Confirmed)
            return checked;
    }
    if (request.kind == Kind::Attachment)
        return noteWrite(access, row(library->notes(), request.target), {});
    const bool notebook = request.kind == Kind::Notebook;
    const auto parent = writableParent(access, request.target, notebook);
    if (parent != Status::Confirmed)
        return parent;
    if (notebook ? !access.grant.notebooksWrite : !access.grant.notesWrite)
        return Status::PermissionDenied;
    if (!resultId.isEmpty()) {
        const bool visible = notebook ? visibleNotebook(access.grant, resultId) : visibleNote(access.grant, row(library->notes(), resultId));
        if (!visible)
            return Status::ItemNotFound;
    }
    return Status::Confirmed;
}

void FaristolApiAccess::create(const QByteArray &key,
                               LibraryOperations::ApiCreateRequest request,
                               LibraryOperations::ApiCreateDone done,
                               LibraryOperations::SnapshotNotePath snapshotPath) const
{
    if (const auto allowed = createPermission(request, {}); allowed != Status::Confirmed) {
        done({0, allowed, {}, {}, {}, {}, {}});
        return;
    }
    // The retained authorization callback needs only the operation's kind and
    // target. Leave the file/body payload with the journalled operation.
    LibraryOperations::ApiCreateRequest target{request.kind, request.target, {}, {}, {}, {}, {}};
    const auto parent = target.kind == Kind::Attachment ? row(library->notes(), target.target).value(parentKey).toString() : target.target;
    verifyPaths(parent.isEmpty() ? QStringList() : QStringList{parent},
                [scope = *this, key, request = std::move(request), target, parent, done = std::move(done), snapshotPath = std::move(snapshotPath)](
                    Status verified) mutable {
                    if (verified == Status::Confirmed)
                        verified = scope.createPermission(target, {});
                    if (verified != Status::Confirmed) {
                        done({0, verified, {}, {}, {}, {}, {}});
                        return;
                    }
                    const auto verify = [scope, target](const QStringList &parents, Checked done) {
                        if (!target.target.isEmpty()) {
                            const auto pending =
                                scope.checkPendingTrash(target.target, target.kind == Kind::Attachment ? TrashIntersection::Note : TrashIntersection::Notebook);
                            if (pending != Status::Confirmed)
                                return done(pending);
                        }
                        if (target.kind == Kind::Attachment)
                            return done(Status::Confirmed);
                        auto paths = parents;
                        paths.removeAll(QString());
                        scope.verifyPaths(paths, std::move(done));
                    };
                    scope.library->createFromApi(
                        scope.generation,
                        scope.clientId,
                        key,
                        std::move(request),
                        [scope, target](const QString &resultId) {
                            return scope.createPermission(target, resultId) == Status::Confirmed;
                        },
                        [scope, target, parent, done](LibraryOperations::ApiCreateResult result) {
                            if (result.status != Status::Confirmed) {
                                done(std::move(result));
                                return;
                            }
                            const auto id = result.item.value(idKey).toString();
                            QStringList paths;
                            if (!parent.isEmpty())
                                paths.append(parent);
                            if (target.kind == Kind::Notebook) {
                                paths.append(id);
                                addSnapshotParents(paths, result.notebookPath);
                            } else if (target.kind == Kind::Note) {
                                paths.append(row(scope.library->notes(), id).value(parentKey).toString());
                                addSnapshotParents(paths, result.notebookPath);
                            }
                            scope.verifyPaths(paths, [scope, target, id, result = std::move(result), done](Status verified) mutable {
                                if (verified != Status::Confirmed || scope.createPermission(target, id) != Status::Confirmed)
                                    result = {result.operationId, Status::PermissionDenied, {}, {}, {}, {}, {}};
                                done(std::move(result));
                            });
                        },
                        [scope, target, parent](const QVariantMap &note, const QString &resourceId) {
                            const auto access = scope.scope();
                            if (access.status != Status::Confirmed || !access.grant.notesWrite)
                                return false;
                            const auto current = note.isEmpty() ? row(scope.library->notes(), target.target) : note;
                            return scope.visibleNote(access.grant, current)
                                && (target.kind != Kind::Attachment || current.value(parentKey).toString() == parent)
                                && (resourceId.isEmpty() || FaristolResourceLinks::contains(note, resourceId));
                        },
                        verify,
                        std::move(snapshotPath));
                });
}

FaristolApiAccess::Status FaristolApiAccess::checkPendingTrash(const QString &id, TrashIntersection route) const
{
    const auto access = scope();
    return access.status == Status::Confirmed ? library->pendingTrash(access.grant.root, id, route) : access.status;
}

void FaristolApiAccess::trashList(TrashListDone done) const
{
    if (const auto status = checkPendingTrash({}, TrashIntersection::ScopedList); status != Status::Confirmed) {
        done(status, {});
        return;
    }
    library->activeSource()->readTrashTree(
        [request = *this] {
            return request.status() == Status::Confirmed;
        },
        [request = *this, done = std::move(done)](Status status, LibrarySource::NotebookTree rows) {
            if (status == Status::Confirmed)
                status = request.checkPendingTrash({}, TrashIntersection::ScopedList);
            if (status != Status::Confirmed)
                return done(status, {});
            const FaristolTrashTree tree(rows);
            if (!tree.valid())
                return done(Status::BackendUnavailable, {});
            QVariantList candidates;
            for (const auto &key : tree.trashItems(request.scope().grant.root)) {
                auto candidate = tree.item(key);
                candidate.insert(u"notebook"_s, FaristolTrashTree::notebook(key));
                candidate.insert(u"projection"_s, tree.projectParent(request.scope().grant.root, candidate.value(parentKey).toString()));
                candidates.append(std::move(candidate));
            }
            done(Status::Confirmed, std::move(candidates));
        });
}

void FaristolApiAccess::readTrashEntry(bool notebook, const QString &id, const QString &expectedRoot, ReadDone done) const
{
    library->activeSource()->readTrashItem(
        notebook,
        id,
        [request = *this] {
            return request.status() == Status::Confirmed;
        },
        [request = *this, expectedRoot, done = std::move(done)](LibrarySource::WriteResult result) {
            const auto access = request.scope();
            if (access.status != Status::Confirmed || access.grant.root != expectedRoot)
                return done({access.status == Status::Confirmed ? Status::ItemNotFound : access.status, {}, {}});
            if (const auto checked = request.checkPendingTrash({}, TrashIntersection::ScopedList); checked != Status::Confirmed)
                return done({checked, {}, {}});
            done(std::move(result));
        });
}

void FaristolApiAccess::changeTrash(const QByteArray &key, LibraryOperations::TrashRequest write, LibraryOperations::ApiWriteDone done) const
{
    const auto access = scope();
    if (access.status != Status::Confirmed) {
        done({0, access.status, {}, {}, {}});
        return;
    }
    const auto authorize = [request = *this, notebook = write.notebook] {
        const auto access = request.scope();
        return LibraryOperations::TrashAccess{access.status, access.grant.root, notebook ? access.grant.notebooksWrite : access.grant.notesWrite};
    };
    library->changeTrashFromApi(generation, clientId, key, std::move(write), authorize, std::move(done));
}
