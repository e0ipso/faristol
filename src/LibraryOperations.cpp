#include "LibraryOperations.h"
#include "LibrarySource.h"

using namespace Qt::StringLiterals;

LibraryOperations::LibraryOperations(const QString &indexDirectory, QObject *parent)
    : QObject(parent)
    , index(&noteModel, indexDirectory, this)
{
}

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
        notebookModel.upsertRows(folders);
        noteModel.upsertRows(notes);
        if (!removed.isEmpty()) {
            notebookModel.remove(removed);
            noteModel.remove(removed);
            index.remove(removed);
        }
    });
    connect(source, &LibrarySource::libraryListed, this, [this, source, indexName, remote]() {
        if (source != active)
            return;
        openIndex(source, indexName(), remote, noteModel.rows());
        Q_EMIT libraryListed();
    });
    connect(source, &LibrarySource::failed, this, &LibraryOperations::failed);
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
    // A saved note's row changes, or a new note's row comes first, before the window hears of it.
    connect(source, &LibrarySource::saved, this, [this, source, remote](const QVariantMap &note) {
        if (source != active)
            return;
        noteModel.upsert(note);
        recordNote(note);
        // The service searches its own copy, which the save changed (JOPL-0213).
        if (remote)
            index.notesEdited();
        Q_EMIT saved(note);
    });
    relay(source, &LibrarySource::saveConflict, &LibraryOperations::saveConflict);
}

void LibraryOperations::start(LibrarySource *source, RemoteSearch *remote, const QVariantList &folders, const QVariantList &notes)
{
    activate(source, remote);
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
    // The service searches on its own side, so Folio keeps no index or bodies of it (JOPL-0213).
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
    active = source;
    index.setRemote(remote);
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

void LibraryOperations::saveNote(const QString &folder, const QVariantMap &original, const QVariantMap &edits)
{
    if (active)
        active->saveNote(folder, original, edits);
    else
        Q_EMIT failed(tr("No library is open, so Folio cannot save this note."));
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
