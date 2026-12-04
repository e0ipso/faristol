#include "FolioApiAccess.h"

#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextDocument>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
using Status = FolioApiAccess::Status;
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

bool writable(const QVariantMap &item)
{
    return live(item) && !item.value(u"encryption_applied"_s).toBool() && !item.value(u"is_locked"_s).toBool()
        && item.value(u"share_id"_s).toString().isEmpty();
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

bool hasResource(const QVariantMap &note, const QString &id)
{
    if (!note.contains(u"body"_s) || !LibrarySource::validResourceId(id))
        return false;
    const auto url = u":/"_s + id;
    const auto body = note.value(u"body"_s).toString();
    if (!body.contains(url, Qt::CaseInsensitive))
        return false;

    // Parse destinations so literal links in code and unused link definitions do
    // not count. A plain mention of the ID does not authorize reading bytes.
    QTextDocument document;
    auto font = document.defaultFont();
    font.setPixelSize(16);
    document.setDefaultFont(font);
    if (note.value(u"markup_language"_s).toInt() == 2) {
        document.setHtml(body);
    } else {
        // Qt's Markdown importer buffers an open inline HTML tag and loses an
        // unclosed void image. Keep the token as HTML and close it explicitly so
        // the Markdown parser still decides whether it is markup or literal text.
        static const QRegularExpression openImage(
            uR"rx((<img(?:\s++[a-z_:][a-z0-9_.:-]*+(?:\s*+=\s*+(?:"[^"]*+"|'[^']*+'|[^\s"'=<>`]++))?+)++\s*+)(?<!/)>)rx"_s,
            QRegularExpression::CaseInsensitiveOption);
        QString markdown = body;
        markdown.replace(openImage, u"\\1 />"_s);
        document.setMarkdown(markdown, QTextDocument::MarkdownDialectGitHub);
    }
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto format = it.fragment().charFormat();
            if ((format.isAnchor() && format.anchorHref().compare(url, Qt::CaseInsensitive) == 0)
                || (format.isImageFormat() && format.toImageFormat().name().compare(url, Qt::CaseInsensitive) == 0))
                return true;
        }
    }
    return false;
}
}

FolioApiAccess::FolioApiAccess(LibraryOperations &library, FolioClientCredentials &credentials, const QHttpHeaders &headers)
    : library(&library)
    , credentials(&credentials)
    , headers(headers)
    , generation(library.mutationLibraryId())
    , identity(library.activeSource() ? library.activeSource()->mutationIdentity() : QByteArray())
    , clientId(credentials.authenticateBearer(headers))
{
}

FolioApiAccess::Scope FolioApiAccess::scope() const
{
    const auto client = credentials ? credentials->authenticatedClient(headers) : std::nullopt;
    if (!client || clientId.isEmpty() || client->id != clientId)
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
    return {Status::Confirmed, *client->grant};
}

FolioApiAccess::Status FolioApiAccess::status() const
{
    return scope().status;
}

bool FolioApiAccess::visibleNotebook(const FolioClientCredentials::Grant &grant, QString id) const
{
    return visibleNotebookUsing(grant.root, std::move(id), [this](const QString &id) {
        return row(library->notebooks(), id);
    });
}

bool FolioApiAccess::visibleNote(const FolioClientCredentials::Grant &grant, const QVariantMap &note) const
{
    return live(note) && visibleNotebook(grant, note.value(parentKey).toString());
}

void FolioApiAccess::verifyPaths(const QStringList &notebookIds, Checked done) const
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
        [request = *this, notebookIds, expected, done = std::move(done)](bool verified) {
            const auto latest = request.scope();
            if (latest.status != Status::Confirmed) {
                done(latest.status);
                return;
            }
            if (verified) {
                for (const auto &id : notebookIds)
                    verified &= request.visibleNotebook(latest.grant, id);
                for (const auto &[id, parent] : expected)
                    verified &= row(request.library->notebooks(), id).value(parentKey).toString() == parent;
            }
            done(verified ? Status::Confirmed : Status::ItemNotFound);
        });
}

QVariantMap FolioApiAccess::projectNotebook(const FolioClientCredentials::Grant &grant, QVariantMap notebook) const
{
    const auto id = notebook.value(idKey).toString();
    if (!visibleNotebook(grant, id))
        return {};
    if (id == grant.root)
        notebook.insert(parentKey, QString());
    return notebook;
}

void FolioApiAccess::readNotebook(const QString &id, ReadDone done, bool withRevision) const
{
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

QVariantMap FolioApiAccess::noteSummary(const QString &id) const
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

QVariantList FolioApiAccess::notebooks() const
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

QVariantList FolioApiAccess::noteSummaries() const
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

void FolioApiAccess::readNote(const QString &id, ReadDone done) const
{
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

void FolioApiAccess::readAttachment(const QString &noteId, const QString &resourceId, ResourceReader read, ReadDone done) const
{
    readNote(noteId, [request = *this, noteId, resourceId, read = std::move(read), done = std::move(done)](LibrarySource::WriteResult note) {
        if (note.status != Status::Confirmed || !hasResource(note.note, resourceId)) {
            done({note.status == Status::Confirmed ? Status::ItemNotFound : note.status, {}, {}});
            return;
        }
        read(*request.library->activeSource(), resourceId, [request, noteId, resourceId, done](LibrarySource::WriteResult resource) {
            request.readNote(noteId, [resourceId, done, resource = std::move(resource)](LibrarySource::WriteResult note) mutable {
                if (note.status != Status::Confirmed || !hasResource(note.note, resourceId))
                    done({note.status == Status::Confirmed ? Status::ItemNotFound : note.status, {}, {}});
                else if (resource.status != Status::Confirmed || resource.note.value(idKey).toString().compare(resourceId, Qt::CaseInsensitive) != 0)
                    done({resource.status == Status::Confirmed ? Status::ItemNotFound : resource.status, {}, {}});
                else
                    done(std::move(resource));
            });
        });
    });
}

FolioApiAccess::Status FolioApiAccess::writableParent(const FolioClientCredentials::Grant &grant, const QString &id, bool rootAllowed) const
{
    if (id.isEmpty())
        return rootAllowed && grant.root.isEmpty() ? Status::Confirmed : Status::PermissionDenied;
    if (!visibleNotebook(grant, id))
        return Status::ItemNotFound;
    return writable(row(library->notebooks(), id)) ? Status::Confirmed : Status::PermissionDenied;
}

FolioApiAccess::Status FolioApiAccess::noteWrite(const Scope &access, const QVariantMap &note, std::optional<QString> destination) const
{
    if (access.status != Status::Confirmed)
        return access.status;
    if (!visibleNote(access.grant, note))
        return Status::ItemNotFound;
    if (!access.grant.notesWrite)
        return Status::PermissionDenied;
    return destination ? writableParent(access.grant, *destination, false) : Status::Confirmed;
}

FolioApiAccess::Status FolioApiAccess::notebookMutationScope(const Scope &access,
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
    const auto canWrite = [](const QVariantMap &item) {
        return writable(item) && !item.value(u"is_shared"_s).toBool();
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

void FolioApiAccess::manageNotebook(const QString &id, std::optional<QString> destination, Checked done) const
{
    verifyNotebookMutation(id, destination, {}, [done = std::move(done)](Status status, LibrarySource::NotebookTree) {
        done(status);
    });
}

void FolioApiAccess::verifyNotebookMutation(const QString &id,
                                            const std::optional<QString> &destination,
                                            const QStringList &paths,
                                            LibrarySource::NotebookTreeDone done) const
{
    if (const auto allowed = scope().status; allowed != Status::Confirmed) {
        done(allowed, {});
        return;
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

void FolioApiAccess::patchNotebook(const QString &id,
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

void FolioApiAccess::updateNote(const QString &id, const QByteArray &ifMatch, const QVariantMap &edits, LibraryOperations::ApiWriteDone done) const
{
    const auto destination = edits.contains(parentKey) ? std::optional(edits.value(parentKey).toString()) : std::nullopt;
    const auto authorize = [request = *this, id, destination](const QVariantMap &note) {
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

void FolioApiAccess::patchNote(const QString &id,
                               const QByteArray &key,
                               const QByteArray &ifMatch,
                               const QVariantMap &edits,
                               LibraryOperations::ApiWriteDone done,
                               LibraryOperations::SnapshotNotePath snapshotPath) const
{
    const auto destination = edits.contains(parentKey) ? std::optional(edits.value(parentKey).toString()) : std::nullopt;
    const auto authorize = [request = *this, id, destination](const QVariantMap &note) {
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
           [request = *this, id, key, ifMatch, edits, authorize, verify, done = std::move(done), snapshotPath = std::move(snapshotPath)](Status checked) {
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
                   {false, id, edits, ifMatch, authorize},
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

FolioApiAccess::Status FolioApiAccess::createPermission(const LibraryOperations::ApiCreateRequest &request, const QString &resultId) const
{
    const auto access = scope();
    if (access.status != Status::Confirmed)
        return access.status;
    if (request.kind == Kind::Attachment)
        return noteWrite(access, row(library->notes(), request.target), {});
    const bool notebook = request.kind == Kind::Notebook;
    const auto parent = writableParent(access.grant, request.target, notebook);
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

void FolioApiAccess::create(const QByteArray &key,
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
                    LibraryOperations::VerifyNoteParents verify;
                    if (target.kind != Kind::Attachment) {
                        verify = [scope](const QStringList &parents, Checked done) {
                            auto paths = parents;
                            paths.removeAll(QString());
                            scope.verifyPaths(paths, std::move(done));
                        };
                    }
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
                                && (resourceId.isEmpty() || hasResource(note, resourceId));
                        },
                        std::move(verify),
                        std::move(snapshotPath));
                });
}
