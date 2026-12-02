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
        Q_EMIT libraryReady(folders, notes);
    });
    connect(source, &LibrarySource::failed, this, &Library::failed);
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
