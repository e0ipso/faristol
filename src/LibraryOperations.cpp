#include "LibraryOperations.h"
#include "ApiCreateJournal.h"
#include <QPointer>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QTimer>

using namespace Qt::StringLiterals;

LibraryOperations::LibraryOperations(const QString &indexDirectory, QObject *parent)
    : QObject(parent)
    , createJournal(std::make_unique<ApiCreateJournal>(indexDirectory))
    , index(&noteModel, indexDirectory, this)
{
}

LibraryOperations::~LibraryOperations() = default;

LibraryOperations::LibraryOperations(LibrarySource &source, const QString &indexDirectory, const QString &indexName, RemoteSearch *remote, QObject *parent)
    : LibraryOperations(indexDirectory, parent)
{
    attachSource(
        &source,
        [indexName]() {
            return indexName;
        },
        remote);
}

template<typename... Args>
void LibraryOperations::relay(LibrarySource *source, void (LibrarySource::*from)(Args...), void (LibraryOperations::*to)(Args...))
{
    connect(source, from, this, [this, source, to](Args... args) {
        if (source == active)
            Q_EMIT(this->*to)(args...);
    });
}

void LibraryOperations::attachSource(LibrarySource *source, std::function<QString()> indexName, RemoteSearch *remote)
{
    connect(source, &LibrarySource::libraryReady, this, [this, source, indexName, remote](const QVariantList &folders, const QVariantList &notes) {
        start(source, remote, folders, notes);
        // The index opens before the source reads its bodies, so the source can skip the
        // unchanged ones.
        openIndex(source, indexName(), remote, notes);
        listedIdentity = source->mutationIdentity();
        setListed(true);
        Q_EMIT libraryReady(folders, notes);
        Q_EMIT libraryListed();
    });
    // A library that arrives in parts shows its first rows at once (JOPL-0211, JOPL-0213). Its
    // index opens once every row is listed, so it never drops the notes that are still to come.
    connect(source, &LibrarySource::libraryStarted, this, [this, source, remote](const QVariantList &folders, const QVariantList &notes) {
        start(source, remote, folders, notes);
        Q_EMIT libraryReady(folders, notes);
    });
    connect(source, &LibrarySource::libraryChanged, this, [this, source](const QVariantList &folders, const QVariantList &notes, const QStringList &removed) {
        if (source != active)
            return;
        const int shownNotes = noteModel.revision();
        notebookModel.upsertRows(folders);
        noteModel.upsertRows(notes);
        if (!removed.isEmpty()) {
            notebookModel.remove(removed);
            noteModel.remove(removed);
            index.remove(removed);
        }
        // The service searches its own notes, so a sync that changed them can change its results. The
        // pages of a first listing do not.
        if (activeRemote && listed && noteModel.revision() != shownNotes)
            index.notesEdited();
        // The parts of a first listing and the deletes in the Scratchpad are no outside changes.
        if (!canSync())
            return;
        QStringList changed;
        for (const auto &row : folders + notes)
            changed.append(row.toMap().value(u"id"_s).toString());
        Q_EMIT itemsChangedElsewhere(changed, removed);
    });
    connect(source, &LibrarySource::libraryListed, this, [this, source, indexName, remote]() {
        if (source != active)
            return;
        openIndex(source, indexName(), remote, noteModel.rows());
        listedIdentity = source->mutationIdentity();
        setListed(true);
        Q_EMIT libraryListed();
    });
    connect(source, &LibrarySource::failed, this, [this, source](const QString &reason) {
        if (!source->collectingLocalSave())
            Q_EMIT failed(reason);
    });
    connect(source, &LibrarySource::loadProgress, this, [this](bool loading, int loaded, int total) {
        const LoadProgress next{loading, loading ? loaded : 0, loading ? total : 0};
        if (next == load)
            return;
        load = next;
        Q_EMIT loadingChanged();
    });
    // The bodies go to the search index; the window never holds them (JOPL-0209).
    connect(source, &LibrarySource::searchBodiesReady, this, [this, source](const QVariantMap &bodies) {
        if (source != active)
            return;
        indexBodies(bodies);
        Q_EMIT searchBodiesReady(bodies);
    });
    connect(source, &LibrarySource::searchNotesReconciled, this, [this, source](const QVariantList &updated, const QStringList &removed) {
        if (source != active)
            return;
        reconcileNotes(updated, removed);
        index.remove(removed);
        for (const auto &value : updated) {
            const auto row = value.toMap();
            if (row.contains(u"title"_s))
                index.retitle(row.value(u"id"_s).toString(), row.value(u"title"_s).toString());
        }
        Q_EMIT searchNotesReconciled(updated, removed);
    });
    // A finished load is reported once the index holds every body that the load read.
    connect(source, &LibrarySource::searchLoadFinished, this, [this, source, remote](bool complete) {
        if (source != active)
            return;
        if (remote) {
            Q_EMIT searchLoadFinished(complete);
            return;
        }
        index.flush([this, source, complete]() {
            if (source != active)
                return;
            index.optimize();
            Q_EMIT searchLoadFinished(complete);
        });
    });
    relay(source, &LibrarySource::noteReady, &LibraryOperations::noteReady);
    relay(source, &LibrarySource::noteOpenFailed, &LibraryOperations::noteOpenFailed);
    relay(source, &LibrarySource::notePreviewReady, &LibraryOperations::notePreviewReady);
    relay(source, &LibrarySource::notePreviewFailed, &LibraryOperations::notePreviewFailed);
    relay(source, &LibrarySource::notebookResolved, &LibraryOperations::notebookResolved);
    connect(source, &LibrarySource::saved, this, [this, source](const QVariantMap &note) {
        if (source != active || source->collectingLocalSave())
            return;
        reconcileSavedNote(note);
        Q_EMIT saved(note);
    });
    connect(source, &LibrarySource::saveConflict, this, [this, source](const QString &reason) {
        if (source == active && !source->collectingLocalSave())
            Q_EMIT saveConflict(reason);
    });
}

