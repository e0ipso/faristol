#include "Library.h"
#include "Api.h"
#include "SyncTarget.h"
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QImageReader>
#include <QLocale>
#include <QMimeDatabase>
#include <QPromise>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <utility>

#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#endif

#ifdef Q_OS_MACOS
#include <QProcess>
#endif

#ifdef Q_OS_LINUX
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

using namespace Qt::StringLiterals;

namespace
{
// The search index name of a Joplin Server account. One index for each account; the identity names
// no URL or email.
QString serverIndexName(const QByteArray &identity)
{
    return u"server-"_s + QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha1).toHex());
}

const auto attachmentDirectoryPrefix = u"faristol-attachments-"_s;

QString coverStorage(const QString &directory)
{
    const auto root = directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) : directory;
    return root.isEmpty() ? QString() : QDir(root).filePath(u"notebook-covers"_s);
}

#ifdef Q_OS_LINUX
QString flatpakAttachmentCache()
{
    const auto cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    return cache.isEmpty() ? QString() : QDir(cache).filePath(u"portal-attachments"_s);
}

bool lockDirectory(const QString &path, QFile &file, int operation)
{
    const auto name = QFile::encodeName(QDir(path).filePath(u".lock"_s));
    const int fd = open(name.constData(), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    int result;
    do {
        result = flock(fd, operation);
    } while (result == -1 && errno == EINTR);
    if (result == 0 && file.open(fd, QIODevice::ReadWrite, QFileDevice::AutoCloseHandle))
        return true;
    close(fd);
    return false;
}

void cleanFlatpakAttachmentCache()
{
    const auto path = flatpakAttachmentCache();
    // Serialize the scan with creation so a new session directory is locked before we see it.
    QFile cacheLock;
    if (path.isEmpty() || !lockDirectory(path, cacheLock, LOCK_EX))
        return;
    const QDir cache(path);
    for (const auto &name : cache.entryList({attachmentDirectoryPrefix + u"??????"_s}, QDir::Dirs | QDir::NoSymLinks)) {
        const auto session = cache.filePath(name);
        QFile sessionLock;
        // The kernel releases this lock when its owner exits, including after a crash.
        if (lockDirectory(session, sessionLock, LOCK_EX | LOCK_NB)) {
            sessionLock.close();
            QDir(session).removeRecursively();
        }
    }
}
#endif

#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
const auto documentPortalService = u"org.freedesktop.portal.Documents"_s;
const auto documentPortalPath = u"/org/freedesktop/portal/documents"_s;
const auto fileTransferInterface = u"org.freedesktop.portal.FileTransfer"_s;
// The call blocks the GUI thread while a drop is handled, so a portal that hangs must not hold the
// window for long.
constexpr int fileTransferTimeoutMs = 3000;
#endif

// The default DroppedFileResolver (issue #43): the paths that the FileTransfer portal gives for
// the drag `key`. None when the portal is missing, refuses the key or does not answer in time, and
// on a build without D-Bus.
QStringList retrieveTransferredFiles(const QString &key)
{
#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return {};
    auto retrieve = QDBusMessage::createMethodCall(documentPortalService, documentPortalPath, fileTransferInterface, u"RetrieveFiles"_s);
    retrieve << key << QVariant::fromValue(QVariantMap());
    const auto reply = bus.call(retrieve, QDBus::Block, fileTransferTimeoutMs);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != u"as"_s)
        return {};
    return reply.arguments().constFirst().toStringList();
#else
    Q_UNUSED(key)
    return {};
#endif
}

#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
const auto desktopPortalService = u"org.freedesktop.portal.Desktop"_s;
const auto desktopPortalPath = u"/org/freedesktop/portal/desktop"_s;
const auto openUriInterface = u"org.freedesktop.portal.OpenURI"_s;
const auto fileManagerService = u"org.freedesktop.FileManager1"_s;
const auto fileManagerPath = u"/org/freedesktop/FileManager1"_s;
// Show in File Manager blocks the GUI thread too, so a service that hangs must not hold the window
// for long.
constexpr int fileManagerTimeoutMs = 3000;

