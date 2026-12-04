#include "Library.h"
#include "Api.h"
#include "SyncTarget.h"
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLocale>
#include <QMimeDatabase>
#include <QPromise>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

using namespace Qt::StringLiterals;

Library::Library(Api *service, QObject *parent, const QString &indexDirectory)
    : QObject(parent)
    , service(service)
    , index(&allNotes, indexDirectory, this)
    , scratchDirectory(indexDirectory.isEmpty() ? ScratchpadSource::defaultDirectory() : QDir(indexDirectory).filePath(u"scratchpad"_s))
{
    attach(service);
    attach(&fixture);
    attach(&folder);
    const auto cacheRoot = indexDirectory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) : indexDirectory;
    folder.setCacheDirectory(cacheRoot.isEmpty() ? QString() : cacheRoot + u"/library"_s);
    previewLineRows.setNoteHeading(false);
}

Library::Library(const QString &directory, QObject *parent)
    : QObject(parent)
    , index(&allNotes, directory, this)
    , scratchSource(std::make_unique<ScratchpadSource>(directory))
{
    attach(scratchSource.get());
    previewLineRows.setNoteHeading(false);
}

Library *Library::scratchpad()
{
    if (scratchSource)
        return nullptr;
    if (!scratchLibrary)
        scratchLibrary.reset(new Library(scratchDirectory, this));
    return scratchLibrary.get();
}

QString Library::openScratchpad()
{
    if (!scratchSource)
        return tr("Scratchpad is unavailable.");
    resources.clear();
    return scratchSource->open();
}