void LibraryOperations::start(LibrarySource *source, RemoteSearch *remote, const QVariantList &folders, const QVariantList &notes)
{
    listedIdentity.clear();
    // A source object can be reused for a different connection or sync target.
    if (active == source)
        ++libraryId;
    activate(source, remote);
    setListed(false);
    notebookModel.reset(folders);
    noteModel.reset(notes);
    // Remote search keeps no local index.
    if (remote)
        index.close();
}

void LibraryOperations::reconcileNotes(const QVariantList &updated, const QStringList &removed)
{
    noteModel.remove(removed);
    for (const auto &value : updated) {
        const auto row = value.toMap();
        const auto current = noteModel.get(row.value(u"id"_s).toString()).toMap();
        bool newer = false, older = false;
        const double time = row.value(u"updated_time"_s).toDouble(&newer);
        const double shown = current.value(u"updated_time"_s).toDouble(&older);
        // A note open may already have recorded a newer version of the same note.
        if (!current.isEmpty() && newer && older && time >= shown)
            noteModel.update(current.value(u"id"_s).toString(), row);
    }
}

void LibraryOperations::openIndex(LibrarySource *source, const QString &name, RemoteSearch *remote, const QVariantList &notes)
{
    // The service searches on its own side, so Faristol keeps no index or bodies of it (JOPL-0213).
    if (remote) {
        index.close();
        source->setIndexedStamps({});
        return;
    }
    // Only notes with a readable body stay in the index: one that is now encrypted, locked or in
    // the trash leaves it.
    QStringList ids;
    ids.reserve(notes.size());
    for (const auto &value : notes) {
        const auto row = value.toMap();
        const auto flag = [&row](const QString &key) {
            return row.value(key).toLongLong() != 0;
        };
        if (!flag(u"encryption_applied"_s) && !flag(u"is_locked"_s) && !flag(u"deleted_time"_s))
            ids.append(row.value(u"id"_s).toString());
    }
    source->setIndexedStamps(index.open(name, ids));
}