// Asks the OpenURI portal to open the folder of the file `path`. In the Flatpak sandbox a document
// portal path does not exist on the host, so the portal gets a file descriptor instead of a path.
bool openPortalDirectory(const QDBusConnection &bus, const QString &path)
{
    if (!bus.connectionCapabilities().testFlag(QDBusConnection::UnixFileDescriptorPassing))
        return false;
    const int fd = open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    // The descriptor object keeps its own duplicate of fd.
    const QDBusUnixFileDescriptor descriptor(fd);
    close(fd);
    auto request = QDBusMessage::createMethodCall(desktopPortalService, desktopPortalPath, openUriInterface, u"OpenDirectory"_s);
    request << QString() << QVariant::fromValue(descriptor) << QVariant::fromValue(QVariantMap());
    return bus.call(request, QDBus::Block, fileManagerTimeoutMs).type() == QDBusMessage::ReplyMessage;
}

// Asks the FileManager1 service to show the folder of the file `path` with the file selected.
bool showFileManagerItem(const QDBusConnection &bus, const QString &path)
{
    auto request = QDBusMessage::createMethodCall(fileManagerService, fileManagerPath, fileManagerService, u"ShowItems"_s);
    request << QStringList{QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)} << QString();
    return bus.call(request, QDBus::Block, fileManagerTimeoutMs).type() == QDBusMessage::ReplyMessage;
}
#endif

// The default FileManagerOpener: shows the file `path` in the desktop's file manager. When the
// D-Bus call fails, and on systems with no route that selects a file, it opens the file's folder
// with the default application.
bool openInFileManager(const QString &path)
{
#ifdef Q_OS_MACOS
    return QProcess::startDetached(u"/usr/bin/open"_s, {u"-R"_s, path});
#else
#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
    const auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        const bool sandboxed = !qEnvironmentVariableIsEmpty("FLATPAK_ID");
        if (sandboxed ? openPortalDirectory(bus, path) : showFileManagerItem(bus, path))
            return true;
    }
#endif
    return QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
}

// The drag's text names the transfer. Some drag sources end it with a NUL.
QString transferKey(QString text)
{
    while (text.endsWith(QChar(u'\0')))
        text.chop(1);
    return text.trimmed();
}

// Only an absolute path from the resolver names a dropped file. Qt reads a path that starts with
// ':' from its resources, which no drop names.
bool droppedFilePath(const QString &path)
{
    return QDir::isAbsolutePath(path) && !path.startsWith(u':');
}

// QML compares library.sourceKind with LibrarySource.Folder and the other kinds. Every program
// that links Library registers them before it loads QML; QML imports them from this module.
void registerSourceKinds()
{
    qmlRegisterUncreatableMetaObject(LibrarySource::staticMetaObject,
                                     "com.canpicasoft.faristol.library",
                                     1,
                                     0,
                                     "LibrarySource",
                                     u"LibrarySource gives QML the source kinds only."_s);
}
}

Q_COREAPP_STARTUP_FUNCTION(registerSourceKinds)

Library::Library(Api *service, QObject *parent, const QString &indexDirectory)
    : LibraryOperations(indexDirectory, parent)
    , service(service)
    , scratchDirectory(indexDirectory.isEmpty() ? ScratchpadSource::defaultDirectory() : QDir(indexDirectory).filePath(u"scratchpad"_s))
    , coverDirectory(coverStorage(indexDirectory))
{
#ifdef Q_OS_LINUX
    if (!qEnvironmentVariableIsEmpty("FLATPAK_ID"))
        cleanFlatpakAttachmentCache();
#endif
    connectPresentation();
    if (service)
        attach(service, service);
    attach(&fixture);
    attach(&folder);
    attach(&server);
    connect(&folder, &SyncFolderSource::encryptionChanged, this, [this](bool encrypted) {
        setSyncFolder(syncFolder, encrypted);
    });
    connect(&server, &JoplinServerSource::connectionFailed, this, [this](LibrarySource::WriteStatus status, const QString &reason) {
        Q_EMIT serverConnectionFailed(status, reason, server.passwordRequired());
    });
    connect(&server, &JoplinServerSource::offlineChanged, this, &Library::serverOfflineChanged);
    connect(&server, &JoplinServerSource::signedIn, this, &Library::serverSignedIn);
    const auto cacheRoot = indexDirectory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) : indexDirectory;
    folder.setCacheDirectory(cacheRoot.isEmpty() ? QString() : cacheRoot + u"/library"_s);
    server.setCacheDirectory(cacheRoot.isEmpty() ? QString() : cacheRoot + u"/joplin-server"_s);
    previewLineRows.setNoteHeading(false);
}

Library::Library(const QString &directory, QObject *parent)
    : LibraryOperations(directory, parent)
    , scratchSource(std::make_unique<ScratchpadSource>(directory))
{
    connectPresentation();
    attach(scratchSource.get());
    previewLineRows.setNoteHeading(false);
}