QString Library::deleteScratchNote(const QVariantMap &note)
{
    return scratchSource ? scratchSource->deleteNote(note) : tr("This note is not in Scratchpad.");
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
        start(source, folders, notes);
        // The index opens before the source reads its bodies, so the source can skip the
        // unchanged ones.
        openIndex(source, notes);
        Q_EMIT libraryReady(folders, notes);
        Q_EMIT libraryListed();
    });
    // A library that arrives in parts shows its first rows at once (JOPL-0211, JOPL-0213). Its
    // index opens once every row is listed, so it never drops the notes that are still to come.
    connect(source, &LibrarySource::libraryStarted, this, [this, source](const QVariantList &folders, const QVariantList &notes) {
        start(source, folders, notes);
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
    connect(source, &LibrarySource::libraryListed, this, [this, source]() {
        if (source != active)
            return;
        openIndex(source, noteModel.rows());
        Q_EMIT libraryListed();
    });
    connect(source, &LibrarySource::failed, this, &Library::failed);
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
    connect(source, &LibrarySource::searchLoadFinished, this, [this, source](bool complete) {
        if (source != active)
            return;
        if (source == service) {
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
    relay(source, &LibrarySource::noteReady, &Library::noteReady);
    relay(source, &LibrarySource::noteOpenFailed, &Library::noteOpenFailed);
    relay(source, &LibrarySource::notePreviewReady, &Library::notePreviewReady);
    relay(source, &LibrarySource::notePreviewFailed, &Library::notePreviewFailed);
    relay(source, &LibrarySource::notebookResolved, &Library::notebookResolved);
    // A saved note's row changes, or a new note's row comes first, before the window hears of it.
    connect(source, &LibrarySource::saved, this, [this, source](const QVariantMap &note) {
        if (source != active)
            return;
        noteModel.upsert(note);
        recordNote(note);
        // The service searches its own copy, which the save changed (JOPL-0213).
        if (source == service)
            index.notesEdited();
        Q_EMIT saved(note);
    });
    relay(source, &LibrarySource::saveConflict, &Library::saveConflict);
    connect(source, &LibrarySource::resourceLoaded, this, [this, source](const QString &id, const QVariantMap &resource) {
        // A load for a library that has closed since then writes no copy.
        const bool temporary = resource.value(u"temporary"_s).toBool();
        if (!loadingResources.contains(resourceKey(source, id))) {
            if (temporary)
                QFile::remove(resource.value(u"file"_s).toString());
        } else if (source == scratchSource.get() && resource.contains(u"file"_s)) {
            settleResource(source,
                           id,
                           attachmentEntry(resource.value(u"file"_s).toString(), resource.value(u"title"_s).toString(), resource.value(u"mime"_s).toString()));
        } else if (resource.contains(u"file"_s)) {
            copyAttachment(source, id, resource);
        } else {
            auto ready = readyResource(id, resource);
            if (source == scratchSource.get() && resource.contains(u"original"_s))
                ready.insert(u"copy"_s, QUrl::fromLocalFile(resource.value(u"original"_s).toString()).toString());
            settleResource(source, id, ready);
        }
    });
    // An answer reaches QML only from the source that took the request, while it is still active.
    connect(source, &LibrarySource::resourceCreated, this, [this, source](int requestId, QVariantMap resource) {
        if (attaching.value(requestId) != source)
            return;
        attaching.remove(requestId);
        storedResources.insert(resourceKey(source, resource.value(u"id"_s).toString()));
        Q_EMIT resourceCreated(requestId, resource);
    });
    connect(source, &LibrarySource::resourceCreateFailed, this, [this, source](int requestId, const QString &reason) {
        if (attaching.value(requestId) != source)
            return;
        attaching.remove(requestId);
        Q_EMIT resourceCreateFailed(requestId, reason);
    });
    relay(source, &LibrarySource::resourceDeleted, &Library::resourceDeleted);
    connect(source, &LibrarySource::resourceFailed, this, [this, source](const QString &id, const QString &title, const QString &reason) {
        settleResource(source, id, {{u"state"_s, u"failed"_s}, {u"title"_s, title}, {u"reason"_s, reason}});
    });
}

void Library::start(LibrarySource *source, const QVariantList &folders, const QVariantList &notes)
{
    activate(source);
    // A reopened or reconnected library may now have the resources that failed to load. Its
    // source drops the answers to loads that started before, so those loads start again.
    loadingResources.clear();
    resources.removeIf([](const auto &entry) {
        return entry.value().value(u"state"_s) == u"failed"_s;
    });
    notebookModel.reset(folders);
    noteModel.reset(notes);
    // The service keeps no index (JOPL-0213), so an earlier library's index takes none of its notes.
    if (source == service)
        index.close();
}

void Library::reconcileNotes(const QVariantList &updated, const QStringList &removed)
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

void Library::openIndex(LibrarySource *source, const QVariantList &notes)
{
    // The service searches on its own side, so Folio keeps no index or bodies of it (JOPL-0213).
    if (source == service) {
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
    source->setIndexedStamps(index.open(indexName(source), ids));
}

QString Library::indexName(const LibrarySource *source) const
{
    if (source == scratchSource.get())
        return u"scratchpad-search"_s;
    if (source == service)
        return u"service-"_s + QString::number(service->connectedPort());
    if (source == &folder) {
        const auto path = QFileInfo(syncFolder).canonicalFilePath();
        return u"folder-"_s + QString::fromLatin1(QCryptographicHash::hash((path.isEmpty() ? syncFolder : path).toUtf8(), QCryptographicHash::Sha1).toHex());
    }
    return u"fixture"_s;
}

QVariantMap Library::indexEntry(const QVariantMap &note)
{
    const auto body = note.value(u"body"_s);
    if (body.typeId() != QMetaType::QString || note.value(u"deleted_time"_s).toLongLong())
        return {};
    return {{u"id"_s, note.value(u"id"_s)},
            {u"title"_s, note.value(u"title"_s)},
            {u"body"_s, body},
            {u"markup_language"_s, note.value(u"markup_language"_s, 1)}};
}

void Library::indexBodies(const QVariantMap &bodies)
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

void Library::recordNote(const QVariantMap &note)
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

void Library::updateNoteSummary(const QVariantMap &note)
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

void Library::addNotebook(const QVariantMap &notebook)
{
    if (!notebookModel.has(notebook.value(u"id"_s).toString()))
        notebookModel.upsert(notebook, LibraryModel::Place::Last);
}

LibraryModel *Library::notes()
{
    return &noteModel;
}

LibraryModel *Library::notebooks()
{
    return &notebookModel;
}

LibraryRows *Library::noteRows()
{
    return &allNotes;
}

LibraryRows *Library::notebookRows()
{
    return &allNotebooks;
}

LibraryRows *Library::shelfRows()
{
    return &shelf;
}

LibraryRows *Library::contentRows()
{
    return &contents;
}

SidebarRows *Library::sidebarRows()
{
    return &sidebar;
}

ShelfRows *Library::shelfLines()
{
    return &shelfLineRows;
}

ShelfRows *Library::previewLines()
{
    return &previewLineRows;
}

SearchIndex *Library::searchIndex()
{
    return &index;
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

QVariantMap Library::readyResource(const QString &id, const QVariantMap &resource)
{
    const auto mime = resource.value(u"mime"_s).toString();
    const auto title = resource.value(u"title"_s).toString();
    const auto data = resource.value(u"data"_s).toByteArray();
    if (LibrarySource::readsIntoMemory(mime)) {
        // An image that Folio cannot decode shows as a card, so it has the details of one too (JOPL-0190).
        QVariantMap entry = fileDetails(mime, data.size());
        entry.insert({{u"state"_s, u"ready"_s},
                      {u"kind"_s, u"image"_s},
                      {u"title"_s, title},
                      {u"mime"_s, mime},
                      {u"source"_s, QString(u"data:"_s + mime + u";base64,"_s + QString::fromLatin1(data.toBase64()))}});
        return entry;
    }
    const auto path = writeCopy(id, title, mime, data);
    return path.isEmpty() ? copyFailure(title) : attachmentEntry(path, title, mime);
}

QString Library::writeCopy(const QString &id, const QString &title, const QString &mime, const QByteArray &data)
{
    const auto path = attachmentPath(id, title, mime);
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(data) != data.size() || !file.flush()) {
        file.remove();
        return {};
    }
    file.close();
    return path;
}

QVariantMap Library::fileDetails(const QString &mime, qint64 size)
{
    const auto type = QMimeDatabase().mimeTypeForName(mime);
    return {{u"type"_s, type.isValid() && !type.comment().isEmpty() ? type.comment() : mime},
            {u"icon"_s, type.isValid() ? type.iconName() : u"application-octet-stream"_s},
            {u"size"_s, size},
            {u"sizeText"_s, QLocale().formattedDataSize(size)}};
}

QVariantMap Library::copyFailure(const QString &title)
{
    return {{u"state"_s, u"failed"_s}, {u"title"_s, title}, {u"reason"_s, tr("Folio cannot make a copy of this attachment to show it.")}};
}

QVariantMap Library::attachmentEntry(const QString &path, const QString &title, const QString &mime)
{
    // The copy is for viewing: Folio never reads it back into the library.
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::ReadUser);
    QVariantMap entry = fileDetails(mime, QFileInfo(path).size());
    entry.insert({{u"state"_s, u"ready"_s},
                  {u"kind"_s, mime.startsWith(u"video/"_s) ? u"video"_s : u"file"_s},
                  {u"title"_s, title.isEmpty() ? QFileInfo(path).fileName() : title},
                  {u"mime"_s, mime},
                  {u"source"_s, QUrl::fromLocalFile(path).toString()}});
    return entry;
}

void Library::copyAttachment(LibrarySource *source, const QString &id, const QVariantMap &resource)
{
    const auto title = resource.value(u"title"_s).toString();
    const auto mime = resource.value(u"mime"_s).toString();
    const auto from = resource.value(u"file"_s).toString();
    const bool temporary = resource.value(u"temporary"_s).toBool();
    const auto path = attachmentPath(id, title, mime);
    if (path.isEmpty()) {
        if (temporary)
            QFile::remove(from);
        settleResource(source, id, copyFailure(title));
        return;
    }
    // A large file takes a while to copy, so the copy runs on a worker thread (JOPL-0184). The
    // worker gets only the paths and the promise, never this object.
    auto promise = std::make_shared<QPromise<bool>>();
    promise->start();
    auto *watcher = new QFutureWatcher<bool>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, source, id, title, mime, path]() {
        watcher->deleteLater();
        settleResource(source, id, watcher->result() ? attachmentEntry(path, title, mime) : copyFailure(title));
    });
    watcher->setFuture(promise->future());
    QThreadPool::globalInstance()->start([promise, from, path, temporary]() {
        // A source's own download moves into place when it can; a sync folder file is copied and
        // stays as it is. Both stream through the file system, not through memory.
        bool copied = (temporary && QFile::rename(from, path)) || QFile::copy(from, path);
        if (!copied)
            QFile::remove(path);
        if (temporary)
            QFile::remove(from);
        if (QFileInfo(path).size() > LibrarySource::maxAttachmentSize) {
            QFile::remove(path);
            copied = false;
        }
        promise->addResult(copied);
        promise->finish();
    });
}

QString Library::attachmentPath(const QString &id, const QString &title, const QString &mime)
{
    if (!attachmentDir) {
        attachmentDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + u"/joplin-folio-attachments-XXXXXX"_s);
        if (!attachmentDir->isValid()) {
            attachmentDir.reset();
            return {};
        }
    }
    // The title comes from the library, so only its last path part is a name. Characters that
    // desktop file systems refuse, and names that start with a dot, fall back to the ID.
    static const QRegularExpression unsafe(u"[\\x00-\\x1f/\\\\:*?\"<>|]"_s);
    auto name = QFileInfo(title).fileName().remove(unsafe).trimmed().left(120);
    if (name.isEmpty() || name.startsWith(u'.'))
        name = id.toLower();
    const auto suffix = QMimeDatabase().mimeTypeForName(mime).preferredSuffix();
    if (QFileInfo(name).suffix().isEmpty() && !suffix.isEmpty())
        name += u'.' + suffix;
    // A numbered folder for each copy keeps two attachments with the same name apart.
    const QDir folder(attachmentDir->path());
    const auto number = QString::number(++attachmentCount);
    if (!folder.mkdir(number))
        return {};
    return folder.filePath(number + u'/' + name);
}

bool Library::openResource(const QString &id)
{
    if (!active || !LibrarySource::validResourceId(id))
        return false;
    const auto key = resourceKey(active, id);
    auto entry = resources.value(key);
    if (entry.value(u"state"_s) != u"ready"_s)
        return false;
    if (entry.value(u"kind"_s) == u"image"_s && !entry.contains(u"copy"_s)) {
        // An image is held as a data URL. Its first Open writes the session copy (JOPL-0190).
        const auto source = entry.value(u"source"_s).toString();
        const auto comma = source.indexOf(u',');
        const auto data = QByteArray::fromBase64(QStringView(source).mid(comma + 1).toLatin1());
        const auto path = comma < 0 ? QString() : writeCopy(id, entry.value(u"title"_s).toString(), entry.value(u"mime"_s).toString(), data);
        if (path.isEmpty())
            return false;
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::ReadUser);
        entry.insert(u"copy"_s, QUrl::fromLocalFile(path).toString());
        resources.insert(key, entry);
    }
    const QUrl url(entry.value(entry.contains(u"copy"_s) ? u"copy"_s : u"source"_s).toString());
    return url.isLocalFile() && (active != scratchSource.get() || QFileInfo::exists(url.toLocalFile())) && QDesktopServices::openUrl(url);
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
    // The service searches on its own side; every other library searches its index (JOPL-0213).
    index.setRemote(source && source == service ? service : nullptr);
    // With no library open, no rows show. A library that becomes active sets its rows next.
    if (!source) {
        index.close();
        notebookModel.reset({});
        noteModel.reset({});
        // With no library open, nothing loads (JOPL-0236).
        if (load != LoadProgress{}) {
            load = {};
            Q_EMIT loadingChanged();
        }
    }
    // A file stored in the previous library has no place in a note of this one.
    const auto unanswered = attaching.keys();
    attaching.clear();
    for (const int requestId : unanswered)
        refuseAttach(requestId, tr("The library changed before the file was attached."));
    Q_EMIT sourceChanged();
}

