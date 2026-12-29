#include "AboutInfo.h"
#include "Api.h"
#include "FaristolApiHost.h"
#include "Library.h"
#include "SyncFolderCache.h"
#include "WindowStartup.h"
#include "joplinserverfixture.h"

#include <QAccessible>
#include <QApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QCursor>
#ifdef FARISTOL_DBUS
#include <QDBusConnection>
#include <QDBusMessage>
#endif
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeySequence>
#include <QMap>
#include <QMetaEnum>
#include <QMimeData>
#include <QNetworkProxy>
#include <QPointer>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSemaphore>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimeZone>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuickTest/quicktest.h>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#ifdef Q_OS_LINUX
#include <sys/inotify.h>
#include <unistd.h>
#elif defined(Q_OS_MACOS)
// Keeps AssertMacros.h, which CoreServices includes, from defining check(), verify() and require().
#ifndef __ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES
#define __ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES 0
#endif
#include <CoreServices/CoreServices.h>
#include <chrono>
#include <condition_variable>
#include <dispatch/dispatch.h>
#include <mutex>
#include <set>
#include <sys/stat.h>
#endif

using namespace Qt::StringLiterals;

Q_IMPORT_QML_PLUGIN(com_canpicasoft_faristol_markdownPlugin)

namespace
{
// Screen-reader announcements that QML sends with Accessible.announce while recording is on.
QVariantList recordedAnnouncements;
QAccessible::UpdateHandler previousAccessibilityHandler = nullptr;
bool recordingAnnouncements = false;
// Orders the recorded announcements in time, so tests can check the gap between two of them.
QElapsedTimer announcementClock;

void recordAnnouncement(QAccessibleEvent *event)
{
    if (event->type() == QAccessible::Announcement) {
        const auto *announcement = static_cast<QAccessibleAnnouncementEvent *>(event);
        recordedAnnouncements.append(QVariantMap{
            {u"message"_s, announcement->message()},
            {u"assertive"_s, announcement->politeness() == QAccessible::AnnouncementPoliteness::Assertive},
            {u"time"_s, announcementClock.elapsed()},
        });
    }
    if (previousAccessibilityHandler)
        previousAccessibilityHandler(event);
}

// The QTemporaryDir template of a directory in the canonical temporary folder. Faristol names a
// sync folder library by its canonical path, and on macOS $TMPDIR is under /var, a symbolic link
// to /private/var, so the sync folders that tests compare with that path are made here.
QString canonicalTemporaryTemplate()
{
    return QDir(QDir::tempPath()).canonicalPath() + u'/' + QCoreApplication::applicationName() + u"-XXXXXX"_s;
}

#ifdef Q_OS_MACOS
using FileIdentity = std::pair<dev_t, ino_t>;

// The device and inode of a path. A symbolic link at the end of the path is not followed.
std::optional<FileIdentity> fileIdentity(const QString &path)
{
    struct stat status{};
    if (::lstat(QFile::encodeName(path).constData(), &status) != 0)
        return std::nullopt;
    return FileIdentity{status.st_dev, status.st_ino};
}

// ConnectedFixture::watchSyncCreations on macOS, which has no inotify. The file events of FSEvents
// name each file that is created in a directory or renamed into it, also a file that is removed
// again at once. One stream watches the folder of the disposable sync folders. FSEvents reports
// events in order, so a marker file written in that folder shows when every earlier event is in.
class SyncCreationWatch
{
public:
    SyncCreationWatch(const QString &root, const QString &directory, bool renamedInto)
        : rootPath(QDir(root).canonicalPath())
        , rootId(fileIdentity(rootPath))
        , directoryId(fileIdentity(directory))
        , replacement(renamedInto)
    {
        if (!rootId || !directoryId)
            qFatal("Could not watch a disposable sync folder");
        const auto watched = CFStringCreateWithFileSystemRepresentation(kCFAllocatorDefault, QFile::encodeName(rootPath).constData());
        const void *watchedPaths[] = {watched};
        const auto pathList = CFArrayCreate(kCFAllocatorDefault, watchedPaths, 1, &kCFTypeArrayCallBacks);
        FSEventStreamContext context{0, this, nullptr, nullptr, nullptr};
        const FSEventStreamCreateFlags streamFlags =
            kFSEventStreamCreateFlagUseCFTypes | kFSEventStreamCreateFlagUseExtendedData | kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagNoDefer;
        stream = FSEventStreamCreate(kCFAllocatorDefault, &SyncCreationWatch::received, &context, pathList, kFSEventStreamEventIdSinceNow, 0, streamFlags);
        CFRelease(pathList);
        CFRelease(watched);
        queue = dispatch_queue_create("com.canpicasoft.faristol.sync-creations", DISPATCH_QUEUE_SERIAL);
        if (!stream || !queue)
            qFatal("Could not watch a disposable sync folder");
        FSEventStreamSetDispatchQueue(stream, queue);
        if (!FSEventStreamStart(stream))
            qFatal("Could not watch a disposable sync folder");
        // The stream is live once it reports a change.
        settle();
    }

    ~SyncCreationWatch()
    {
        FSEventStreamStop(stream);
        FSEventStreamInvalidate(stream);
        FSEventStreamRelease(stream);
        // Waits for a callback that is still running.
        dispatch_sync_f(queue, nullptr, [](void *) { });
        dispatch_release(queue);
    }

    Q_DISABLE_COPY_MOVE(SyncCreationWatch)

    // The names of the files created in the directory, or renamed into it, until now, in order.
    QStringList creations()
    {
        settle();
        const std::lock_guard lock(mutex);
        return names;
    }

private:
    // Writes a marker file in the root folder and waits until FSEvents reports it.
    void settle()
    {
        const auto marker = u".sync-creations-"_s + QUuid::createUuid().toString(QUuid::WithoutBraces);
        {
            const std::lock_guard lock(mutex);
            pendingMarker = marker;
        }
        QFile file(QDir(rootPath).filePath(marker));
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            qFatal("Could not write a marker file next to the disposable sync folders");
        file.close();
        std::unique_lock lock(mutex);
        const bool delivered = markerReported.wait_for(lock, std::chrono::seconds(30), [this] {
            return pendingMarker.isEmpty();
        });
        lock.unlock();
        file.remove();
        if (!delivered)
            qFatal("FSEvents did not report the changes in the disposable sync folders");
    }

    static void received(ConstFSEventStreamRef, void *watch, size_t count, void *events, const FSEventStreamEventFlags flags[], const FSEventStreamEventId[])
    {
        static_cast<SyncCreationWatch *>(watch)->record(static_cast<CFArrayRef>(events), count, flags);
    }

    // Runs on the dispatch queue. Each event is a dictionary with the path and the inode.
    void record(CFArrayRef events, size_t count, const FSEventStreamEventFlags flags[])
    {
        const std::lock_guard lock(mutex);
        for (size_t i = 0; i < count; ++i) {
            const auto event = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(events, static_cast<CFIndex>(i)));
            const auto pathValue = static_cast<CFStringRef>(CFDictionaryGetValue(event, kFSEventStreamEventExtendedDataPathKey));
            const auto inodeValue = static_cast<CFNumberRef>(CFDictionaryGetValue(event, kFSEventStreamEventExtendedFileIDKey));
            if (flags[i] & (kFSEventStreamEventFlagMustScanSubDirs | kFSEventStreamEventFlagUserDropped | kFSEventStreamEventFlagKernelDropped))
                qWarning("FSEvents dropped events in the disposable sync folders");
            if (!pathValue)
                continue;
            const QFileInfo file(QString::fromCFString(pathValue));
            const auto parent = fileIdentity(file.path());
            if (parent == rootId && !pendingMarker.isEmpty() && file.fileName() == pendingMarker) {
                pendingMarker.clear();
                markerReported.notify_all();
                continue;
            }
            SInt64 inode = 0;
            if (parent != directoryId || !inodeValue || !CFNumberGetValue(inodeValue, kCFNumberSInt64Type, &inode))
                continue;
            // FSEvents marks both ends of a rename. The end that inotify reports as IN_MOVED_TO is the
            // path that has the renamed file now, so a file that is renamed into the directory and
            // replaced again before syncCreations is not listed. Every creation is IN_CREATE.
            bool wanted = false;
            if (replacement) {
                const auto current = fileIdentity(file.filePath());
                wanted = (flags[i] & kFSEventStreamEventFlagItemRenamed) != 0 && current && current->second == static_cast<ino_t>(inode);
            } else {
                wanted = (flags[i] & kFSEventStreamEventFlagItemCreated) != 0;
            }
            // FSEvents may report one file in more than one event.
            if (wanted && reported.emplace(file.fileName(), inode).second)
                names.append(file.fileName());
        }
    }

    const QString rootPath;
    const std::optional<FileIdentity> rootId;
    const std::optional<FileIdentity> directoryId;
    const bool replacement;
    FSEventStreamRef stream = nullptr;
    dispatch_queue_t queue = nullptr;
    std::mutex mutex;
    std::condition_variable markerReported;
    QString pendingMarker;
    QStringList names;
    std::set<std::pair<QString, SInt64>> reported;
};
#endif
} // namespace

class ConnectedFixture : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int port READ port CONSTANT)
    Q_PROPERTY(int closedPort MEMBER closedPort CONSTANT)
    Q_PROPERTY(int foreignPort READ foreignPort CONSTANT)
    Q_PROPERTY(int foreignConnections MEMBER foreignConnections)
    Q_PROPERTY(QString handoff MEMBER handoff)
    Q_PROPERTY(QVariantMap lastWrite READ lastWrite)
    Q_PROPERTY(QVariantList requests MEMBER requests)
    Q_PROPERTY(int unexpectedConnections MEMBER unexpectedConnections)
    Q_PROPERTY(int createdNoteCount READ createdNoteCount)
    Q_PROPERTY(QString clipboard READ clipboard WRITE setClipboard)
    Q_PROPERTY(int heldDetailCount READ heldDetailCount)
    // JOPL-0213: the most requests that waited for a reply at once, the note rows sent with a body,
    // the held /search requests, and those whose client closed the connection while held.
    Q_PROPERTY(int maxPendingReplies MEMBER maxPendingReplies)
    Q_PROPERTY(int bodiesSent MEMBER bodiesSent)
    Q_PROPERTY(int heldSearchCount READ heldSearchCount)
    Q_PROPERTY(int abortedSearches MEMBER abortedSearches)
    Q_PROPERTY(QString wordFolder READ wordFolder CONSTANT)
    Q_PROPERTY(bool mnemonicsEnabled READ mnemonicsEnabled CONSTANT)
    Q_PROPERTY(QString controlsStyle READ controlsStyle CONSTANT)