QVariantMap LibraryOperations::indexEntry(const QVariantMap &note)
{
    const auto body = note.value(u"body"_s);
    if (body.typeId() != QMetaType::QString || note.value(u"deleted_time"_s).toLongLong())
        return {};
    return {{u"id"_s, note.value(u"id"_s)},
            {u"title"_s, note.value(u"title"_s)},
            {u"body"_s, body},
            {u"markup_language"_s, note.value(u"markup_language"_s, 1)}};
}

void LibraryOperations::indexBodies(const QVariantMap &bodies)
{
    QVariantList entries;
    entries.reserve(bodies.size());
    for (auto body = bodies.cbegin(); body != bodies.cend(); ++body) {
        auto entry = body->toMap();
        const auto row = noteModel.get(body.key()).toMap();
        entry.insert(u"id"_s, body.key());
        entry.insert(u"title"_s, row.value(u"title"_s));
        entries.append(entry);
    }
    index.write(entries);
}

void LibraryOperations::recordNote(const QVariantMap &note)
{
    const auto id = note.value(u"id"_s).toString();
    if (id.isEmpty())
        return;
    const auto entry = indexEntry(note);
    if (entry.isEmpty())
        index.remove({id});
    else
        index.write({entry});
}

void LibraryOperations::updateNoteSummary(const QVariantMap &note)
{
    const auto id = note.value(u"id"_s).toString();
    const auto row = noteModel.get(id).toMap();
    if (row.isEmpty())
        return;
    const QVariantMap summary{{u"parent_id"_s, note.value(u"parent_id"_s)},
                              {u"title"_s, note.value(u"title"_s)},
                              {u"updated_time"_s, note.value(u"updated_time"_s)}};
    for (auto field = summary.cbegin(); field != summary.cend(); ++field) {
        if (row.value(field.key()) != field.value()) {
            noteModel.update(id, summary);
            index.retitle(id, note.value(u"title"_s).toString());
            return;
        }
    }
}

void LibraryOperations::addNotebook(const QVariantMap &notebook)
{
    if (!notebookModel.has(notebook.value(u"id"_s).toString()))
        notebookModel.upsert(notebook, LibraryModel::Place::Last);
}

LibraryModel *LibraryOperations::notes()
{
    return &noteModel;
}

LibraryModel *LibraryOperations::notebooks()
{
    return &notebookModel;
}

SearchIndex *LibraryOperations::searchIndex()
{
    return &index;
}

void LibraryOperations::activate(LibrarySource *source, RemoteSearch *remote)
{
    if (active == source)
        return;
    ++libraryId;
    listedIdentity.clear();
    active = source;
    activeRemote = remote;
    index.setRemote(remote);
    setListed(false);
    // With no library open, no rows show. A library that becomes active sets its rows next.
    if (!source) {
        index.close();
        notebookModel.reset({});
        noteModel.reset({});
        if (load != LoadProgress{}) {
            load = {};
            Q_EMIT loadingChanged();
        }
    }
    Q_EMIT sourceChanged();
}

LibrarySource *LibraryOperations::activeSource() const
{
    return active;
}

void LibraryOperations::close()
{
    activate(nullptr);
}

bool LibraryOperations::canSync() const
{
    return active && listed && active->capabilities().sync;
}

bool LibraryOperations::syncing() const
{
    return syncRunning;
}

void LibraryOperations::setListed(bool value)
{
    if (!value)
        setSyncing(false);
    if (std::exchange(listed, value) != value)
        Q_EMIT canSyncChanged();
}

void LibraryOperations::setSyncing(bool value)
{
    if (std::exchange(syncRunning, value) != value)
        Q_EMIT syncingChanged();
}