Library *Library::scratchpad()
{
    if (scratchSource)
        return nullptr;
    if (!scratchLibrary) {
        scratchLibrary.reset(new Library(scratchDirectory, this));
        // Show in File Manager uses the same opener for Scratchpad notes.
        scratchLibrary->setFileManagerOpener(fileManagerOpener);
    }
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

QStringList Library::importedCovers() const
{
    if (coverDirectory.isEmpty())
        return {};
    const QDir directory(coverDirectory);
    QStringList covers;
    for (const auto &name : directory.entryList({u"*.png"_s}, QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Time)) {
        const QString id = u"image:"_s + QFileInfo(name).completeBaseName();
        if (!coverImageUrl(id).isEmpty())
            covers.append(id);
    }
    return covers;
}

QString Library::coverImagePath(const QString &id) const
{
    if (!id.startsWith(u"image:") || coverDirectory.isEmpty())
        return {};
    const auto name = id.mid(6);
    const auto uuid = QUuid::fromString(name);
    if (uuid.isNull() || name != uuid.toString(QUuid::WithoutBraces))
        return {};
    const QFileInfo file(QDir(coverDirectory).filePath(name + u".png"_s));
    return file.isFile() && !file.isSymLink() ? file.absoluteFilePath() : QString();
}

QUrl Library::coverImageUrl(const QString &id) const
{
    const auto path = coverImagePath(id);
    return path.isEmpty() ? QUrl() : QUrl::fromLocalFile(path);
}

QString Library::removeCoverImage(const QString &id)
{
    const auto path = coverImagePath(id);
    if (path.isEmpty())
        return tr("This cover image is not in Faristol's cover folder.");
    if (!QFile::remove(path))
        return tr("Faristol could not remove the cover image.");
    return {};
}

QVariantMap Library::importCoverImage(const QUrl &file)
{
    const auto failure = [](const QString &message) {
        return QVariantMap{{u"error"_s, message}};
    };
    if (!file.isLocalFile())
        return failure(tr("Choose an image file from this computer."));
    QImageReader reader(file.toLocalFile());
    reader.setDecideFormatFromContent(true);
    const auto format = reader.format();
    if (format != "png" && format != "jpeg" && format != "webp")
        return failure(tr("Choose a PNG, JPEG, or WebP image."));
    const auto size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > 64'000'000)
        return failure(tr("The cover image is invalid or too large."));
    constexpr int maxCoverDimension = 1600;
    if (size.width() > maxCoverDimension || size.height() > maxCoverDimension)
        reader.setScaledSize(size.scaled(maxCoverDimension, maxCoverDimension, Qt::KeepAspectRatio));
    reader.setAutoTransform(true);
    const auto image = reader.read();
    if (image.isNull())
        return failure(tr("Faristol could not read this cover image."));
    if (coverDirectory.isEmpty() || !QDir().mkpath(coverDirectory))
        return failure(tr("Faristol could not create the cover folder."));
    const auto name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSaveFile output(QDir(coverDirectory).filePath(name + u".png"_s));
    if (!output.open(QIODevice::WriteOnly) || !image.save(&output, "PNG") || !output.commit())
        return failure(tr("Faristol could not save the cover image."));
    const QString id = u"image:"_s + name;
    return {{u"id"_s, id}};
}

QList<QUrl> Library::resolveDroppedFiles(const QList<QUrl> &urls, const QString &key) const
{
    const auto transfer = transferKey(key);
    if (transfer.isEmpty())
        return urls;
    // A native drop also carries the key; its host paths exist and stay. In the Flatpak sandbox a
    // host path can name a different file of the sandbox, such as one in /usr, so the portal decides.
    const auto readable = std::all_of(urls.cbegin(), urls.cend(), [](const QUrl &url) {
        return !url.isLocalFile() || QFileInfo::exists(url.toLocalFile());
    });
    if (readable && qEnvironmentVariableIsEmpty("FLATPAK_ID"))
        return urls;
    const auto paths = droppedFileResolver ? droppedFileResolver(transfer) : retrieveTransferredFiles(transfer);
    QList<QUrl> files;
    for (const auto &path : paths) {
        if (droppedFilePath(path))
            files.append(QUrl::fromLocalFile(path));
    }
    return files.isEmpty() ? urls : files;
}

void Library::setDroppedFileResolver(DroppedFileResolver resolver)
{
    droppedFileResolver = std::move(resolver);
}