public:
    ConnectedFixture()
    {
        guiTimer.setInterval(5);
        guiTimer.setTimerType(Qt::PreciseTimer);
        connect(&guiTimer, &QTimer::timeout, this, [this]() {
            Q_EMIT guiTick(guiClock.elapsed());
        });
        if (!server.listen(QHostAddress::LocalHost) || !unexpectedServer.listen(QHostAddress::LocalHost) || !foreignServer.listen(QHostAddress::LocalHost))
            qFatal("Could not listen on loopback");
        loadAttachments();
        // Reserve a loopback port, then release it so nothing answers there.
        QTcpServer probe;
        if (!probe.listen(QHostAddress::LocalHost))
            qFatal("Could not reserve a closed loopback port");
        closedPort = probe.serverPort();
        probe.close();
        connect(&unexpectedServer, &QTcpServer::newConnection, this, [this] {
            while (auto socket = unexpectedServer.nextPendingConnection()) {
                ++unexpectedConnections;
                socket->abort();
                socket->deleteLater();
            }
        });
        // A web server that is not Joplin answers every request with the same page.
        connect(&foreignServer, &QTcpServer::newConnection, this, [this] {
            while (auto socket = foreignServer.nextPendingConnection()) {
                ++foreignConnections;
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    socket->readAll();
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 10\r\nConnection: close\r\n\r\nNot Joplin");
                    socket->disconnectFromHost();
                });
            }
        });
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (auto socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, bytes = QByteArray()]() mutable {
                    bytes += socket->readAll();
                    const auto headerEnd = bytes.indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    const auto headers = bytes.left(headerEnd).split('\n');
                    const auto request = headers.first().trimmed().split(' ');
                    const auto body = bytes.mid(headerEnd + 4);
                    for (const auto &header : headers) {
                        if (header.toLower().startsWith("content-length:") && body.size() < header.mid(15).trimmed().toInt())
                            return;
                    }
                    const auto method = request.at(0);
                    const auto url = QUrl::fromEncoded(nodeQuery(request.at(1)));
                    const QUrlQuery query(url);
                    requests.append(QVariantMap{
                        {u"method"_s, QString::fromLatin1(method)},
                        {u"path"_s, url.path()},
                        {u"target"_s, QString::fromLatin1(request.at(1))},
                        {u"fields"_s, query.queryItemValue(u"fields"_s)},
                        {u"page"_s, query.queryItemValue(u"page"_s)},
                        {u"body"_s, QJsonDocument::fromJson(body).object().toVariantMap()},
                    });
                    if (const auto created = respondResourceCreate(method, url, headers, body)) {
                        sendResponse(socket, created->status, created->body, created->contentType);
                        return;
                    }
                    if (const auto change = respondResourceLinks(method, url)) {
                        sendResponse(socket, change->status, change->body, change->contentType);
                        return;
                    }
                    if (const auto attachment = respondAttachment(method, url)) {
                        if (!attachment->stream.isEmpty())
                            streamFile(socket, attachment->stream, attachment->contentType);
                        else
                            sendResponse(socket, attachment->status, attachment->body, attachment->contentType);
                        return;
                    }
                    const auto [status, response] = respond(method, url, body);
                    if (method == "GET" && url.path() == heldDetailPath) {
                        heldDetails.append({socket, status, response});
                    } else if (method == "GET" && url.path() == u"/search" && holdingSearches) {
                        holdSearch(socket, status, response);
                    } else {
                        reply(socket, status, response);
                    }
                });
            }
        });
    }

    int port() const
    {
        return server.serverPort();
    }

    int unexpectedPort() const
    {
        return unexpectedServer.serverPort();
    }

    int foreignPort() const
    {
        return foreignServer.serverPort();
    }

    int createdNoteCount() const
    {
        return createdNotes.size();
    }

    QVariantMap lastWrite() const
    {
        return written.toVariantMap();
    }

    QString clipboard() const
    {
        return QApplication::clipboard()->text();
    }

    void setClipboard(const QString &text)
    {
        QApplication::clipboard()->setText(text);
    }

    int heldDetailCount() const
    {
        return heldDetails.size();
    }

    int heldSearchCount() const
    {
        return int(heldSearches.size());
    }

    // JOPL-0213: serves a generated library of `notes` notes in `notebooks` notebooks instead of
    // the stored note, until reset. Note `index` is "Note <index>" in notebook index % notebooks,
    // and its body is "Body <index>", with " lighthouse" when index % 1000 is 7.
    Q_INVOKABLE void useLargeLibrary(int notebooks, int notes)
    {
        largeBooks = notebooks;
        largeNotes = notes;
    }

    Q_INVOKABLE static QString largeNoteId(int index)
    {
        return u"e"_s + QString::number(index, 16).rightJustified(31, u'0');
    }

    Q_INVOKABLE static QString largeNotebookId(int index)
    {
        return u"f"_s + QString::number(index, 16).rightJustified(31, u'0');
    }

    // Answers every request `ms` later, so the client's concurrent requests can be counted.
    Q_INVOKABLE void delayReplies(int ms)
    {
        replyDelay = ms;
        maxPendingReplies = 0;
    }

    // Keeps the replies to GET /search until releaseSearches.
    // Answers GET /search with this status and body until clearDetailReplies.
    Q_INVOKABLE void setSearchReply(int status, const QString &body)
    {
        detailReplies.insert(u"/search"_s, {status, body.toUtf8()});
    }

    Q_INVOKABLE void holdSearches(bool hold)
    {
        holdingSearches = hold;
    }

    Q_INVOKABLE void releaseSearches()
    {
        for (const auto &held : std::exchange(heldSearches, {})) {
            if (held.socket && held.socket->state() == QAbstractSocket::ConnectedState)
                sendResponse(held.socket, held.status, held.body);
        }
    }

    // Fills every thread of the global pool with a task that waits for releaseWorkers, so work
    // that Faristol queues after this call waits too: the sync folder's search body read and its
    // note and preview reads (JOPL-0230). The harness only occupies the pool; Faristol's code
    // paths do not change.
    Q_INVOKABLE void holdWorkers()
    {
        if (workerGate)
            return;
        auto *pool = QThreadPool::globalInstance();
        workerGate = std::make_shared<QSemaphore>();
        heldWorkers = pool->maxThreadCount();
        for (int i = 0; i < heldWorkers; ++i)
            pool->start([gate = workerGate]() {
                gate->acquire();
            });
    }

    Q_INVOKABLE void releaseWorkers()
    {
        if (const auto gate = std::exchange(workerGate, {}))
            gate->release(std::exchange(heldWorkers, 0));
    }

    // Measure event-loop responsiveness independently of the QML animation clock.
    Q_INVOKABLE void startGuiTimer()
    {
        guiClock.start();
        guiTimer.start();
    }

    Q_INVOKABLE qint64 stopGuiTimer()
    {
        if (!guiTimer.isActive())
            return 0;
        guiTimer.stop();
        return guiClock.elapsed();
    }

    Q_INVOKABLE void holdNoteDetails(const QString &noteId)
    {
        heldDetailPath = u"/notes/"_s + noteId;
    }

    Q_INVOKABLE void releaseNoteDetails(bool fail)
    {
        heldDetailPath.clear();
        const auto replies = std::exchange(heldDetails, {});
        for (const auto &reply : replies) {
            if (reply.socket)
                sendResponse(reply.socket, fail ? 503 : reply.status, fail ? R"({"error":"Temporary fixture failure"})" : reply.body);
        }
    }

    // Answers every detail read of the note with this status and raw body until the next reset.
    Q_INVOKABLE void setDetailReply(const QString &noteId, int status, const QString &body)
    {
        detailReplies.insert(u"/notes/"_s + noteId, {status, body.toUtf8()});
    }

    Q_INVOKABLE void clearDetailReplies()
    {
        detailReplies.clear();
    }

    Q_INVOKABLE void reset(QVariantMap note, QVariantMap overrides, QStringList omitted, bool forbidden)
    {
        releaseNoteDetails(false);
        detailReplies.clear();
        stored = QJsonObject::fromVariantMap(note);
        secondNote = {};
        unlistedNotebook = {};
        notebookList = {};
        notebookTitle = u"Fixture notebook"_s;
        detailOverrides = QJsonObject::fromVariantMap(overrides);
        omittedFields = omitted;
        denyDetails = forbidden;
        written = {};
        createdNotes.clear();
        requests.clear();
        unexpectedConnections = 0;
        foreignConnections = 0;
        token = u"fixture"_s;
        redirectPath.clear();
        paginated = false;
        storedListed = true;
        storedChanged = false;
        setWriteReply({}, true);
        handoff.clear();
        resourceReply = 200;
        deleteReply = 200;
        largeBooks = 0;
        largeNotes = 0;
        replyDelay = 0;
        maxPendingReplies = 0;
        bodiesSent = 0;
        holdingSearches = false;
        releaseSearches();
        abortedSearches = 0;
        for (const auto &id : createdResourceData.keys())
            attachments.remove(id);
        createdResourceData.clear();
    }

    // The status that POST /resources answers with; 200 stores the file.
    Q_INVOKABLE void setResourceReply(int status)
    {
        resourceReply = status;
    }

    // The status that DELETE /resources/:id answers with; 200 deletes the resource (JOPL-0196).
    Q_INVOKABLE void setDeleteReply(int status)
    {
        deleteReply = status;
    }

    // A resource that POST /resources stored: its metadata with the size and the SHA-256 of its
    // bytes, or an empty map.
    Q_INVOKABLE QVariantMap createdResource(const QString &id) const
    {
        if (!createdResourceData.contains(id))
            return {};
        auto resource = attachments.value(id).toVariantMap();
        resource.insert(u"sha256"_s, QString::fromLatin1(QCryptographicHash::hash(createdResourceData.value(id), QCryptographicHash::Sha256).toHex()));
        return resource;
    }

    // The IDs of the resources that POST /resources stored since the last reset.
    Q_INVOKABLE QStringList createdResourceIds() const
    {
        return createdResourceData.keys();
    }

    // Whether a file or folder exists at `path`, such as a temporary folder that must be gone.
    Q_INVOKABLE bool pathExists(const QString &path) const
    {
        return !path.isEmpty() && QFileInfo::exists(path);
    }

    // The SHA-256 of the Word import image fixture tests/data/word/media/image1.png (JOPL-0179).
    Q_INVOKABLE QString wordImageHash() const
    {
        QFile file(QStringLiteral(FARISTOL_WORD_DIR "/media/image1.png"));
        if (!file.open(QIODevice::ReadOnly))
            qFatal("Could not read the Word image fixture");
        return QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex());
    }

    // A file:// URL of a file in tests/data/attachments, as the file manager drags it.
    Q_INVOKABLE QUrl attachmentFileUrl(const QString &name) const
    {
        return QUrl::fromLocalFile(attachmentDir.filePath(name));
    }

    // The SHA-256 of a file in tests/data/attachments.
    Q_INVOKABLE QString attachmentHash(const QString &name) const
    {
        QFile file(attachmentDir.filePath(name));
        if (!file.open(QIODevice::ReadOnly))
            qFatal("Could not read a fixture attachment");
        return QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex());
    }

    Q_INVOKABLE int windowCursorShape(QQuickWindow *window) const
    {
        return window->cursor().shape();
    }

    // Drags `urls` from another program, such as the file manager, to the point (x, y) of `item`:
    // the window gets the drag enter and move events and, when `release` is true, the drop. A drag
    // that is not released stays over the item until leaveDrag. Returns whether the item takes the
    // drag, or after a release, the drop.
    Q_INVOKABLE bool dragFiles(QQuickItem *item, qreal x, qreal y, const QStringList &urls, bool release)
    {
        QList<QUrl> files;
        for (const auto &url : urls)
            files.append(QUrl(url));
        dragData = std::make_unique<QMimeData>();
        dragData->setUrls(files);
        return sendDrag(item, x, y, release);
    }

    // Drags data by MIME type, such as a Drag.mimeData map of a QML drag source, to the point (x, y)
    // of `item`, as dragFiles does. Each value is sent as UTF-8 text.
    Q_INVOKABLE bool dragMimeData(QQuickItem *item, qreal x, qreal y, const QVariantMap &data, bool release)
    {
        setDragMimeData(data);
        return sendDrag(item, x, y, release);
    }

    // Drops data by MIME type at the point (x, y) of `item`, as dragMimeData does with `release`,
    // and returns the action that the item took, such as Qt.MoveAction, or Qt.IgnoreAction when it
    // refuses the drop.
    Q_INVOKABLE int dropMimeData(QQuickItem *item, qreal x, qreal y, const QVariantMap &data)
    {
        setDragMimeData(data);
        return sendDrop(item, x, y);
    }

    // Ends a drag that dragFiles or dragMimeData left over a window, as when the pointer leaves it.
    Q_INVOKABLE void leaveDrag(QQuickItem *item)
    {
        QDragLeaveEvent leave;
        QCoreApplication::sendEvent(item->window(), &leave);
    }

    // Replaces the FileTransfer portal of `library` (issue #43): a drag with the key `key` carries
    // the files `paths`, and any other key carries none. portalCalls counts the requests.
    Q_INVOKABLE void fakePortal(QObject *library, const QString &key, const QStringList &paths)
    {
        portalRequests = 0;
        portalLibrary(library)->setDroppedFileResolver([self = QPointer<ConnectedFixture>(this), key, paths](const QString &requested) {
            if (self)
                ++self->portalRequests;
            return requested == key ? paths : QStringList();
        });
    }

    // Gives `library` its D-Bus FileTransfer portal again.
    Q_INVOKABLE void restorePortal(QObject *library)
    {
        portalLibrary(library)->setDroppedFileResolver({});
    }

    // Replaces the file manager opener of `library` and its Scratchpad library (issue #45): Show in
    // File Manager records the file path and never starts the desktop file manager. Clears the
    // recorded paths. fileManagerRequests returns them.
    Q_INVOKABLE void recordFileManagerRequests(QObject *library)
    {
        fileManagerPaths.clear();
        portalLibrary(library)->setFileManagerOpener([self = QPointer<ConnectedFixture>(this)](const QString &path) {
            if (self)
                self->fileManagerPaths.append(path);
            return true;
        });
    }

    // The file paths that the opener of recordFileManagerRequests got, in order.
    Q_INVOKABLE QStringList fileManagerRequests() const
    {
        return fileManagerPaths;
    }

    // Makes Faristol run as in the Flatpak sandbox, which sets FLATPAK_ID, or, with `sandboxed`
    // false, as a native app.
    Q_INVOKABLE void setFlatpakId(bool sandboxed)
    {
        if (sandboxed)
            qputenv("FLATPAK_ID", "com.canpicasoft.faristol");
        else
            qunsetenv("FLATPAK_ID");
    }

    // The requests that the fake portal of fakePortal got.
    Q_INVOKABLE int portalCalls() const
    {
        return portalRequests;
    }

    Q_INVOKABLE void setToken(const QString &value)
    {
        token = value;
    }

    Q_INVOKABLE void redirect(const QString &path)
    {
        redirectPath = path;
    }

    Q_INVOKABLE void paginate()
    {
        paginated = true;
    }

    Q_INVOKABLE void setWriteReply(const QString &mode, bool commit)
    {
        replyMode = mode;
        commitWrite = commit;
    }

    // Leaves the stored note out of the note list while its detail stays readable.
    Q_INVOKABLE void listStoredNote(bool listed)
    {
        storedListed = listed;
    }

    Q_INVOKABLE void advanceVersion()
    {
        stored.insert(u"updated_time"_s, stored.value(u"updated_time"_s).toInteger() + 1);
        storedChanged = true;
    }

    // Changes the stored note as an edit in Joplin would, which also advances its version.
    Q_INVOKABLE void editStoredNote(const QVariantMap &fields)
    {
        for (auto field = fields.cbegin(); field != fields.cend(); ++field)
            stored.insert(field.key(), QJsonValue::fromVariant(field.value()));
        advanceVersion();
    }

    Q_INVOKABLE QVariantMap storedNote() const
    {
        return stored.toVariantMap();
    }

    Q_INVOKABLE QString queueApiNoteUpdate(QObject *library, const QVariantMap &original, const QVariantMap &edits)
    {
        auto *operations = qobject_cast<LibraryOperations *>(library);
        if (!operations)
            qFatal("Expected Faristol library operations");
        const auto id = operations->updateNoteFromApi(operations->mutationLibraryId(),
                                                      original.value(u"id"_s).toString(),
                                                      LibrarySource::noteETag(original),
                                                      edits,
                                                      [self = QPointer<ConnectedFixture>(this)](LibraryOperations::ApiWriteResult result) {
                                                          if (!self)
                                                              return;
                                                          const auto key = QString::number(result.operationId);
                                                          const auto status = QMetaEnum::fromType<LibrarySource::WriteStatus>().valueToKey(int(result.status));
                                                          self->apiResults.insert(key,
                                                                                  QVariantMap{{u"id"_s, key},
                                                                                              {u"status"_s, QString::fromLatin1(status)},
                                                                                              {u"note"_s, result.note},
                                                                                              {u"etag"_s, QString::fromLatin1(result.etag)}});
                                                      });
        return QString::number(id);
    }

    Q_INVOKABLE QVariantMap apiNoteResult(const QString &id) const
    {
        return apiResults.value(id);
    }

    Q_INVOKABLE void setSecondNote(QVariantMap note)
    {
        secondNote = QJsonObject::fromVariantMap(note);
    }

    Q_INVOKABLE void setNotebookList(const QVariantList &notebooks)
    {
        notebookList = QJsonArray::fromVariantList(notebooks);
    }

    Q_INVOKABLE void renameNotebook(const QString &title)
    {
        notebookTitle = title;
    }

    // Moves a notebook from the list set by setNotebookList under another parent.
    Q_INVOKABLE bool moveNotebook(const QString &id, const QString &parentId)
    {
        for (qsizetype i = 0; i < notebookList.size(); ++i) {
            auto notebook = notebookList.at(i).toObject();
            if (notebook.value(u"id"_s).toString() != id)
                continue;
            notebook.insert(u"parent_id"_s, parentId);
            notebookList.replace(i, notebook);
            return true;
        }
        return false;
    }

    // The text that the platform shows for a portable key sequence such as "Ctrl+J". On macOS, Ctrl
    // in a portable sequence is the Command key, so the text is "⌘J" there.
    Q_INVOKABLE static QString nativeShortcut(const QString &portable)
    {
        return QKeySequence(portable, QKeySequence::PortableText).toString(QKeySequence::NativeText);
    }

    // Whether Alt with the marked letter of a button's text presses the button. Qt turns these
    // mnemonics off on macOS, which has none.
    static bool mnemonicsEnabled()
    {
        return !QKeySequence::mnemonic(u"&A"_s).isEmpty();
    }

    // The Qt Quick Controls style of the test run, which tests/CMakeLists.txt sets per platform.
    // Only the KDE desktop style (org.kde.desktop) gives a dialog a close button in its title bar
    // and draws the frame that Kirigami.StyleHints.showFramedBackground asks for.
    static QString controlsStyle()
    {
        return QQuickStyle::name();
    }

    // The disposable settings store that connectedtest.cpp points QSettings at.
    Q_INVOKABLE QStringList settingsKeys() const
    {
        return QSettings().allKeys();
    }

    Q_INVOKABLE QVariantMap settingsValues() const
    {
        QSettings settings;
        QVariantMap values;
        for (const auto &key : settings.allKeys())
            values.insert(key, settings.value(key));
        return values;
    }

    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value)
    {
        QSettings().setValue(key, value);
    }

    Q_INVOKABLE void clearSettings()
    {
        QSettings().clear();
    }

    // The temporary folder of the search indexes (JOPL-0209); tests never use the user's cache.
    QString searchIndexFolder;

    // Removes every search index, so a test never finds the notes that an earlier test indexed
    // under the same IDs. An index that is open keeps its removed file until it closes.
    Q_INVOKABLE void clearSearchIndexes()
    {
        QDir(searchIndexFolder).removeRecursively();
        QDir().mkpath(searchIndexFolder);
    }

    // The committed cache for a particular disposable sync folder.
    Q_INVOKABLE QString metadataCachePath(const QString &folder) const
    {
        return SyncFolderCache::fileFor(searchIndexFolder + u"/library"_s, folder);
    }

    // The files in the disposable search index folder's metadata cache directory.
    Q_INVOKABLE QStringList metadataCaches() const
    {
        const QDir folder(searchIndexFolder + u"/library"_s);
        QStringList files;
        for (const auto &name : folder.entryList(QDir::Files))
            files.append(folder.filePath(name));
        return files;
    }

    // The modification time of a file in ms, with its size, so a rewrite of the same size counts.
    Q_INVOKABLE QString fileModified(const QString &path) const
    {
        const QFileInfo info(path);
        return QString::number(info.lastModified().toMSecsSinceEpoch()) + u':' + QString::number(info.size()) + u':'
            + QString::number(info.metadataChangeTime().toMSecsSinceEpoch());
    }

    // Damages a metadata cache file: "truncated" keeps its first half, "flipped" changes one byte
    // in the middle, "format" sets an older format number and "garbage" replaces every byte.
    Q_INVOKABLE bool damageCache(const QString &path, const QString &how)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return false;
        auto bytes = file.readAll();
        file.close();
        if (bytes.size() < 16)
            return false;
        if (how == u"truncated"_s)
            bytes.truncate(bytes.size() / 2);
        else if (how == u"flipped"_s)
            bytes[bytes.size() / 2] = char(bytes[bytes.size() / 2] ^ 0x5a);
        else if (how == u"format"_s)
            bytes.replace(4, 4, QByteArray(4, '\0'));
        else if (how == u"garbage"_s)
            bytes = QByteArray(bytes.size(), 'x');
        else
            return false;
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
    }

    // Locks the search index folder, so an index that opens next cannot, as when the cache folder
    // is not writable, or unlocks it.
    Q_INVOKABLE bool lockSearchIndex(bool locked)
    {
        const auto owner = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
        return QFile::setPermissions(searchIndexFolder, locked ? QFileDevice::Permissions() : owner);
    }

    // The Word import fixtures (JOPL-0139), such as report.docx.
    QString wordFolder() const
    {
        return QStringLiteral(FARISTOL_WORD_DIR);
    }

    // Puts the stub pandoc in tests/data/word/bin first on the search path, or, with `stub` false,
    // leaves only an empty folder on it, so that the import wizard finds no pandoc.
    Q_INVOKABLE void usePandoc(bool stub)
    {
        if (!emptyBin.isValid())
            qFatal("Could not create an empty search path folder");
        const auto path = stub ? QStringLiteral(FARISTOL_WORD_DIR "/bin").toLocal8Bit() + ':' + originalPath : emptyBin.path().toLocal8Bit();
        qputenv("PATH", path);
    }

    // Gives the search path back its value from when the tests started.
    Q_INVOKABLE void restorePath()
    {
        qputenv("PATH", originalPath);
    }

    // Creates a disposable sync folder inside a temporary directory, never in a Joplin profile.
    // An empty text leaves that file out. Returns the folder's absolute path.
    Q_INVOKABLE QString makeSyncFolder(const QString &infoJson, const QString &versionText = QString())
    {
        if (!syncFolders.isValid())
            qFatal("Could not create disposable sync folders");
        QDir root(syncFolders.path());
        const auto name = u"sync-"_s + QString::number(++syncFolderCount);
        if (!root.mkdir(name) || !root.mkdir(name + u"/.sync"_s))
            qFatal("Could not create a disposable sync folder");
        const auto path = root.filePath(name);
        if (!infoJson.isEmpty())
            writeSyncFile(path, u"info.json"_s, infoJson);
        if (!versionText.isEmpty())
            writeSyncFile(path, u".sync/version.txt"_s, versionText);
        return path;
    }

    // Creates a disposable, completely empty folder next to the sync folders, with no .sync
    // folder and no info.json, for starting a new library. The other sync folder helpers
    // accept it. Returns the folder's absolute path.
    Q_INVOKABLE QString makeEmptyFolder()
    {
        if (!syncFolders.isValid())
            qFatal("Could not create disposable sync folders");
        QDir root(syncFolders.path());
        const auto name = u"sync-"_s + QString::number(++syncFolderCount);
        if (!root.mkdir(name))
            qFatal("Could not create a disposable empty folder");
        return root.filePath(name);
    }

    // Replaces a file in a folder that makeSyncFolder created.
    Q_INVOKABLE void writeSyncFile(const QString &folder, const QString &name, const QString &text)
    {
        if (!QDir(syncFolders.path()).relativeFilePath(folder).startsWith(u"sync-"_s))
            qFatal("Sync files are written only in disposable sync folders");
        QFile out(QDir(folder).filePath(name));
        const auto bytes = text.toUtf8();
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(bytes) != bytes.size())
            qFatal("Could not write a disposable sync file");
    }

    // Sets the modification time of a file in a folder that makeSyncFolder created, in ms since
    // the epoch, so a test can change a file without changing its size or time (JOPL-0208).
    Q_INVOKABLE void setSyncFileTime(const QString &folder, const QString &name, double time)
    {
        if (!QDir(syncFolders.path()).relativeFilePath(folder).startsWith(u"sync-"_s))
            qFatal("Only disposable sync files change their time");
        QFile file(QDir(folder).filePath(name));
        if (!file.open(QIODevice::ReadWrite)
            || !file.setFileTime(QDateTime::fromMSecsSinceEpoch(qint64(time), QTimeZone::UTC), QFileDevice::FileModificationTime))
            qFatal("Could not set the time of a disposable sync file");
    }

    // Removes a file in a folder that makeSyncFolder created.
    Q_INVOKABLE void removeSyncFile(const QString &folder, const QString &name)
    {
        if (!QDir(syncFolders.path()).relativeFilePath(folder).startsWith(u"sync-"_s) || !QFile::remove(QDir(folder).filePath(name)))
            qFatal("Could not remove a disposable sync file");
    }

    // Creates a directory, such as locks or .resource, in a folder that makeSyncFolder created.
    Q_INVOKABLE void makeSyncDirectory(const QString &folder, const QString &name)
    {
        if (!QDir(syncFolders.path()).relativeFilePath(folder).startsWith(u"sync-"_s) || !QDir(folder).mkpath(name))
            qFatal("Could not create a directory in a disposable sync folder");
    }

    // Reads a file in a folder that makeSyncFolder created, exactly as it is on disk.
    Q_INVOKABLE QString readSyncFile(const QString &folder, const QString &name) const
    {
        if (!QDir(syncFolders.path()).relativeFilePath(folder).startsWith(u"sync-"_s))
            qFatal("Only disposable sync folders are inspected");
        QFile in(QDir(folder).filePath(name));
        if (!in.open(QIODevice::ReadOnly))
            return {};
        return QString::fromUtf8(in.readAll());
    }

    // Lets Faristol create, rename and remove entries in a folder that makeSyncFolder created, or
    // stops it, so a save fails at its rename.
    Q_INVOKABLE void setSyncFolderWritable(const QString &folder, bool writable)
    {
        if (!QDir(syncFolders.path()).relativeFilePath(folder).startsWith(u"sync-"_s))
            qFatal("Only disposable sync folders change permissions");
        auto permissions = QFile::ReadOwner | QFile::ExeOwner;
        if (writable)
            permissions |= QFile::WriteOwner;
        if (!QFile::setPermissions(folder, permissions))
            qFatal("Could not change the permissions of a disposable sync folder");
    }

    // Maps every entry under a disposable sync folder to its modification time, size and, for a
    // file, a SHA-256 hash of its content. Two equal snapshots mean nothing was written,
    // renamed, created or deleted.
    Q_INVOKABLE QVariantMap syncFolderSnapshot(const QString &folder) const
    {
        if (!QDir(syncFolders.path()).relativeFilePath(folder).startsWith(u"sync-"_s))
            qFatal("Only disposable sync folders are inspected");
        QVariantMap snapshot;
        QDirIterator entries(folder, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (entries.hasNext()) {
            const auto info = entries.nextFileInfo();
            QString state = QString::number(info.lastModified().toMSecsSinceEpoch()) + u':' + QString::number(info.size());
            QFile file(info.filePath());
            if (info.isFile() && file.open(QIODevice::ReadOnly))
                state += u':' + QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex());
            snapshot.insert(QDir(folder).relativeFilePath(info.filePath()), state);
        }
        return snapshot;
    }

    // Records each Accessible.announce call as {message, assertive, time} until recording stops.
    // time is in milliseconds from the start of the recording. Starting clears the earlier record.
    Q_INVOKABLE void recordAnnouncements(bool record)
    {
        if (record == recordingAnnouncements)
            return;
        recordingAnnouncements = record;
        if (record) {
            recordedAnnouncements.clear();
            announcementClock.start();
            previousAccessibilityHandler = QAccessible::installUpdateHandler(recordAnnouncement);
        } else {
            QAccessible::installUpdateHandler(previousAccessibilityHandler);
            previousAccessibilityHandler = nullptr;
        }
    }

    Q_INVOKABLE QVariantList announcements() const
    {
        return recordedAnnouncements;
    }

    // Reads the direct children of an item in the live QAccessible tree, the tree that
    // platform bridges such as AT-SPI publish. Each entry has the child's name and role,
    // and whether the child reports this item's interface as its parent.
    Q_INVOKABLE QVariantList accessibleChildren(QObject *object) const
    {
        QVariantList children;
        auto *interface = object ? QAccessible::queryAccessibleInterface(object) : nullptr;
        if (!interface)
            return children;
        for (int i = 0; i < interface->childCount(); ++i) {
            auto *child = interface->child(i);
            if (!child)
                continue;
            children.append(QVariantMap{
                {u"name"_s, child->text(QAccessible::Name)},
                {u"role"_s, static_cast<int>(child->role())},
                {u"parentIsItem"_s, child->parent() && child->parent()->object() == object},
            });
        }
        return children;
    }

    // Reads an item's own entry in the live QAccessible tree: its name, role, and checkable and
    // checked states, as platform bridges such as AT-SPI publish them. Empty without one.
    Q_INVOKABLE QVariantMap accessibleState(QObject *object) const
    {
        auto *interface = object ? QAccessible::queryAccessibleInterface(object) : nullptr;
        if (!interface)
            return {};
        const QAccessible::State state = interface->state();
        return QVariantMap{
            {u"name"_s, interface->text(QAccessible::Name)},
            {u"role"_s, static_cast<int>(interface->role())},
            {u"checkable"_s, bool(state.checkable)},
            {u"checked"_s, bool(state.checked)},
        };
    }

    // Switches the KDE colour scheme as System Settings does: it writes an installed scheme such
    // as BreezeDark into kdeglobals and sends the KGlobalSettings palette notification on the
    // session bus. It writes only to an XDG_CONFIG_HOME inside the temporary directory, which
    // tests/color-scheme-session.sh provides. Returns an empty string, or the reason it failed.
    Q_INVOKABLE QString applyColorScheme(const QString &scheme) const
    {
        static const QRegularExpression schemeName(u"^[A-Za-z]+$"_s);
        if (!schemeName.match(scheme).hasMatch())
            return u"Invalid colour scheme name"_s;
        const QString configHome = QDir(qEnvironmentVariable("XDG_CONFIG_HOME")).canonicalPath();
        const QString temporary = QDir(QDir::tempPath()).canonicalPath();
        if (configHome.isEmpty() || !configHome.startsWith(temporary + u'/'))
            return u"XDG_CONFIG_HOME is not a disposable directory; run through tests/color-scheme-session.sh"_s;
        const QString source = QStandardPaths::locate(QStandardPaths::GenericDataLocation, u"color-schemes/%1.colors"_s.arg(scheme));
        QFile colors(source);
        if (source.isEmpty() || !colors.open(QIODevice::ReadOnly))
            return u"The %1 colour scheme is not installed"_s.arg(scheme);
        QFile globals(configHome + u"/kdeglobals"_s);
        if (!globals.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return u"Could not write the disposable kdeglobals"_s;
        globals.write(colors.readAll());
        globals.write(u"\n[General]\nColorScheme=%1\n"_s.arg(scheme).toUtf8());
        globals.close();
#ifdef FARISTOL_DBUS
        auto bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return u"No session bus; run through tests/color-scheme-session.sh"_s;
        // KGlobalSettings::PaletteChanged is 0. The KDE platform theme reloads kdeglobals on it.
        auto changed = QDBusMessage::createSignal(u"/KGlobalSettings"_s, u"org.kde.KGlobalSettings"_s, u"notifyChange"_s);
        changed << 0 << 0;
        return bus.send(changed) ? QString() : u"Could not send the palette notification"_s;
#else
        return u"Built without D-Bus; the palette notification needs a session bus"_s;
#endif
    }

    // The resource metadata from tests/data/attachments/attachments.json, with each file's size.
    Q_INVOKABLE QVariantList attachmentResources() const
    {
        QVariantList resources;
        for (const auto &resource : attachments)
            resources.append(resource.toVariantMap());
        return resources;
    }

    // Whether the local file of a file URL exists, can be written to, and its size (JOPL-0129).
    Q_INVOKABLE QVariantMap attachmentFile(const QString &url) const
    {
        const QFileInfo file(QUrl(url).toLocalFile());
        return {{u"exists"_s, file.exists()}, {u"writable"_s, file.isWritable()}, {u"size"_s, file.size()}};
    }

    // JOPL-0184: a large attachment that the service serves under `id`. It is the fixture
    // attachment `fixtureId` followed by zeros up to `size` bytes, written as a sparse file so
    // that it takes almost no disk space. A padded WebM still plays.
    Q_INVOKABLE void addLargeAttachment(const QString &id, const QString &fixtureId, const QString &title, qint64 size)
    {
        auto resource = attachments.value(fixtureId);
        const auto path = largeFiles.filePath(id);
        writeLargeFile(resource, path, size);
        resource.insert(u"id"_s, id);
        resource.insert(u"title"_s, title);
        resource.insert(u"filename"_s, title);
        resource.insert(u"size"_s, size);
        largeAttachments.insert(id, resource);
        largePaths.insert(id, path);
    }

    // JOPL-0184: writes the same kind of large file as .resource/<id> of a disposable sync folder.
    Q_INVOKABLE void writeLargeSyncResource(const QString &folder, const QString &id, const QString &fixtureId, qint64 size)
    {
        if (!QDir(syncFolders.path()).relativeFilePath(folder).startsWith(u"sync-"_s) || !QDir(folder).mkpath(u".resource"_s))
            qFatal("Large sync resources are written only in disposable sync folders");
        writeLargeFile(attachments.value(fixtureId), QDir(folder).filePath(u".resource/"_s + id), size);
    }

    ~ConnectedFixture() override
    {
        stopWatchingSyncCreations();
        releaseWorkers();
    }

    // Records the names of the files that are created in a directory of a disposable sync folder
    // (inotify on Linux, FSEvents on macOS), until syncCreations reads them. A failed save removes
    // its temporary file, so this is how a test learns the ID of a note that Faristol tried to write.
    Q_INVOKABLE void watchSyncCreations(const QString &folder, const QString &name, bool replacement = false)
    {
        if (!QDir(syncFolders.path()).relativeFilePath(folder).startsWith(u"sync-"_s))
            qFatal("Only disposable sync folders are watched");
        stopWatchingSyncCreations();
#ifdef Q_OS_LINUX
        creationWatch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        const auto mask = replacement ? IN_MOVED_TO : IN_CREATE;
        if (creationWatch < 0 || inotify_add_watch(creationWatch, QFile::encodeName(QDir(folder).filePath(name)).constData(), mask) < 0)
            qFatal("Could not watch a disposable sync folder");
#elif defined(Q_OS_MACOS)
        creationWatch = std::make_unique<SyncCreationWatch>(syncFolders.path(), QDir(folder).filePath(name), replacement);
#else
        Q_UNUSED(name)
        Q_UNUSED(replacement)
        qFatal("Watching a sync folder needs inotify (Linux) or FSEvents (macOS)");
#endif
    }

    // The names of the files created since watchSyncCreations, in order. Stops the watch.
    Q_INVOKABLE QStringList syncCreations()
    {
        QStringList names;
#ifdef Q_OS_LINUX
        alignas(inotify_event) char buffer[4096];
        ssize_t length = 0;
        while (creationWatch >= 0 && (length = ::read(creationWatch, buffer, sizeof buffer)) > 0) {
            for (ssize_t offset = 0; offset < length;) {
                const auto *event = reinterpret_cast<const inotify_event *>(buffer + offset);
                if (event->len > 0)
                    names.append(QFile::decodeName(event->name));
                offset += static_cast<ssize_t>(sizeof(inotify_event) + event->len);
            }
        }
#elif defined(Q_OS_MACOS)
        if (creationWatch)
            names = creationWatch->creations();
#endif
        stopWatchingSyncCreations();
        return names;
    }

    Q_INVOKABLE void setUnlistedNotebook(const QString &id, const QString &title)
    {
        unlistedNotebook = {{u"id"_s, id}, {u"title"_s, title}, {u"parent_id"_s, QString()}, {u"deleted_time"_s, 0}};
    }

    void setHandoff(const QUrl &url)
    {
        handoff = url.toString();
    }

Q_SIGNALS:
    void guiTick(qint64 elapsed);

private:
    static constexpr Qt::DropActions dragActions = Qt::CopyAction | Qt::MoveAction | Qt::LinkAction;

    static Library *portalLibrary(QObject *library)
    {
        auto *faristolLibrary = qobject_cast<Library *>(library);
        if (!faristolLibrary)
            qFatal("Expected a Faristol library");
        return faristolLibrary;
    }

    void setDragMimeData(const QVariantMap &data)
    {
        dragData = std::make_unique<QMimeData>();
        for (auto it = data.cbegin(); it != data.cend(); ++it)
            dragData->setData(it.key(), it.value().toString().toUtf8());
    }

    // Sends the drag enter and move events of dragData and returns whether the item takes the drag.
    bool sendDragOver(QQuickItem *item, qreal x, qreal y)
    {
        if (!item || !item->window())
            qFatal("A drag needs an item in a window");
        const auto point = item->mapToScene({x, y}).toPoint();
        QDragEnterEvent enter(point, dragActions, dragData.get(), Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(item->window(), &enter);
        QDragMoveEvent move(point, dragActions, dragData.get(), Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(item->window(), &move);
        return move.isAccepted();
    }

    // Sends the drag events of dragData and the drop, and returns the action that the item took.
    Qt::DropAction sendDrop(QQuickItem *item, qreal x, qreal y)
    {
        sendDragOver(item, x, y);
        QDropEvent drop(item->mapToScene({x, y}), dragActions, dragData.get(), Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(item->window(), &drop);
        return drop.isAccepted() ? drop.dropAction() : Qt::IgnoreAction;
    }

    // Sends the drag enter and move events of dragData and, when `release` is true, the drop.
    // After a release, it returns whether the item took the drop as a copy.
    bool sendDrag(QQuickItem *item, qreal x, qreal y, bool release)
    {
        return release ? sendDrop(item, x, y) == Qt::CopyAction : sendDragOver(item, x, y);
    }

    struct DetailReply {
        QPointer<QTcpSocket> socket;
        int status;
        QByteArray body;
    };

    struct AttachmentReply {
        int status;
        QByteArray body;
        QByteArray contentType;
        // A large file that is sent in parts, so the fixture never holds it in memory.
        QString stream = {};
    };

    // Joplin's Node server reads "+" in a query as a space, so the fixture does too (JOPL-0237).
    static QByteArray nodeQuery(QByteArray target)
    {
        if (const auto start = target.indexOf('?'); start >= 0)
            target.replace(start, target.size() - start, target.mid(start).replace('+', "%20"));
        return target;
    }

    static void writeLargeFile(const QJsonObject &fixtureResource, const QString &path, qint64 size)
    {
        QFile source(QDir(QStringLiteral(FARISTOL_ATTACHMENTS_DIR)).filePath(fixtureResource.value(u"filename"_s).toString()));
        QFile out(path);
        if (fixtureResource.isEmpty() || !source.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            qFatal("Could not write a large fixture attachment");
        const auto start = source.readAll();
        if (out.write(start) != start.size() || !out.resize(size))
            qFatal("Could not write a large fixture attachment");
    }

    // Sends a file in parts of at most 1 MiB, with at most 2 MiB waiting in the socket.
    void streamFile(QTcpSocket *socket, const QString &path, const QByteArray &contentType)
    {
        auto file = std::make_shared<QFile>(path);
        if (!file->open(QIODevice::ReadOnly)) {
            sendResponse(socket, 500, R"({"error":"Could not read the fixture attachment"})");
            return;
        }
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: " + contentType + "\r\nContent-Length: " + QByteArray::number(file->size())
                      + "\r\nConnection: close\r\n\r\n");
        constexpr qint64 part = 1024 * 1024;
        auto send = [socket, file]() {
            while (file->isOpen() && socket->bytesToWrite() < 2 * part) {
                socket->write(file->read(part));
                if (file->atEnd()) {
                    file->close();
                    socket->disconnectFromHost();
                }
            }
        };
        connect(socket, &QTcpSocket::bytesWritten, socket, send);
        send();
    }

    void sendResponse(QTcpSocket *socket, int status, const QByteArray &response, const QByteArray &contentType = "application/json")
    {
        // Status zero simulates a connection that closes before sending the advertised body.
        const auto length = status == 0 ? 1 : response.size();
        const auto redirect = status == 302 ? "\r\nLocation: http://127.0.0.1:" + QByteArray::number(unexpectedPort()) + "/redirected" : QByteArray();
        socket->write("HTTP/1.1 " + QByteArray::number(status == 0 ? 200 : status) + (status == 200 || status == 0 ? " OK" : " Fixture") + redirect
                      + "\r\nContent-Type: " + contentType + "\r\nContent-Length: " + QByteArray::number(length) + "\r\nConnection: close\r\n\r\n" + response);
        socket->disconnectFromHost();
    }

    void reply(QTcpSocket *socket, int status, const QByteArray &response)
    {
        if (!replyDelay) {
            sendResponse(socket, status, response);
            return;
        }
        maxPendingReplies = std::max(maxPendingReplies, ++pendingReplies);
        QTimer::singleShot(replyDelay, this, [this, socket = QPointer<QTcpSocket>(socket), status, response]() {
            --pendingReplies;
            if (socket && socket->state() == QAbstractSocket::ConnectedState)
                sendResponse(socket, status, response);
        });
    }

    void holdSearch(QTcpSocket *socket, int status, const QByteArray &response)
    {
        heldSearches.append({socket, status, response});
        // A client that drops a stale search closes its connection before the reply.
        connect(socket, &QTcpSocket::disconnected, this, [this, socket = QPointer<QTcpSocket>(socket)]() {
            for (const auto &held : std::as_const(heldSearches)) {
                if (held.socket == socket) {
                    ++abortedSearches;
                    heldSearches.removeIf([&socket](const HeldSearch &entry) {
                        return entry.socket == socket;
                    });
                    return;
                }
            }
        });
    }

    QJsonObject largeNote(int index) const
    {
        const auto time = 1767225600000LL + qint64(index) * 1000;
        return {{u"id"_s, largeNoteId(index)},
                {u"parent_id"_s, largeNotebookId(index % largeBooks)},
                {u"title"_s, QString(u"Note "_s + QString::number(index))},
                {u"body"_s, QString(u"Body "_s + QString::number(index) + (index % 1000 == 7 ? u" lighthouse"_s : QString()))},
                {u"created_time"_s, time},
                {u"updated_time"_s, time},
                {u"markup_language"_s, 1},
                {u"encryption_applied"_s, 0},
                {u"is_locked"_s, 0},
                {u"is_todo"_s, 0},
                {u"deleted_time"_s, 0},
                {u"share_id"_s, QString()}};
    }

    // Sends a page of `rows` from `page` (1 first) of `limit` rows, as Joplin pages its lists.
    QByteArray listPage(const std::function<QJsonObject(qsizetype)> &row, qsizetype count, int page, int limit, const QStringList &fields)
    {
        const qsizetype start = qsizetype(std::max(page, 1) - 1) * limit;
        QJsonArray items;
        for (qsizetype index = start; index < std::min(count, start + limit); ++index) {
            const auto selected = selectedFields(row(index), fields);
            if (selected.contains(u"body"_s))
                ++bodiesSent;
            items.append(selected);
        }
        return QJsonDocument(QJsonObject{{u"items"_s, items}, {u"has_more"_s, start + limit < count}}).toJson(QJsonDocument::Compact);
    }

    // GET /search: the notes whose title or body holds the query's text, without Joplin's quotes
    // and prefix marker, in any case. Tag queries find nothing here.
    std::pair<int, QByteArray> search(const QUrlQuery &query, const QStringList &fields)
    {
        auto text = query.queryItemValue(u"query"_s, QUrl::FullyDecoded);
        if (query.queryItemValue(u"type"_s) != u"note"_s || text.startsWith(u"tag:"_s))
            return {200, R"({"items":[],"has_more":false})"};
        text.remove(u'"');
        if (text.endsWith(u'*'))
            text.chop(1);
        QList<QJsonObject> found;
        // Joplin's search ignores case and accents.
        const auto fold = [](const QString &value) {
            auto decomposed = value.normalized(QString::NormalizationForm_D);
            decomposed.removeIf([](QChar character) {
                return character.category() == QChar::Mark_NonSpacing;
            });
            return decomposed.toCaseFolded();
        };
        text = fold(text);
        const auto matches = [&text, &fold](const QJsonObject &note) {
            return fold(note.value(u"title"_s).toString()).contains(text) || fold(note.value(u"body"_s).toString()).contains(text);
        };
        if (largeNotes) {
            for (int index = 0; index < largeNotes; ++index) {
                const auto note = largeNote(index);
                if (matches(note))
                    found.append(note);
            }
        } else {
            // The search sees each note as its details are now, and never a deleted note.
            auto current = stored;
            for (auto it = detailOverrides.constBegin(); it != detailOverrides.constEnd(); ++it)
                current.insert(it.key(), it.value());
            QList<QJsonObject> notes{current};
            if (!secondNote.isEmpty())
                notes.append(secondNote);
            notes.append(createdNotes.values());
            for (const auto &note : std::as_const(notes)) {
                const auto detail = detailReplies.constFind(u"/notes/"_s + note.value(u"id"_s).toString());
                if (detail != detailReplies.cend() && detail->first == 404)
                    continue;
                if (!note.isEmpty() && matches(note))
                    found.append(note);
            }
        }
        const int limit = std::clamp(query.queryItemValue(u"limit"_s).toInt(), 1, 100);
        return {200,
                listPage(
                    [&found](qsizetype index) {
                        return found.at(index);
                    },
                    found.size(),
                    query.queryItemValue(u"page"_s).toInt(),
                    limit,
                    fields)};
    }

    std::pair<int, QByteArray> respond(const QByteArray &method, const QUrl &url, const QByteArray &body)
    {
        const auto path = url.path();
        if (path == redirectPath)
            return {302, {}};
        if (path == u"/ping")
            return {200, "JoplinClipperServer"};
        const QUrlQuery query(url);
        if (query.queryItemValue(u"token"_s) != token)
            return {403, R"({"error":"Invalid token"})"};
        if (method == "GET" && detailReplies.contains(path))
            return detailReplies.value(path);
        const auto fields = query.queryItemValue(u"fields"_s).split(u',', Qt::SkipEmptyParts);
        const auto page = query.queryItemValue(u"page"_s).toInt();
        if (method == "GET" && path == u"/search")
            return search(query, fields);
        if (largeNotes && method == "GET") {
            const int limit = query.hasQueryItem(u"limit"_s) ? std::clamp(query.queryItemValue(u"limit"_s).toInt(), 1, 100) : 100;
            if (path == u"/folders")
                return {200,
                        listPage(
                            [](qsizetype index) {
                                return QJsonObject{{u"id"_s, largeNotebookId(int(index))},
                                                   {u"parent_id"_s, QString()},
                                                   {u"title"_s, QString(u"Notebook "_s + QString::number(index))},
                                                   {u"created_time"_s, 1767225600000LL},
                                                   {u"updated_time"_s, 1767225600000LL}};
                            },
                            largeBooks,
                            page,
                            limit,
                            fields)};
            if (path == u"/notes")
                return {200,
                        listPage(
                            [this](qsizetype index) {
                                return largeNote(int(index));
                            },
                            largeNotes,
                            page,
                            limit,
                            fields)};
            if (path.startsWith(u"/notes/")) {
                bool ok = false;
                const int index = path.mid(8).toInt(&ok, 16);
                if (!ok || path.mid(7) != largeNoteId(index) || index >= largeNotes)
                    return {404, R"({"error":"Note not found"})"};
                const auto note = selectedFields(largeNote(index), fields);
                if (note.contains(u"body"_s))
                    ++bodiesSent;
                return {200, QJsonDocument(note).toJson(QJsonDocument::Compact)};
            }
        }
        const bool more = paginated && page == 1;
        const auto parent = stored.value(u"parent_id"_s).toString();
        const auto otherParent = u"33333333333333333333333333333333"_s;
        QJsonObject response;
        if (path == u"/folders" && !notebookList.isEmpty()) {
            constexpr qsizetype pageSize = 100;
            const qsizetype start = page > 1 ? (page - 1) * pageSize : 0;
            QJsonArray folders;
            for (qsizetype i = start; i < start + pageSize && i < notebookList.size(); ++i)
                folders.append(listedFields(notebookList.at(i).toObject(), fields));
            response = {{u"items"_s, folders}, {u"has_more"_s, start + pageSize < notebookList.size()}};
        } else if (path == u"/folders") {
            QJsonArray folders;
            if (!paginated || page == 1)
                folders.append(QJsonObject{{u"id"_s, parent}, {u"title"_s, notebookTitle}, {u"parent_id"_s, QString()}});
            if (!paginated || page == 2)
                folders.append(QJsonObject{{u"id"_s, otherParent}, {u"title"_s, u"Unused notebook"_s}, {u"parent_id"_s, QString()}});
            response = {{u"items"_s, folders}, {u"has_more"_s, more}};
        } else if (method == "GET" && (path == u"/folders/"_s + parent || path == u"/folders/"_s + otherParent)) {
            response = selectedFields({{u"id"_s, path.mid(9)}, {u"deleted_time"_s, 0}}, fields);
        } else if (method == "GET" && !unlistedNotebook.isEmpty() && path == u"/folders/"_s + unlistedNotebook.value(u"id"_s).toString()) {
            response = selectedFields(unlistedNotebook, fields);
        } else if (method == "POST" && path == u"/notes") {
            auto note = QJsonDocument::fromJson(body).object();
            const auto id = note.value(u"id"_s).toString();
            if (id.isEmpty() || createdNotes.contains(id))
                return {400, R"({"error":"Expected a new note ID"})"};
            const QJsonObject defaults{
                {u"updated_time"_s, 1711972800000LL},
                {u"markup_language"_s, 1},
                {u"encryption_applied"_s, 0},
                {u"is_locked"_s, 0},
                {u"is_todo"_s, 0},
                {u"deleted_time"_s, 0},
                {u"share_id"_s, QString()},
            };
            for (auto it = defaults.constBegin(); it != defaults.constEnd(); ++it)
                note.insert(it.key(), it.value());
            if (commitWrite)
                createdNotes.insert(id, note);
            return writeReply(note);
        } else if (path == u"/notes") {
            // The list and the detail carry distinct versions so a save using the list version fails.
            // A change gives both the new version, as in Joplin.
            auto summary = stored;
            if (!storedChanged)
                summary.insert(u"updated_time"_s, 1700000000000LL);
            QJsonArray notes;
            // Without pagination every note is on the first page, and a later page is empty.
            const bool firstPage = page <= 1;
            if (storedListed && (paginated ? page == 1 : firstPage))
                notes.append(selectedFields(summary, fields));
            if ((paginated ? page == 2 : firstPage) && !secondNote.isEmpty())
                notes.append(selectedFields(secondNote, fields));
            if (paginated ? page == 2 : firstPage) {
                for (const auto &note : std::as_const(createdNotes))
                    notes.append(selectedFields(note, fields));
            }
            response = {{u"items"_s, notes}, {u"has_more"_s, more}};
        } else if (path == u"/notes/"_s + stored.value(u"id"_s).toString()) {
            if (method == "PUT") {
                written = QJsonDocument::fromJson(body).object();
                auto candidate = stored;
                for (auto it = written.constBegin(); it != written.constEnd(); ++it)
                    candidate.insert(it.key(), it.value());
                candidate.insert(u"updated_time"_s, candidate.value(u"updated_time"_s).toInteger() + 1);
                if (commitWrite) {
                    stored = candidate;
                    storedChanged = true;
                }
                return writeReply(candidate);
            } else {
                if (fields.contains(u"body"_s) && denyDetails)
                    return {403, R"({"error":"The body of a locked note cannot be read through the API"})"};
                response = selectedFields(stored, fields);
                if (fields.contains(u"body"_s)) {
                    for (auto it = detailOverrides.constBegin(); it != detailOverrides.constEnd(); ++it)
                        response.insert(it.key(), it.value());
                    for (const auto &field : omittedFields)
                        response.remove(field);
                }
            }
        } else if (method == "GET" && !secondNote.isEmpty() && path == u"/notes/"_s + secondNote.value(u"id"_s).toString()) {
            response = selectedFields(secondNote, fields);
        } else if (method == "GET" && path.startsWith(u"/notes/")) {
            const auto id = path.mid(7);
            if (!createdNotes.contains(id))
                return {404, R"({"error":"Note not found"})"};
            response = selectedFields(createdNotes.value(id), fields);
        } else {
            return {403, R"({"error":"Unexpected fixture route"})"};
        }
        return {200, QJsonDocument(response).toJson(QJsonDocument::Compact)};
    }

    // Reads the attachment metadata once. Sizes come from the files, so regenerating one keeps them true.
    void loadAttachments()
    {
        QFile manifest(attachmentDir.filePath(u"attachments.json"_s));
        if (!manifest.open(QIODevice::ReadOnly))
            qFatal("Could not read the fixture attachment manifest");
        const auto entries = QJsonDocument::fromJson(manifest.readAll()).array();
        for (const auto &entry : entries) {
            auto resource = entry.toObject();
            const QFileInfo file(attachmentDir.filePath(resource.value(u"filename"_s).toString()));
            if (!file.isFile())
                qFatal("A fixture attachment file is missing");
            resource.insert(u"size"_s, file.size());
            resource.insert(u"created_time"_s, 1716897780000LL);
            resource.insert(u"updated_time"_s, 1716897780000LL);
            resource.insert(u"encryption_applied"_s, 0);
            resource.insert(u"encryption_blob_encrypted"_s, 0);
            attachments.insert(resource.value(u"id"_s).toString(), resource);
        }
        if (attachments.isEmpty())
            qFatal("The fixture attachment manifest lists no resources");
    }

    // Serves POST /resources like the Joplin Data API: multipart form data with the file as `data`
    // and the JSON properties as `props`. The reply is the new resource. A stored resource is then
    // served like the fixture attachments.
    std::optional<AttachmentReply> respondResourceCreate(const QByteArray &method, const QUrl &url, const QList<QByteArray> &headers, const QByteArray &body)
    {
        if (method != "POST" || url.path() != u"/resources")
            return std::nullopt;
        if (QUrlQuery(url).queryItemValue(u"token"_s) != token)
            return AttachmentReply{403, R"({"error":"Invalid token"})", "application/json"};
        if (resourceReply != 200)
            return AttachmentReply{resourceReply, R"({"error":"Fixture failure"})", "application/json"};
        QByteArray boundary;
        for (const auto &header : headers) {
            const auto line = header.trimmed();
            if (line.toLower().startsWith("content-type:") && line.contains("boundary="))
                boundary = line.mid(line.indexOf("boundary=") + 9).replace("\"", "");
        }
        if (boundary.isEmpty())
            return AttachmentReply{400, R"({"error":"Expected multipart form data"})", "application/json"};
        QJsonObject props;
        QByteArray data;
        QByteArray dataHeaders;
        bool hasData = false;
        for (const auto &part : splitParts(body, "--" + boundary)) {
            const auto headerEnd = part.indexOf("\r\n\r\n");
            if (headerEnd < 0)
                continue;
            const auto partHeaders = part.left(headerEnd);
            auto content = part.mid(headerEnd + 4);
            if (content.endsWith("\r\n"))
                content.chop(2);
            if (partHeaders.contains("name=\"props\""))
                props = QJsonDocument::fromJson(content).object();
            else if (partHeaders.contains("name=\"data\"")) {
                data = content;
                dataHeaders = partHeaders;
                hasData = true;
            }
        }
        if (!hasData)
            return AttachmentReply{400, R"({"error":"No file"})", "application/json"};
        QByteArray mime = "application/octet-stream";
        for (const auto &line : dataHeaders.split('\n')) {
            if (line.trimmed().toLower().startsWith("content-type:"))
                mime = line.trimmed().mid(13).trimmed();
        }
        const auto fileName = QString::fromLatin1(dataHeaders.mid(dataHeaders.indexOf("filename=\"") + 10).split('"').value(0));
        const auto id = QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex());
        const QJsonObject resource{
            {u"id"_s, id},
            {u"title"_s, props.value(u"title"_s).toString(fileName)},
            {u"mime"_s, QString::fromLatin1(mime)},
            {u"filename"_s, fileName},
            {u"file_extension"_s, QFileInfo(fileName).suffix()},
            {u"size"_s, data.size()},
            {u"created_time"_s, 1716897780000LL},
            {u"updated_time"_s, 1716897780000LL},
            {u"encryption_applied"_s, 0},
            {u"encryption_blob_encrypted"_s, 0},
        };
        attachments.insert(id, resource);
        createdResourceData.insert(id, data);
        return AttachmentReply{200, QJsonDocument(resource).toJson(QJsonDocument::Compact), "application/json"};
    }

    static QList<QByteArray> splitParts(const QByteArray &body, const QByteArray &delimiter)
    {
        QList<QByteArray> parts;
        qsizetype from = body.indexOf(delimiter);
        while (from >= 0) {
            from += delimiter.size();
            if (body.mid(from, 2) == "--")
                break;
            if (body.mid(from, 2) == "\r\n")
                from += 2;
            const auto next = body.indexOf(delimiter, from);
            parts.append(body.mid(from, next < 0 ? -1 : next - from));
            from = next;
        }
        return parts;
    }

    // Serves GET /resources/:id/notes (the notes whose body links the resource) and DELETE
    // /resources/:id of a resource that POST /resources stored, like the Joplin Data API (JOPL-0194).
    std::optional<AttachmentReply> respondResourceLinks(const QByteArray &method, const QUrl &url)
    {
        const auto parts = url.path().split(u'/', Qt::SkipEmptyParts);
        const bool listing = method == "GET" && parts.size() == 3 && parts.at(2) == u"notes";
        const bool deleting = method == "DELETE" && parts.size() == 2;
        if (parts.value(0) != u"resources" || (!listing && !deleting))
            return std::nullopt;
        if (QUrlQuery(url).queryItemValue(u"token"_s) != token)
            return AttachmentReply{403, R"({"error":"Invalid token"})", "application/json"};
        const auto id = parts.at(1);
        if (!attachments.contains(id))
            return AttachmentReply{404, R"({"error":"Resource not found"})", "application/json"};
        if (deleting) {
            if (deleteReply != 200)
                return AttachmentReply{deleteReply, R"({"error":"Fixture failure"})", "application/json"};
            if (!createdResourceData.contains(id))
                return AttachmentReply{403, R"({"error":"Only resources that the fixture stored can be deleted"})", "application/json"};
            attachments.remove(id);
            createdResourceData.remove(id);
            // Joplin answers a delete with an empty body.
            return AttachmentReply{200, {}, "text/plain"};
        }
        QJsonArray items;
        auto add = [&items, link = u":/"_s + id](const QJsonObject &note) {
            if (!note.isEmpty() && note.value(u"body"_s).toString().contains(link))
                items.append(QJsonObject{{u"id"_s, note.value(u"id"_s)}});
        };
        add(stored);
        add(secondNote);
        for (const auto &note : std::as_const(createdNotes))
            add(note);
        return AttachmentReply{200, QJsonDocument(QJsonObject{{u"items"_s, items}, {u"has_more"_s, false}}).toJson(QJsonDocument::Compact), "application/json"};
    }

    // Serves GET /resources/:id (metadata) and GET /resources/:id/file (bytes) like the Joplin Data API.
    // Without a fields parameter the metadata reply has every field. Other requests return nothing.
    std::optional<AttachmentReply> respondAttachment(const QByteArray &method, const QUrl &url) const
    {
        const auto parts = url.path().split(u'/', Qt::SkipEmptyParts);
        if (method != "GET" || parts.value(0) != u"resources" || parts.size() < 2 || parts.size() > 3 || (parts.size() == 3 && parts.at(2) != u"file"))
            return std::nullopt;
        const QUrlQuery query(url);
        if (query.queryItemValue(u"token"_s) != token)
            return AttachmentReply{403, R"({"error":"Invalid token"})", "application/json"};
        const auto resource = attachments.value(parts.at(1), largeAttachments.value(parts.at(1)));
        if (resource.isEmpty())
            return AttachmentReply{404, R"({"error":"Resource not found"})", "application/json"};
        if (parts.size() == 2) {
            const auto fields = query.queryItemValue(u"fields"_s).split(u',', Qt::SkipEmptyParts);
            QJsonObject response;
            for (const auto &field : fields.isEmpty() ? resource.keys() : fields)
                response.insert(field, resource.value(field));
            return AttachmentReply{200, QJsonDocument(response).toJson(QJsonDocument::Compact), "application/json"};
        }
        if (createdResourceData.contains(parts.at(1)))
            return AttachmentReply{200, createdResourceData.value(parts.at(1)), resource.value(u"mime"_s).toString().toLatin1()};
        if (largeAttachments.contains(parts.at(1)))
            return AttachmentReply{200, {}, resource.value(u"mime"_s).toString().toLatin1(), largePaths.value(parts.at(1))};
        QFile file(attachmentDir.filePath(resource.value(u"filename"_s).toString()));
        if (!file.open(QIODevice::ReadOnly))
            return AttachmentReply{500, R"({"error":"Could not read the fixture attachment"})", "application/json"};
        return AttachmentReply{200, file.readAll(), resource.value(u"mime"_s).toString().toLatin1()};
    }

    std::pair<int, QByteArray> writeReply(QJsonObject note) const
    {
        if (replyMode == u"interrupted")
            return {0, {}};
        if (replyMode == u"malformed")
            return {200, "{"};
        if (replyMode == u"mismatched")
            note.insert(u"id"_s, u"ffffffffffffffffffffffffffffffff"_s);
        if (replyMode == u"summary")
            note = selectedFields(note, {});
        return {200, QJsonDocument(note).toJson(QJsonDocument::Compact)};
    }

    // Like selectedFields, but leaves out the requested fields the stored notebook does not have.
    static QJsonObject listedFields(const QJsonObject &notebook, const QStringList &requested)
    {
        auto result = selectedFields(notebook, requested);
        for (const auto &field : result.keys()) {
            if (!notebook.contains(field))
                result.remove(field);
        }
        return result;
    }

    static QJsonObject selectedFields(const QJsonObject &note, const QStringList &requested)
    {
        // Joplin v3.7.24 uses this summary when the fields parameter is absent.
        const QStringList summary{u"id"_s, u"parent_id"_s, u"title"_s, u"deleted_time"_s};
        QJsonObject result;
        for (const auto &field : requested.isEmpty() ? summary : requested)
            result.insert(field, note.value(field));
        return result;
    }

    QTimer guiTimer;
    QElapsedTimer guiClock;
    QTcpServer server;
    QTcpServer unexpectedServer;
    QTcpServer foreignServer;
    int closedPort = 0;
    int foreignConnections = 0;
    QJsonObject stored;
    QJsonObject secondNote;
    QJsonObject unlistedNotebook;
    QJsonArray notebookList;
    QString notebookTitle;
    QJsonObject detailOverrides;
    QStringList omittedFields;
    QJsonObject written;
    QString heldDetailPath;
    QList<DetailReply> heldDetails;
    std::shared_ptr<QSemaphore> workerGate;
    int heldWorkers = 0;
    struct HeldSearch {
        QPointer<QTcpSocket> socket;
        int status;
        QByteArray body;
    };
    QList<HeldSearch> heldSearches;
    bool holdingSearches = false;
    int abortedSearches = 0;
    int largeBooks = 0;
    int largeNotes = 0;
    int replyDelay = 0;
    int pendingReplies = 0;
    int maxPendingReplies = 0;
    int bodiesSent = 0;
    QMap<QString, std::pair<int, QByteArray>> detailReplies;
    QMap<QString, QJsonObject> createdNotes;
    QVariantList requests;
    int unexpectedConnections = 0;
    QString token = u"fixture"_s;
    QString redirectPath;
    QString replyMode;
    bool paginated = false;
    bool storedListed = true;
    bool storedChanged = false;
    bool commitWrite = true;
    bool denyDetails = false;
    QString handoff;
    QTemporaryDir syncFolders{canonicalTemporaryTemplate()};
    QHash<QString, QVariantMap> apiResults;
    QTemporaryDir emptyBin;
    const QByteArray originalPath = qgetenv("PATH");
    int syncFolderCount = 0;
    QDir attachmentDir{QStringLiteral(FARISTOL_ATTACHMENTS_DIR)};
    QMap<QString, QJsonObject> attachments;
    // The bytes of the resources that POST /resources stored, by ID.
    QMap<QString, QByteArray> createdResourceData;
    int resourceReply = 200;
    int deleteReply = 200;
    std::unique_ptr<QMimeData> dragData;
    int portalRequests = 0;
    QStringList fileManagerPaths;
    // Large attachments for JOPL-0184, kept apart from the fixture manifest.
    QTemporaryDir largeFiles;
    QMap<QString, QJsonObject> largeAttachments;
    QMap<QString, QString> largePaths;
#ifdef Q_OS_LINUX
    // The inotify descriptor of watchSyncCreations, or -1.
    int creationWatch = -1;
#elif defined(Q_OS_MACOS)
    // The FSEvents watch of watchSyncCreations, or null.
    std::unique_ptr<SyncCreationWatch> creationWatch;
#endif

    void stopWatchingSyncCreations()
    {
#ifdef Q_OS_LINUX
        if (creationWatch >= 0)
            ::close(creationWatch);
        creationWatch = -1;
#elif defined(Q_OS_MACOS)
        creationWatch.reset();
#endif
    }
};

class ConnectedSetup : public QObject
{
    Q_OBJECT

public:
    ConnectedSetup()
    {
        QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, u"127.0.0.1"_s, fixture.unexpectedPort()));
        if (!indexDir.isValid())
            qFatal("Could not create a disposable search index folder");
        fixture.searchIndexFolder = indexDir.path();
        if (!joplinServer.start())
            qFatal("Could not start the fake Joplin Server");
        service = std::make_unique<Api>();
        library = std::make_unique<Library>(service.get(), nullptr, indexDir.path());
        useDisposableServerCredentials();
    }

    ~ConnectedSetup() override
    {
        QNetworkProxy::setApplicationProxy(previousProxy);
    }

    // Builds the API host on a new settings file that holds `settings` before the host reads it.
    Q_INVOKABLE QObject *createApiSettingsFixture(const QVariantMap &settings = {})
    {
        apiDirectory = std::make_unique<QTemporaryDir>();
        if (!apiDirectory->isValid())
            return nullptr;
        apiPreferences = std::make_unique<QSettings>(apiDirectory->filePath(u"settings.ini"_s), QSettings::IniFormat);
        for (const auto &[key, value] : settings.asKeyValueRange())
            apiPreferences->setValue(key, value);
        const FaristolServerPaths paths{apiDirectory->filePath(u"clients.json"_s),
                                        apiDirectory->filePath(u"tls/certificate.pem"_s),
                                        apiDirectory->filePath(u"tls/key.pem"_s)};
        apiHost = std::make_unique<FaristolApiHost>(*library, paths, *apiPreferences);
        return apiHost.get();
    }

    Q_INVOKABLE QUrl apiConnectionExportUrl() const
    {
        return QUrl::fromLocalFile(apiDirectory->filePath(u"connection.json"_s));
    }

    Q_INVOKABLE QString readApiConnectionExport() const
    {
        QFile file(apiConnectionExportUrl().toLocalFile());
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    }

    Q_INVOKABLE bool removeApiSettingsFixture()
    {
        if (!apiDirectory)
            return true;
        apiHost.reset();
        apiPreferences.reset();
        const auto directory = apiDirectory->path();
        apiDirectory.reset();
        return !QFileInfo::exists(directory);
    }

    Q_INVOKABLE void recordApiMutation(const QString &clientId, const QString &itemId)
    {
        apiHost->recordMutation({clientId, FaristolApiMutation::Operation::UpdateNote, itemId, FaristolApiMutation::Outcome::Succeeded});
    }

    Q_INVOKABLE bool restartScratchpadFixture(bool removeTemporaryFiles)
    {
        // The test destroys its window first. Destroy the backend and close its index before
        // simulating temporary-file removal and opening a fresh backend.
        const auto directory = scratchpadDirectory();
        engine->rootContext()->setContextProperty(u"library"_s, static_cast<QObject *>(nullptr));
        library.reset();
        const auto removed = !removeTemporaryFiles || (QDir(directory).removeRecursively() && !QFileInfo::exists(directory));
        library = std::make_unique<Library>(service.get(), nullptr, indexDir.path());
        useDisposableServerCredentials();
        engine->rootContext()->setContextProperty(u"library"_s, library.get());
        engine->rootContext()->setContextProperty(u"aboutInfo"_s, &aboutInfo);
        return removed;
    }

    Q_INVOKABLE bool scratchpadAttachmentMatches(const QString &url, const QString &originalUrl) const
    {
        const QFileInfo stored(QUrl(url).toLocalFile());
        const QFileInfo original(QUrl(originalUrl).toLocalFile());
        const QFileInfo directory(scratchpadDirectory());
        const auto shared =
            QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
        if (directory.permissions() & shared || !stored.canonicalFilePath().startsWith(directory.canonicalFilePath() + u'/')
            || stored.fileName() != original.fileName())
            return false;
        QFile saved(stored.filePath()), dropped(original.filePath());
        return saved.open(QIODevice::ReadOnly) && dropped.open(QIODevice::ReadOnly) && saved.readAll() == dropped.readAll();
    }

public Q_SLOTS:
    void qmlEngineAvailable(QQmlEngine *engine)
    {
        this->engine = engine;
        if (!settingsDir.isValid())
            qFatal("Could not create disposable Faristol settings");
#ifdef Q_OS_MACOS
        // The native format on macOS is CFPreferences, which ignores setPath: every test process
        // would share the user's preferences domain, and read the global domain's keys as
        // fallbacks. INI files in settingsDir keep each process's settings disposable and its own.
        QSettings::setDefaultFormat(QSettings::IniFormat);
#endif
        QSettings::setPath(QSettings::defaultFormat(), QSettings::UserScope, settingsDir.path());
        QDesktopServices::setUrlHandler(u"joplin"_s, this, "openNote");
        // Web links record the URL in the fixture instead of starting a browser.
        QDesktopServices::setUrlHandler(u"https"_s, this, "openNote");
        // Attachments that Faristol hands to the default application record their file URL (JOPL-0129).
        QDesktopServices::setUrlHandler(u"file"_s, this, "openNote");
        // Product QML reads `library`. Test files bind `harnessService` and
        // `harnessFixture` to TestCase properties so qmllint can resolve them.
        // `service` is the REST source that `library` routes to once it connects.
        engine->rootContext()->setContextProperty(u"library"_s, library.get());
        engine->rootContext()->setContextProperty(u"aboutInfo"_s, &aboutInfo);
        engine->rootContext()->setContextProperty(u"service"_s, service.get());
        engine->rootContext()->setContextProperty(u"fixture"_s, &fixture);
        engine->rootContext()->setContextProperty(u"harnessService"_s, service.get());
        engine->rootContext()->setContextProperty(u"harnessFixture"_s, &fixture);
        // The loopback fake Joplin Server (joplinserverfixture.h). Test files bind it as
        // `readonly property var joplinServer: harnessJoplinServer`.
        engine->rootContext()->setContextProperty(u"harnessJoplinServer"_s, &joplinServer);
        engine->rootContext()->setContextProperty(u"harnessScratchpad"_s, this);
        engine->rootContext()->setContextProperty(u"harnessApiSettings"_s, this);
        engine->rootContext()->setContextProperty(u"mono"_s, u"monospace"_s);
        // The app's own startup path, which shows progress and builds Main in slices (JOPL-0229).
        engine->rootContext()->setContextProperty(u"harnessStartup"_s, new WindowStartup(engine, engine));
    }

    void cleanupTestCase()
    {
        fixture.recordAnnouncements(false);
        QDesktopServices::unsetUrlHandler(u"joplin"_s);
        QDesktopServices::unsetUrlHandler(u"https"_s);
        QDesktopServices::unsetUrlHandler(u"file"_s);
    }

    void openNote(const QUrl &url)
    {
        fixture.setHandoff(url);
    }

private:
    QString scratchpadDirectory() const
    {
        return indexDir.filePath(u"scratchpad"_s);
    }

    // Joplin Server sign-ins go to owner-only files in the disposable folder, never to the OS
    // keyring or the user's data folder. With no keyring the store keeps no password, as the
    // fallback store does, so an expired session asks for the password again.
    void useDisposableServerCredentials()
    {
        library->setServerCredentials(std::make_unique<JoplinServerCredentials>(indexDir.filePath(u"joplin-server"_s), nullptr));
    }

    QQmlEngine *engine = nullptr;
    QTemporaryDir settingsDir;
    QTemporaryDir indexDir;
    ConnectedFixture fixture;
    FaristolTest::JoplinServerFixture joplinServer;
    AboutInfo aboutInfo;
    QNetworkProxy previousProxy = QNetworkProxy::applicationProxy();
    std::unique_ptr<Api> service;
    std::unique_ptr<Library> library;
    std::unique_ptr<QTemporaryDir> apiDirectory;
    std::unique_ptr<QSettings> apiPreferences;
    std::unique_ptr<FaristolApiHost> apiHost;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(u"Faristol tests"_s);
    app.setOrganizationDomain(u"faristol.test"_s);
    app.setApplicationVersion(QStringLiteral(FARISTOL_VERSION_STRING));
    ConnectedSetup setup;
    return quick_test_main_with_setup(argc, argv, "faristol_connected", nullptr, &setup);
}

#include "connectedtest.moc"