void Library::refuseAttach(int requestId, const QString &reason)
{
    QTimer::singleShot(0, this, [this, requestId, reason]() {
        Q_EMIT resourceCreateFailed(requestId, reason);
    });
}

void Library::attachFile(const QUrl &file, int requestId)
{
    if (!active) {
        refuseAttach(requestId, tr("No library is open, so Folio cannot attach this file."));
        return;
    }
    if (syncFolderReadOnly()) {
        refuseAttach(requestId, tr("This sync folder uses end-to-end encryption, so Folio cannot add attachments to it. Attach the file in Joplin Desktop."));
        return;
    }
    // The folder may have changed since it was opened, for example after a Joplin sync.
    if (!syncFolder.isEmpty()) {
        if (const auto problem = SyncTarget::writeProblem(syncFolder); !problem.isEmpty()) {
            refuseAttach(requestId, problem);
            return;
        }
    }
    const QFileInfo info(file.isLocalFile() ? file.toLocalFile() : QString());
    const auto name = info.fileName();
    if (!file.isLocalFile() || !info.isFile()) {
        refuseAttach(requestId, tr("Folio can attach only files from this computer, not folders or web links."));
        return;
    }
    if (info.size() > LibrarySource::maxResourceSize) {
        refuseAttach(requestId, tr("“%1” is larger than 32 MB, so Folio cannot attach it. Attach it in Joplin Desktop.").arg(name));
        return;
    }
    QFile input(info.absoluteFilePath());
    const auto data = input.open(QIODevice::ReadOnly) ? input.read(LibrarySource::maxResourceSize + 1) : QByteArray();
    if (input.error() != QFileDevice::NoError || data.size() != info.size()) {
        refuseAttach(requestId, tr("Folio could not read “%1”.").arg(name));
        return;
    }
    const auto mime = QMimeDatabase().mimeTypeForFileNameAndData(name, data);
    attaching.insert(requestId, active);
    active->createResource(data, {{u"title"_s, name}, {u"mime"_s, mime.name()}, {u"extension"_s, info.suffix().toLower()}}, requestId);
}