void Library::connectPresentation()
{
    searchIndex()->setNoteOrder([this](int row) {
        return allNotes.mapToSource(allNotes.index(row, 0)).row();
    });
    connect(&allNotes, &LibraryRows::revisionChanged, searchIndex(), &SearchIndex::noteRowsChanged);
    connect(this, &LibraryOperations::sourceChanged, this, &Library::canTrashChanged);
    connect(this, &Library::syncFolderChanged, this, &Library::canTrashChanged);
    connect(this, &LibraryOperations::sourceChanged, this, &Library::capabilitiesChanged);
    connect(this, &LibraryOperations::sourceChanged, this, [this]() {
        // A file stored in the previous library has no place in a note of this one.
        const auto unanswered = attaching.keys();
        attaching.clear();
        for (const int requestId : unanswered)
            refuseAttach(requestId, tr("The library changed before the file was attached."));
    });
}

void Library::attach(LibrarySource *source, RemoteSearch *remote)
{
    const auto prepare = [this, source]() {
        // Another library replaces the open sync folder or server account.
        if (source != &folder) {
            folder.close();
            setSyncFolder({}, false);
        }
        if (source != &server)
            server.close();
        // A reopened library may now have resources that failed to load.
        loadingResources.clear();
        resources.removeIf([](const auto &entry) {
            return entry.value().value(u"state"_s) == u"failed"_s;
        });
    };
    connect(source, &LibrarySource::libraryReady, this, prepare);
    connect(source, &LibrarySource::libraryStarted, this, prepare);
    attachSource(
        source,
        [this, source]() {
            return indexName(source);
        },
        remote);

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
    connect(source, &LibrarySource::resourceCreated, this, [this, source](int requestId, const QVariantMap &resource) {
        finishResourceCreate(source, requestId, resource, {});
    });
    connect(source, &LibrarySource::resourceCreateFailed, this, [this, source](int requestId, const QString &reason) {
        finishResourceCreate(source, requestId, {}, reason);
    });
    connect(source, &LibrarySource::resourceDeleted, this, [this, source](const QString &id, bool deleted) {
        if (!resourceMutation || resourceMutation->source != source || resourceMutation->deletion != id)
            return;
        const auto result = std::exchange(resourceMutation, std::nullopt);
        if (result->library == mutationLibraryId())
            Q_EMIT resourceDeleted(id, deleted);
        result->settled();
    });
    connect(source, &LibrarySource::resourceFailed, this, [this, source](const QString &id, const QString &title, const QString &reason) {
        settleResource(source, id, {{u"state"_s, u"failed"_s}, {u"title"_s, title}, {u"reason"_s, reason}});
    });
}

void Library::finishResourceCreate(LibrarySource *source, int requestId, const QVariantMap &resource, const QString &reason)
{
    if (!resourceMutation || resourceMutation->source != source || resourceMutation->attachment != requestId)
        return;
    const auto result = std::exchange(resourceMutation, std::nullopt);
    if (attaching.remove(requestId)) {
        if (result->library != mutationLibraryId()) {
            refuseAttach(requestId, tr("The library changed before the file was attached."));
        } else if (resource.isEmpty()) {
            Q_EMIT resourceCreateFailed(requestId, reason);
        } else {
            storedResources.insert(resourceKey(source, resource.value(u"id"_s).toString()));
            Q_EMIT resourceCreated(requestId, resource);
        }
    }
    result->settled();
}

