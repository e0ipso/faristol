#include "Library.h"
#include "Api.h"
#include "SyncTarget.h"

using namespace Qt::StringLiterals;

Library::Library(Api *service, QObject *parent)
    : QObject(parent)
    , service(service)
{
    attach(service);
    attach(&fixture);
    attach(&folder);
}

template<typename... Args>
void Library::relay(LibrarySource *source, void (LibrarySource::*from)(Args...), void (Library::*to)(Args...))
{
    connect(source, from, this, [this, source, to](Args... args) {
        if (source == active)
            Q_EMIT(this->*to)(args...);
    });
}

void Library::attach(LibrarySource *source)
{
    connect(source, &LibrarySource::libraryReady, this, [this, source](const QVariantList &folders, const QVariantList &notes) {
        activate(source);
        // A reopened or reconnected library may now have the resources that failed to load. Its
        // source drops the answers to loads that started before, so those loads start again.
        loadingResources.clear();
        resources.removeIf([](const auto &entry) {
            return entry.value().value(u"state"_s) == u"failed"_s;
        });
        Q_EMIT libraryReady(folders, notes);
    });
    connect(source, &LibrarySource::failed, this, &Library::failed);
    connect(source, &LibrarySource::loadProgress, this, [this](bool loading, int loaded, int total) {
        const LoadProgress next{loading, loading ? loaded : 0, loading ? total : 0};
        if (next == load)
            return;
        load = next;
        Q_EMIT loadingChanged();
    });
    relay(source, &LibrarySource::searchBodiesReady, &Library::searchBodiesReady);
    relay(source, &LibrarySource::searchNotesReconciled, &Library::searchNotesReconciled);
    relay(source, &LibrarySource::searchLoadFinished, &Library::searchLoadFinished);
    relay(source, &LibrarySource::noteReady, &Library::noteReady);
    relay(source, &LibrarySource::noteOpenFailed, &Library::noteOpenFailed);
    relay(source, &LibrarySource::notePreviewReady, &Library::notePreviewReady);
    relay(source, &LibrarySource::notePreviewFailed, &Library::notePreviewFailed);
    relay(source, &LibrarySource::notebookResolved, &Library::notebookResolved);
    relay(source, &LibrarySource::saved, &Library::saved);
    relay(source, &LibrarySource::saveConflict, &Library::saveConflict);
    connect(source, &LibrarySource::resourceLoaded, this, [this, source](const QString &id, const QVariantMap &resource) {
        const auto mime = resource.value(u"mime"_s).toString();
        const auto title = resource.value(u"title"_s).toString();
        if (!mime.startsWith(u"image/"_s)) {
            settleResource(source, id, {{u"state"_s, u"failed"_s}, {u"title"_s, title}, {u"reason"_s, tr("This attachment is not an image.")}});
            return;
        }
        const auto data = resource.value(u"data"_s).toByteArray();
        const QString url = u"data:"_s + mime + u";base64,"_s + QString::fromLatin1(data.toBase64());
        settleResource(source, id, {{u"state"_s, u"ready"_s}, {u"title"_s, title}, {u"mime"_s, mime}, {u"source"_s, url}});
    });
    connect(source, &LibrarySource::resourceFailed, this, [this, source](const QString &id, const QString &title, const QString &reason) {
        settleResource(source, id, {{u"state"_s, u"failed"_s}, {u"title"_s, title}, {u"reason"_s, reason}});
    });
}

QString Library::resourceKey(const LibrarySource *source, const QString &id) const
{
    QString library;
    if (source == service)
        library = u"service:"_s + QString::number(service->connectedPort());
    else if (source == &folder)
        library = u"folder:"_s + syncFolder;
    else
        library = u"fixture:"_s;
    return library + u'/' + id.toLower();
}

void Library::settleResource(LibrarySource *source, const QString &id, const QVariantMap &entry)
{
    // A load for a library that has closed since then is dropped with its key.
    const auto key = resourceKey(source, id);
    if (!loadingResources.remove(key))
        return;
    resources.insert(key, entry);
    if (source == active)
        Q_EMIT resourceChanged(id);
}