void LibraryOperations::sync()
{
    if (!active || syncRunning)
        return;
    if (!listed) {
        active->resumeListing();
        return;
    }
    if (!canSync())
        return;
    const LibrarySource::StillCurrent current = [self = QPointer<LibraryOperations>(this), expected = libraryId]() {
        return self && self->mutationLibraryId() == expected;
    };
    setSyncing(true);
    // A source may answer at once, so it starts after control returns to the caller.
    QTimer::singleShot(0, this, [this, current]() {
        if (!current())
            return;
        active->syncLibrary(
            [this]() {
                return LibrarySource::NotebookTree{notebookModel.rows(), noteModel.rows()};
            },
            current,
            [this, current](const QString &reason) {
                if (!current())
                    return;
                setSyncing(false);
                if (current())
                    Q_EMIT syncFinished(reason);
            });
    });
}

bool LibraryOperations::loading() const
{
    return load.loading;
}

int LibraryOperations::loadedItems() const
{
    return load.loaded;
}

int LibraryOperations::itemCount() const
{
    return load.total;
}

void LibraryOperations::loadNote(const QString &id, int requestId)
{
    if (active)
        active->loadNote(id, requestId);
    else
        Q_EMIT noteOpenFailed(requestId, tr("No library is open."));
}

void LibraryOperations::previewNote(const QString &id, int requestId)
{
    if (active)
        active->previewNote(id, requestId);
    else
        Q_EMIT notePreviewFailed(requestId, tr("No library is open."));
}

void LibraryOperations::loadNotebook(const QString &id, int requestId)
{
    if (active)
        active->loadNotebook(id, requestId);
    else
        Q_EMIT notebookResolved(requestId, {}, tr("No library is open."));
}

void LibraryOperations::retrySearchLoad()
{
    if (active)
        active->retrySearchLoad();
}

quint64 LibraryOperations::mutationLibraryId() const
{
    return active ? libraryId : 0;
}

bool LibraryOperations::apiMetadataReady() const
{
    // A source can start opening another library before emitting its first
    // rows. The preceding library's rows cannot authorize the new identity.
    return active && !listedIdentity.isEmpty() && active->mutationIdentity() == listedIdentity;
}

void LibraryOperations::enqueueMutation(quint64 expectedLibrary, RunMutation run, MutationDone dropped)
{
    mutations.enqueue({expectedLibrary, std::move(run), std::move(dropped)});
    drainMutations();
}

void LibraryOperations::drainMutations()
{
    if (drainingMutations)
        return;
    const QScopedValueRollback draining(drainingMutations, true);
    while (!runningMutation && !mutations.isEmpty()) {
        const auto mutation = mutations.dequeue();
        if (!active || mutation.libraryId != libraryId) {
            mutation.dropped();
            continue;
        }
        runningMutation = true;
        const QPointer<LibraryOperations> self(this);
        mutation.run(
            active,
            [self, expected = mutation.libraryId]() {
                return self && self->mutationLibraryId() == expected;
            },
            [self]() {
                if (self) {
                    self->runningMutation = false;
                    self->drainMutations();
                }
            });
    }
}

void LibraryOperations::reconcileSavedNote(const QVariantMap &note, bool fromApi)
{
    noteModel.upsert(note);
    recordNote(note);
    if (activeRemote)
        index.notesEdited();
    if (fromApi)
        Q_EMIT apiNoteChanged(note);
}

void LibraryOperations::queueNoteWrite(quint64 expectedLibrary, LibrarySource::NoteWrite write, LibrarySource::WriteDone done)
{
    using Status = LibrarySource::WriteStatus;
    using Result = LibrarySource::WriteResult;
    const auto changed = [this, expectedLibrary]() -> Result {
        if (!expectedLibrary)
            return {Status::BackendUnavailable, {}, tr("No library is open, so Faristol cannot save this note.")};
        return {Status::LibraryChanged, {}, tr("The library changed before Faristol could confirm the save.")};
    };
    enqueueMutation(
        expectedLibrary,
        [this, write, done, changed](LibrarySource *source, LibrarySource::StillCurrent current, MutationDone settled) {
            const auto finish = [self = QPointer<LibraryOperations>(this), current, settled, done, changed, fromApi = write.fromApi](Result result) {
                if (!self)
                    return;
                if (!current() && result.status != Status::WriteUnconfirmed)
                    result = changed();
                if (result.status == Status::Confirmed)
                    self->reconcileSavedNote(result.note, fromApi);
                done(std::move(result));
                settled();
            };
            const auto run = [source, write, current, finish, changed]() {
                if (!current()) {
                    finish(changed());
                    return;
                }
                if (write.authorize) {
                    const auto status = write.authorize({});
                    if (status != Status::Confirmed) {
                        finish({status, {}, {}});
                        return;
                    }
                }
                source->writeNote(write, current, finish);
            };
            // External callers get their admission ID before backend work or completion.
            if (write.fromApi)
                QTimer::singleShot(0, this, run);
            else
                run();
        },
        [done, changed]() {
            done(changed());
        });
}