QString Library::indexName(const LibrarySource *source) const
{
    // These names are the index files in the index directory, not source identities.
    switch (source->kind()) {
    case LibrarySource::Kind::Scratchpad:
        return u"scratchpad-search"_s;
    case LibrarySource::Kind::Folder: {
        const auto path = QFileInfo(syncFolder).canonicalFilePath();
        return u"folder-"_s + QString::fromLatin1(QCryptographicHash::hash((path.isEmpty() ? syncFolder : path).toUtf8(), QCryptographicHash::Sha1).toHex());
    }
    case LibrarySource::Kind::Server:
        return serverIndexName(source->mutationIdentity());
    case LibrarySource::Kind::Fixture:
        return u"fixture"_s;
    case LibrarySource::Kind::None:
    case LibrarySource::Kind::Service:
        break;
    }
    // The service searches on its own side, so it keeps no index (JOPL-0213).
    return {};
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

QString Library::resourceKey(const LibrarySource *source, const QString &id) const
{
    QString library;
    switch (source->kind()) {
    case LibrarySource::Kind::Service:
        library = u"service:"_s + QString::number(service->connectedPort());
        break;
    case LibrarySource::Kind::Folder:
        library = u"folder:"_s + syncFolder;
        break;
    case LibrarySource::Kind::Server:
        library = QString::fromLatin1(source->mutationIdentity());
        break;
    default:
        // The fixture and Scratchpad have one library for each Library object.
        library = u"fixture:"_s;
        break;
    }
    return library + u'/' + id.toLower();
}

void Library::settleResource(LibrarySource *source, const QString &id, const QVariantMap &entry)
{
    // A load for a library that has closed since then is dropped with its key.
    const auto key = resourceKey(source, id);
    if (!loadingResources.remove(key))
        return;
    resources.insert(key, entry);
    if (source == activeSource())
        Q_EMIT resourceChanged(id);
}

QVariantMap Library::readyResource(const QString &id, const QVariantMap &resource)
{
    const auto mime = resource.value(u"mime"_s).toString();
    const auto title = resource.value(u"title"_s).toString();
    const auto data = resource.value(u"data"_s).toByteArray();
    if (LibrarySource::readsIntoMemory(mime)) {
        // An image that Faristol cannot decode shows as a card, so it has the details of one too (JOPL-0190).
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
    return {{u"state"_s, u"failed"_s}, {u"title"_s, title}, {u"reason"_s, tr("Faristol cannot make a copy of this attachment to show it.")}};
}

QVariantMap Library::attachmentEntry(const QString &path, const QString &title, const QString &mime)
{
    // The copy is for viewing: Faristol never reads it back into the library.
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
        auto root = QDir::tempPath();
#ifdef Q_OS_LINUX
        QFile cacheLock;
        if (!qEnvironmentVariableIsEmpty("FLATPAK_ID")) {
            // OpenURI needs a host-visible file. Flatpak's private /tmp cannot be shared through the portal.
            root = flatpakAttachmentCache();
            if (root.isEmpty() || !QDir().mkpath(root) || !lockDirectory(root, cacheLock, LOCK_EX))
                return {};
        }
#endif
        attachmentDir = std::make_unique<QTemporaryDir>(QDir(root).filePath(attachmentDirectoryPrefix + u"XXXXXX"_s));
        if (!attachmentDir->isValid()) {
            attachmentDir.reset();
            return {};
        }
#ifdef Q_OS_LINUX
        if (cacheLock.isOpen() && !lockDirectory(attachmentDir->path(), attachmentDirLock, LOCK_EX)) {
            attachmentDir.reset();
            return {};
        }
#endif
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
    if (!activeSource() || !LibrarySource::validResourceId(id))
        return false;
    const auto key = resourceKey(activeSource(), id);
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
    return url.isLocalFile() && (activeSource() != scratchSource.get() || QFileInfo::exists(url.toLocalFile())) && QDesktopServices::openUrl(url);
}

bool Library::noteHasFile(const QString &id) const
{
    const auto *source = activeSource();
    return source && !source->noteFilePath(id).isEmpty();
}

bool Library::showInFileManager(const QString &noteId) const
{
    const auto *source = activeSource();
    const auto file = source ? source->noteFilePath(noteId) : QString();
    if (file.isEmpty())
        return false;
    const auto path = QFileInfo(file).absoluteFilePath();
    return fileManagerOpener ? fileManagerOpener(path) : openInFileManager(path);
}

void Library::setFileManagerOpener(FileManagerOpener opener)
{
    if (scratchLibrary)
        scratchLibrary->setFileManagerOpener(opener);
    fileManagerOpener = std::move(opener);
}

QString Library::exportNoteMarkdown(const QString &body, const QUrl &destination)
{
    if (!destination.isLocalFile())
        return tr("Choose a local file to export the note to.");
    const auto path = destination.toLocalFile();
    if (insideLibraryFolder(path))
        return tr("Choose a folder outside the library to export the note to.");
    const auto data = body.toUtf8();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return tr("Could not write %1: %2").arg(QDir::toNativeSeparators(path), file.errorString());
    return {};
}

bool Library::insideLibraryFolder(const QString &path) const
{
    // The Scratchpad library asks the library that owns it, which knows both folders.
    const auto *owner = scratchSource ? qobject_cast<const Library *>(parent()) : this;
    if (!owner)
        return false;
    const auto folder = QFileInfo(QFileInfo(path).absolutePath()).canonicalFilePath();
    if (folder.isEmpty())
        return false;
    for (const auto &libraryFolder : {owner->syncFolder, owner->scratchDirectory}) {
        const auto canonical = libraryFolder.isEmpty() ? QString() : QFileInfo(libraryFolder).canonicalFilePath();
        if (!canonical.isEmpty() && (folder == canonical || folder.startsWith(canonical + u'/')))
            return true;
    }
    return false;
}

QString Library::markdownFileName(const QString &title)
{
    static const QString invalid = u"/\\:*?\"<>|"_s;
    QString name;
    name.reserve(title.size());
    for (const auto character : title)
        name.append(character.category() == QChar::Other_Control || invalid.contains(character) ? u'_' : character);
    qsizetype begin = 0;
    qsizetype end = name.size();
    const auto trimmed = [](QChar character) {
        return character.isSpace() || character == u'.';
    };
    while (begin < end && trimmed(name.at(begin)))
        ++begin;
    while (end > begin && trimmed(name.at(end - 1)))
        --end;
    name = name.mid(begin, end - begin);
    return (name.isEmpty() ? tr("Note") : name) + u".md"_s;
}

QVariantMap Library::resource(const QString &id)
{
    if (!activeSource())
        return {{u"state"_s, u"failed"_s}, {u"title"_s, QString()}, {u"reason"_s, tr("No library is open.")}};
    if (!LibrarySource::validResourceId(id))
        return {{u"state"_s, u"failed"_s}, {u"title"_s, QString()}, {u"reason"_s, tr("This link is not a Joplin resource.")}};
    const auto key = resourceKey(activeSource(), id);
    if (!resources.contains(key) && !loadingResources.contains(key)) {
        loadingResources.insert(key);
        // A source that answers at once settles the entry before this returns.
        activeSource()->loadResource(id);
    }
    return resources.value(key, {{u"state"_s, u"loading"_s}});
}

void Library::refuseAttach(int requestId, const QString &reason)
{
    QTimer::singleShot(0, this, [this, requestId, reason]() {
        Q_EMIT resourceCreateFailed(requestId, reason);
    });
}

void Library::attachFile(const QUrl &file, int requestId, const QString &container)
{
    if (!activeSource()) {
        refuseAttach(requestId, tr("No library is open, so Faristol cannot attach this file."));
        return;
    }
    if (syncFolderReadOnly()) {
        refuseAttach(requestId,
                     tr("This sync folder uses end-to-end encryption, so Faristol cannot add attachments to it. Attach the file in Joplin Desktop."));
        return;
    }
    // The folder may have changed since it was opened, for example after a Joplin sync.
    if (!syncFolder.isEmpty()) {
        if (const auto problem = SyncTarget::writeProblem(syncFolder); !problem.isEmpty()) {
            refuseAttach(requestId, problem);
            return;
        }
    }
    if (!file.isLocalFile()) {
        refuseAttach(requestId, tr("Web links cannot be attached. Download the file first, then attach it."));
        return;
    }
    const QFileInfo info(file.toLocalFile());
    const auto name = info.fileName();
    if (!info.exists()) {
        refuseAttach(requestId,
                     qEnvironmentVariableIsEmpty("FLATPAK_ID")
                         ? tr("“%1” does not exist. It may have been moved or deleted.").arg(name)
                         : tr("Faristol cannot see “%1” from inside its sandbox. Drag it from a file manager that supports "
                              "portals, such as Dolphin, or copy it into a folder that Faristol can see.")
                               .arg(name));
        return;
    }
    if (info.isDir()) {
        refuseAttach(requestId, tr("“%1” is a folder. Faristol can attach only files.").arg(name));
        return;
    }
    if (!info.isFile()) {
        refuseAttach(requestId, tr("“%1” is not a regular file, so Faristol cannot attach it.").arg(name));
        return;
    }
    if (info.size() > LibrarySource::maxResourceSize) {
        refuseAttach(requestId, tr("“%1” is larger than 32 MB, so Faristol cannot attach it. Attach it in Joplin Desktop.").arg(name));
        return;
    }
    QFile input(info.absoluteFilePath());
    const auto data = input.open(QIODevice::ReadOnly) ? input.read(LibrarySource::maxResourceSize + 1) : QByteArray();
    if (input.error() != QFileDevice::NoError || data.size() != info.size()) {
        refuseAttach(requestId, tr("Faristol could not read “%1”.").arg(name));
        return;
    }
    const auto mime = QMimeDatabase().mimeTypeForFileNameAndData(name, data);
    const QVariantMap details{{u"title"_s, name}, {u"mime"_s, mime.name()}, {u"extension"_s, info.suffix().toLower()}, {u"container"_s, container}};
    attaching.insert(requestId, activeSource());
    const auto library = mutationLibraryId();
    enqueueMutation(
        library,
        [this, library, data, details, requestId](LibrarySource *source, LibrarySource::StillCurrent, MutationDone settled) {
            resourceMutation = ResourceMutation{source, library, requestId, {}, std::move(settled)};
            source->createResource(data, details, requestId);
        },
        [this, requestId]() {
            if (attaching.remove(requestId))
                refuseAttach(requestId, tr("The library changed before the file was attached."));
        });
}

void Library::deleteUnlinkedResource(const QString &id)
{
    deleteResource(id, {}, activeSource() && storedResources.remove(resourceKey(activeSource(), id)));
}

void Library::deletePendingResource(const QString &id, const QString &note)
{
    // QML keeps the IDs of failed deletes per library, so they are not in storedResources.
    if (activeSource())
        storedResources.remove(resourceKey(activeSource(), id));
    // A note ID that is not an item ID cannot be checked, so the resource stays.
    deleteResource(id, note, activeSource() && (note.isEmpty() || LibrarySource::validResourceId(note)));
}

void Library::deleteResource(const QString &id, const QString &earlierNote, bool allowed)
{
    const auto library = mutationLibraryId();
    const auto refused = [this, id, library](MutationDone settled) {
        QTimer::singleShot(0, this, [this, id, library, settled = std::move(settled)]() {
            if (!library || library == mutationLibraryId())
                Q_EMIT resourceDeleted(id, false);
            settled();
        });
    };
    if (!library) {
        refused([]() { });
        return;
    }
    // Canceling a draft can forget its new note before queued cleanup reaches the backend.
    const auto submitted = unconfirmedNote();
    enqueueMutation(
        library,
        [this, library, id, earlierNote, submitted, refused, allowed](LibrarySource *source, LibrarySource::StillCurrent, MutationDone settled) {
            const auto preserve = earlierNote.isEmpty() ? submitted : earlierNote;
            if (!allowed || syncFolderReadOnly() || (!submitted.isEmpty() && submitted != preserve && submitted != unconfirmedNote())
                || (!syncFolder.isEmpty() && !SyncTarget::writeProblem(syncFolder).isEmpty())) {
                refused(std::move(settled));
                return;
            }
            resourceMutation = ResourceMutation{source, library, std::nullopt, id, std::move(settled)};
            source->deleteUnlinkedResource(id, preserve);
        },
        []() { });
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
    // A sync folder that opens or closes changes the shown library.
    Q_EMIT capabilitiesChanged();
}

bool Library::syncFolderReadOnly() const
{
    return !syncFolder.isEmpty() && syncFolderEncrypted;
}

bool Library::serverOffline() const
{
    return server.offline();
}

LibrarySource::Kind Library::sourceKind() const
{
    const auto *source = activeSource();
    return source ? source->kind() : LibrarySource::Kind::None;
}

const LibrarySource *Library::shownSource() const
{
    if (const auto *source = activeSource())
        return source;
    return syncFolder.isEmpty() ? nullptr : &folder;
}

LibrarySource::Capabilities Library::capabilities() const
{
    const auto *source = shownSource();
    return source ? source->capabilities() : LibrarySource::Capabilities{};
}

bool Library::canSaveNotes() const
{
    return capabilities().saveNotes;
}

bool Library::canCreateNotebooks() const
{
    return capabilities().createNotebooks;
}

bool Library::canTrashNotebooks() const
{
    return capabilities().trashNotebooks;
}

bool Library::canOpenInJoplin() const
{
    return capabilities().openInJoplin;
}

bool Library::canEditShared() const
{
    return capabilities().sourceEnforcesShares;
}

void Library::close()
{
    LibraryOperations::close();
    folder.close();
    server.close();
    serverAccountUrl.clear();
    serverAccountEmail.clear();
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
    if (activeSource() == service)
        LibraryOperations::close();
}

void Library::openFixture(const QVariantList &folders, const QVariantList &notes)
{
    fixture.open(folders, notes);
}

QString Library::openSyncFolder(const QString &path)
{
    const auto status = SyncTarget::inspect(path);
    LibraryOperations::close();
    folder.close();
    setSyncFolder(status.problem.isEmpty() ? path : QString(), status.encrypted);
    if (status.problem.isEmpty()) {
        folder.open(path, !status.encrypted);
        // The folder knows whether it is writable only once it opens.
        Q_EMIT capabilitiesChanged();
    }
    return status.problem;
}

QString Library::createSyncFolder(const QString &path)
{
    const auto problem = SyncTarget::initialize(path);
    return problem.isEmpty() ? openSyncFolder(path) : problem;
}

QString Library::connectServer(const QString &serverUrl, const QString &email, const QString &password)
{
    const auto problem = JoplinServerSource::accountProblem(serverUrl, email);
    if (!problem.isEmpty())
        return problem;
    if (!serverStore)
        setServerCredentials(std::make_unique<JoplinServerCredentials>());
    LibraryOperations::close();
    folder.close();
    setSyncFolder({}, false);
    serverAccountUrl = normalizedJoplinServerUrl(serverUrl);
    serverAccountEmail = email.trimmed();
    return server.open(serverUrl, email, password);
}

bool Library::reauthenticateServer(const QString &serverUrl, const QString &email, const QString &password)
{
    if (serverAccountUrl.isEmpty() || normalizedJoplinServerUrl(serverUrl) != serverAccountUrl || email.trimmed() != serverAccountEmail)
        return false;
    return server.signInAgain(password);
}

void Library::signOutServer(const QString &serverUrl, const QString &email)
{
    const auto url = normalizedJoplinServerUrl(serverUrl);
    const auto account = email.trimmed();
    if (url.isEmpty() || account.isEmpty())
        return;
    if (!serverStore)
        setServerCredentials(std::make_unique<JoplinServerCredentials>());
    // The store answers only while it exists, and this library owns it.
    serverStore->clear(url, account, [this](const JoplinServerCredentials::Result &result) {
        if (result.status == JoplinServerCredentials::Status::Failed)
            Q_EMIT serverSignOutFailed(result.problem);
    });
    if (url == serverAccountUrl && account == serverAccountEmail) {
        // The account's rows, or its load that has not finished, go with it. Another source that
        // opened after it, or a sync folder that is still opening, stays open.
        if (activeSource() == &server || (!activeSource() && syncFolder.isEmpty()))
            close();
        else
            server.close();
        serverAccountUrl.clear();
        serverAccountEmail.clear();
    }
    // Its offline cache and search index go too, whether it was open or not. Each worker deletes
    // them after its earlier jobs.
    const auto digest = JoplinServerSource::accountDigest(url, account);
    server.removeCachedAccount(digest);
    searchIndex()->removeIndex(serverIndexName(JoplinServerSource::accountIdentity(digest)));
}

void Library::setServerCredentials(std::unique_ptr<JoplinServerCredentials> store)
{
    // The source lets go of the old store before it goes.
    server.setCredentialStore(store.get());
    serverStore = std::move(store);
}

void Library::saveNote(const QString &folder, const QVariantMap &original, const QVariantMap &edits, int requestId)
{
    // Report target problems while the folder is still opening. Once active, the
    // backend checks the target before each save.
    if (!activeSource() && !syncFolder.isEmpty()) {
        const auto problem = SyncTarget::writeProblem(syncFolder);
        if (!problem.isEmpty()) {
            finishDesktopSave(requestId, {LibrarySource::WriteStatus::BackendUnavailable, {}, problem});
            return;
        }
    }
    LibraryOperations::saveNote(folder, original, edits, requestId);
}

QString Library::createChildNotebook(const QString &parentId, const QString &title, const QString &retryId)
{
    using Status = LibrarySource::WriteStatus;
    const auto requestId = retryId.isEmpty() ? QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex()) : retryId;
    const auto libraryId = mutationLibraryId();
    const auto finished = [this, requestId](ApiCreateResult result) {
        if (result.status != Status::Confirmed && result.reason.isEmpty())
            result.reason = tr("Faristol could not create the notebook.");
        Q_EMIT notebookCreateFinished(requestId, result.reason, result.status == Status::WriteUnconfirmed);
    };
    // The local desktop has its own journal namespace. API client IDs are generated UUIDs.
    const auto desktop = u"00000000000000000000000000000000"_s;
    createFromApi(
        libraryId,
        desktop,
        requestId.toLatin1(),
        {LibrarySource::CreateKind::Notebook, parentId, title.trimmed(), {}, {}, {}, {}},
        [this, libraryId, parentId](const QString &) {
            return libraryId == mutationLibraryId() && !syncFolderReadOnly() && (parentId.isEmpty() || notebooks()->has(parentId));
        },
        finished);
    return requestId;
}