QVariantMap Library::resource(const QString &id)
{
    if (!active)
        return {{u"state"_s, u"failed"_s}, {u"title"_s, QString()}, {u"reason"_s, tr("No library is open.")}};
    if (!LibrarySource::validResourceId(id))
        return {{u"state"_s, u"failed"_s}, {u"title"_s, QString()}, {u"reason"_s, tr("This link is not a Joplin resource.")}};
    const auto key = resourceKey(active, id);
    if (!resources.contains(key) && !loadingResources.contains(key)) {
        loadingResources.insert(key);
        // A source that answers at once settles the entry before this returns.
        active->loadResource(id);
    }
    return resources.value(key, {{u"state"_s, u"loading"_s}});
}

void Library::activate(LibrarySource *source)
{
    // Another library replaces the open sync folder.
    if (source && source != &folder) {
        folder.close();
        setSyncFolder({}, false);
    }
    if (active == source)
        return;
    active = source;
    Q_EMIT sourceChanged();
}

void Library::setSyncFolder(const QString &path, bool encrypted)
{
    if (syncFolder == path && syncFolderEncrypted == encrypted)
        return;
    const bool wasReadOnly = syncFolderReadOnly();
    syncFolder = path;
    syncFolderEncrypted = encrypted;
    if (wasReadOnly != syncFolderReadOnly())
        Q_EMIT syncFolderChanged();
}

bool Library::loading() const
{
    return load.loading;
}

int Library::loadedItems() const
{
    return load.loaded;
}

int Library::itemCount() const
{
    return load.total;
}

bool Library::syncFolderReadOnly() const
{
    return !syncFolder.isEmpty() && syncFolderEncrypted;
}

QString Library::source() const
{
    if (!active)
        return u"none"_s;
    if (active == &folder)
        return u"folder"_s;
    return active == service ? u"service"_s : u"fixture"_s;
}

void Library::connectService(QString secret, int port, QString draftFolder, QString draftNote)
{
    service->connectLibrary(std::move(secret), port, std::move(draftFolder), std::move(draftNote));
}

int Library::servicePort() const
{
    return service->connectedPort();
}

void Library::disconnectService()
{
    service->disconnectLibrary();
    if (active == service)
        activate(nullptr);
}

void Library::openFixture(const QVariantList &folders, const QVariantList &notes)
{
    fixture.open(folders, notes);
}

void Library::reopenFixture()
{
    fixture.reopen();
}

QString Library::openSyncFolder(const QString &path)
{
    const auto status = SyncTarget::inspect(path);
    activate(nullptr);
    folder.close();
    setSyncFolder(status.problem.isEmpty() ? path : QString(), status.encrypted);
    if (status.problem.isEmpty())
        folder.open(path, !status.encrypted);
    return status.problem;
}

void Library::loadNote(const QString &id, int requestId)
{
    if (active)
        active->loadNote(id, requestId);
    else
        Q_EMIT noteOpenFailed(requestId, tr("No library is open."));
}

void Library::previewNote(const QString &id, int requestId)
{
    if (active)
        active->previewNote(id, requestId);
    else
        Q_EMIT notePreviewFailed(requestId, tr("No library is open."));
}

void Library::loadNotebook(const QString &id, int requestId)
{
    if (active)
        active->loadNotebook(id, requestId);
    else
        Q_EMIT notebookResolved(requestId, {}, tr("No library is open."));
}

void Library::retrySearchLoad()
{
    if (active)
        active->retrySearchLoad();
}

void Library::saveNote(const QString &folder, const QVariantMap &original, const QVariantMap &edits)
{
    // The folder may have changed since it was opened, for example after a Joplin sync.
    if (!syncFolder.isEmpty()) {
        const auto problem = SyncTarget::writeProblem(syncFolder);
        if (!problem.isEmpty()) {
            Q_EMIT failed(problem);
            return;
        }
    }
    if (active)
        active->saveNote(folder, original, edits);
    else
        Q_EMIT failed(tr("No library is open, so Folio cannot save this note."));
}

void Library::discardCreateDraft()
{
    if (active)
        active->discardCreateDraft();
}

bool Library::editable(const QVariantMap &note) const
{
    return active && active->editable(note);
}