void LibraryOperations::saveNote(const QString &folder, const QVariantMap &original, const QVariantMap &edits, int requestId)
{
    const LibrarySource::NoteWrite write{folder, original.value(u"id"_s).toString(), original, edits, {}, false};
    queueNoteWrite(mutationLibraryId(), write, [this, requestId](const LibrarySource::WriteResult &result) {
        finishDesktopSave(requestId, result);
    });
}

void LibraryOperations::finishDesktopSave(int requestId, const LibrarySource::WriteResult &result)
{
    using Status = LibrarySource::WriteStatus;
    if (result.status == Status::Confirmed)
        Q_EMIT saved(result.note);
    else if (result.status == Status::StaleRevision)
        Q_EMIT saveConflict(result.reason);
    else
        Q_EMIT failed(result.reason);
    Q_EMIT desktopSaveFinished(requestId, result.note, result.reason, result.status == Status::StaleRevision);
}

quint64 LibraryOperations::updateNoteFromApi(quint64 expectedLibrary,
                                             const QString &id,
                                             const QByteArray &ifMatch,
                                             const QVariantMap &edits,
                                             ApiWriteDone done,
                                             LibrarySource::NoteAuthorization authorize)
{
    using Status = LibrarySource::WriteStatus;
    const auto operationId = ++nextApiOperation;
    const auto reply = [operationId, done = std::move(done)](const LibrarySource::WriteResult &result) {
        done({operationId, result.status, result.note, result.note.isEmpty() ? QByteArray() : LibrarySource::noteETag(result.note), result.reason});
    };
    const auto reject = [this, reply](Status status, const QString &why) {
        QTimer::singleShot(0, this, [reply, status, why]() {
            reply({status, {}, why});
        });
    };
    static const QRegularExpression revision(uR"(\A"[A-Za-z0-9_-]+"\z)"_s);
    if (!active || expectedLibrary != mutationLibraryId() || !active->supportsApiWrites())
        reject(Status::BackendUnavailable, tr("The selected library is unavailable."));
    else if (ifMatch.isNull())
        reject(Status::PreconditionRequired, tr("The note revision is required."));
    else if (!revision.match(QString::fromLatin1(ifMatch)).hasMatch() || !LibrarySource::validResourceId(id) || edits.isEmpty())
        reject(Status::InvalidRequest, tr("The note update or revision is invalid."));
    else {
        for (auto it = edits.cbegin(); it != edits.cend(); ++it) {
            if ((it.key() != u"title" && it.key() != u"body" && it.key() != u"parent_id") || it.value().typeId() != QMetaType::QString
                || (it.key() == u"parent_id" && !LibrarySource::validResourceId(it.value().toString()))) {
                reject(Status::InvalidRequest, tr("The note update is invalid."));
                return operationId;
            }
        }
        queueNoteWrite(expectedLibrary, {{}, id, {}, edits, ifMatch, true, std::move(authorize)}, reply);
    }
    return operationId;
}

void LibraryOperations::discardCreateDraft()
{
    if (active)
        active->discardCreateDraft();
}

QString LibraryOperations::unconfirmedNote() const
{
    return active ? active->unconfirmedNote() : QString();
}

bool LibraryOperations::editable(const QVariantMap &note) const
{
    return active && active->editable(note);
}