void Library::deleteUnlinkedResource(const QString &id)
{
    deleteResource(id, {}, active && storedResources.remove(resourceKey(active, id)));
}

void Library::deletePendingResource(const QString &id, const QString &note)
{
    // QML keeps the IDs of failed deletes per library, so they are not in storedResources.
    if (active)
        storedResources.remove(resourceKey(active, id));
    // A note ID that is not an item ID cannot be checked, so the resource stays.
    deleteResource(id, note, active && (note.isEmpty() || LibrarySource::validResourceId(note)));
}

void Library::deleteResource(const QString &id, const QString &earlierNote, bool allowed)
{
    // The sync folder may have changed since it was opened, as before an attach.
    if (!allowed || syncFolderReadOnly() || (!syncFolder.isEmpty() && !SyncTarget::writeProblem(syncFolder).isEmpty())) {
        QTimer::singleShot(0, this, [this, id]() {
            Q_EMIT resourceDeleted(id, false);
        });
        return;
    }
    active->deleteUnlinkedResource(id, earlierNote);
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
    if (active == scratchSource.get())
        return u"scratchpad"_s;
    if (active == &folder)
        return u"folder"_s;
    return active == service ? u"service"_s : u"fixture"_s;
}

void Library::close()
{
    activate(nullptr);
    folder.close();
    setSyncFolder({}, false);
}

void Library::connectService(QString secret, int port, QString draftFolder, QString draftNote)
{
    if (service)
        service->connectLibrary(std::move(secret), port, std::move(draftFolder), std::move(draftNote));
}

int Library::servicePort() const
{
    return service ? service->connectedPort() : 0;
}

void Library::disconnectService()
{
    if (!service)
        return;
    service->disconnectLibrary();
    if (active == service)
        activate(nullptr);
}

void Library::openFixture(const QVariantList &folders, const QVariantList &notes)
{
    fixture.open(folders, notes);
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

QString Library::unconfirmedNote() const
{
    return active ? active->unconfirmedNote() : QString();
}

bool Library::editable(const QVariantMap &note) const
{
    return active && active->editable(note);
}
