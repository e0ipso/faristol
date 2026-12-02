#include "Library.h"
#include "Api.h"
#include <QDir>
#include <QFileInfo>

using namespace Qt::StringLiterals;

Library::Library(Api *service, QObject *parent)
    : QObject(parent)
    , service(service)
{
    attach(service);
    attach(&fixture);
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
}

void Library::activate(LibrarySource *source)
{
    if (active == source)
        return;
    active = source;
    Q_EMIT sourceChanged();
}

QString Library::source() const
{
    if (!active)
        return u"none"_s;
    return active == service ? u"service"_s : u"fixture"_s;
}

void Library::connectService(QString secret, int port, QString draftFolder, QString draftNote)
{
    service->connectLibrary(std::move(secret), port, std::move(draftFolder), std::move(draftNote));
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

void Library::closeLibrary()
{
    activate(nullptr);
}

QString Library::syncFolderProblem(const QString &path) const
{
    const QFileInfo folder(path);
    const auto shown = QDir::toNativeSeparators(path);
    if (path.isEmpty() || folder.isRelative())
        return tr("The stored sync folder is not a full path. Choose the Joplin sync folder again.");
    if (!folder.exists())
        return tr("Folio cannot find the sync folder %1. Connect its drive or choose the folder again.").arg(shown);
    if (!folder.isDir())
        return tr("%1 is not a folder. Choose the Joplin sync folder again.").arg(shown);
    if (!folder.isReadable() || !folder.isExecutable())
        return tr("Folio cannot read the sync folder %1. Check its permissions.").arg(shown);
    return {};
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
