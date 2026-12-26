#include "JoplinServerCache.h"
#include "LibrarySource.h"
#include "OwnerOnlyFile.h"
#include "SearchIndex.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
// The first bytes of library.cache. A change to the stored library changes `format`, so an older
// cache reads as nothing.
constexpr quint32 magic = 0x464a5343; // "FJSC"
constexpr quint32 format = 2;
constexpr auto streamVersion = QDataStream::Qt_6_5;
// A larger library file is not one that Faristol wrote.
constexpr qint64 maxLibrarySize = qint64(1) << 31;
// A larger raw item is not one that the source stores, as on the server.
constexpr qint64 maxItemSize = 32 * 1024 * 1024;
// A body read sends what it has read once a batch reaches either size, so the window gets
// entries while it reads, and the GUI thread gets small batches.
constexpr int batchEntries = 200;
constexpr qint64 batchBytes = 4 * 1024 * 1024;
// The chunk size of a resource file copy.
constexpr qint64 copyChunk = 1024 * 1024;

const auto libraryFile = u"library.cache"_s;
const auto itemsFolder = u"items"_s;
const auto resourcesFolder = u"resources"_s;

QByteArray digest(const QByteArray &payload)
{
    return QCryptographicHash::hash(payload, QCryptographicHash::Sha256);
}

// The account folder and its subfolders, each owner-only. Returns false when one cannot be made or
// another user can read one.
bool prepare(const QString &directory)
{
    const QDir account(directory);
    return OwnerOnlyFile::makePrivateDirectory(QFileInfo(directory).absolutePath()) && OwnerOnlyFile::makePrivateDirectory(directory)
        && OwnerOnlyFile::makePrivateDirectory(account.filePath(itemsFolder)) && OwnerOnlyFile::makePrivateDirectory(account.filePath(resourcesFolder));
}

QString itemPath(const QString &directory, const QString &id)
{
    return QDir(directory).filePath(itemsFolder + u'/' + id + u".md"_s);
}

QString resourcePath(const QString &directory, const QString &id)
{
    return QDir(directory).filePath(resourcesFolder + u'/' + id);
}

std::optional<JoplinServerCache::Item> readItemFile(const QString &directory, const QString &id)
{
    QByteArray content;
    if (!LibrarySource::validResourceId(id) || !OwnerOnlyFile::read(QFileInfo(itemPath(directory, id)), maxItemSize, content))
        return std::nullopt;
    return JoplinItemCodec::parseItem(content, id);
}

std::optional<JoplinServerCache::Library> readLibraryFile(const QString &directory, const QByteArray &account)
{
    const QFileInfo info(QDir(directory).filePath(libraryFile));
    QFile input(info.filePath());
    if (!info.isFile() || !OwnerOnlyFile::isPrivate(info) || info.size() > maxLibrarySize || !input.open(QIODevice::ReadOnly))
        return std::nullopt;
    QDataStream header(&input);
    header.setVersion(streamVersion);
    quint32 fileMagic = 0, fileFormat = 0;
    QByteArray payload, check;
    header >> fileMagic >> fileFormat;
    if (header.status() != QDataStream::Ok || fileMagic != magic || fileFormat != format)
        return std::nullopt;
    header >> payload >> check;
    // The digest covers the whole library, so a damaged file never shows wrong rows.
    if (header.status() != QDataStream::Ok || !input.atEnd() || check != digest(payload))
        return std::nullopt;
    QDataStream stream(payload);
    stream.setVersion(streamVersion);
    QByteArray storedAccount;
    JoplinServerCache::Library library;
    stream >> storedAccount >> library.cursor >> library.encrypted >> library.folders >> library.notes >> library.otherItems >> library.unreadable;
    if (stream.status() != QDataStream::Ok || !stream.atEnd() || storedAccount != account)
        return std::nullopt;
    return library;
}

bool writeLibraryFile(const QString &directory, const QByteArray &account, const JoplinServerCache::Library &library)
{
    QByteArray payload;
    {
        QDataStream stream(&payload, QIODevice::WriteOnly);
        stream.setVersion(streamVersion);
        stream << account << library.cursor << library.encrypted << library.folders << library.notes << library.otherItems << library.unreadable;
        if (stream.status() != QDataStream::Ok)
            return false;
    }
    return OwnerOnlyFile::write(QDir(directory).filePath(libraryFile), [&payload](QIODevice &output) {
        QDataStream stream(&output);
        stream.setVersion(streamVersion);
        stream << magic << format << payload << digest(payload);
        return stream.status() == QDataStream::Ok;
    });
}

// Removes the raw item and the resource file of `id`. Returns false when one of them stays.
bool removeItem(const QString &directory, const QString &id)
{
    if (!LibrarySource::validResourceId(id))
        return true;
    const auto gone = [](const QString &path) {
        return QFile::remove(path) || !QFileInfo::exists(path);
    };
    const bool item = gone(itemPath(directory, id));
    return gone(resourcePath(directory, id)) && item;
}

// An account digest as JoplinServerSource::accountDigest makes it.
bool validAccount(const QByteArray &digest)
{
    return digest.size() == 64 && std::all_of(digest.cbegin(), digest.cend(), [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
           });
}

// Deletes the account folder `directory` in `root`. The cache never writes through a root that is a
// link (prepare), so such a root holds nothing of it. QDir::removeRecursively removes the links
// inside the folder without following them; a link in the folder's place is removed the same way.
void removeAccountFolder(const QString &root, const QString &directory)
{
    if (QFileInfo(root).isSymLink())
        return;
    const QFileInfo folder(directory);
    if (folder.isDir() && !folder.isSymLink())
        QDir(directory).removeRecursively();
    else if (folder.exists() || folder.isSymLink())
        QFile::remove(directory);
}

bool copyFile(const QString &from, const QString &to)
{
    QFile input(from);
    if (!input.open(QIODevice::ReadOnly) || input.size() > LibrarySource::maxAttachmentSize)
        return false;
    return OwnerOnlyFile::write(to, [&input](QIODevice &output) {
        while (!input.atEnd()) {
            const auto chunk = input.read(copyChunk);
            if (chunk.isEmpty() || output.write(chunk) != chunk.size())
                return false;
        }
        return input.error() == QFile::NoError;
    });
}
}

JoplinServerCache::JoplinServerCache(QObject *parent)
    : QObject(parent)
{
    // One thread keeps the jobs in the order of the calls, so a read sees every earlier write.
    worker.setMaxThreadCount(1);
}

JoplinServerCache::~JoplinServerCache()
{
    *cancelled = true;
    worker.waitForDone();
}

void JoplinServerCache::setRoot(const QString &directory)
{
    root = directory;
}

void JoplinServerCache::setAccount(const QByteArray &digest)
{
    *cancelled = true;
    cancelled = std::make_shared<std::atomic_bool>(false);
    accountDigest = root.isEmpty() ? QByteArray() : digest;
    account = accountDigest.isEmpty() ? QString() : QDir(root).filePath(QString::fromLatin1(accountDigest));
}

bool JoplinServerCache::enabled() const
{
    return !account.isEmpty();
}

QString JoplinServerCache::directory() const
{
    return account;
}

void JoplinServerCache::run(std::function<void()> job)
{
    worker.start(std::move(job));
}

void JoplinServerCache::post(std::function<void()> call)
{
    QMetaObject::invokeMethod(this, std::move(call), Qt::QueuedConnection);
}

void JoplinServerCache::readLibrary(Rows rows, LibraryRead done)
{
    run([this, directory = account, digest = accountDigest, rows = std::move(rows), done = std::move(done)]() {
        auto library = directory.isEmpty() ? std::nullopt : readLibraryFile(directory, digest);
        QVariantList folders, notes;
        if (library)
            rows(*library, folders, notes);
        post([done, library = std::move(library), folders = std::move(folders), notes = std::move(notes)]() {
            done(library, folders, notes);
        });
    });
}

void JoplinServerCache::write(Batch batch, std::function<void(bool)> done)
{
    if (account.isEmpty()) {
        if (done)
            post([done = std::move(done)]() {
                done(false);
            });
        return;
    }
    run([this, directory = account, digest = accountDigest, batch = std::move(batch), done = std::move(done)]() {
        auto &failed = unstored[directory];
        const bool prepared = prepare(directory);
        bool stored = prepared;
        const auto record = [&failed, &stored](const QString &id, bool worked) {
            if (worked)
                failed.remove(id);
            else
                failed.insert(id);
            stored = stored && worked;
        };
        for (const auto &id : batch.removed)
            record(id, prepared && removeItem(directory, id));
        for (auto item = batch.items.cbegin(); item != batch.items.cend(); ++item) {
            if (LibrarySource::validResourceId(item.key()))
                record(item.key(), prepared && OwnerOnlyFile::write(itemPath(directory, item.key()), item.value()));
        }
        // The library goes last, and only while no failed step left an item out of date: a cursor
        // never runs ahead of the items it names.
        if (batch.library)
            stored = stored && failed.isEmpty() && writeLibraryFile(directory, digest, *batch.library);
        if (done)
            post([done, stored]() {
                done(stored);
            });
    });
}

void JoplinServerCache::readItem(const QString &id, std::function<void(std::optional<Item>)> done)
{
    run([this, directory = account, id, done = std::move(done)]() {
        auto item = directory.isEmpty() ? std::nullopt : readItemFile(directory, id);
        post([done, item = std::move(item)]() {
            done(item);
        });
    });
}

void JoplinServerCache::readBodies(QList<BodyRequest> notes, std::shared_ptr<const IndexStamps> known, EntryFor entryFor, BodiesRead ready)
{
    run([this, directory = account, notes = std::move(notes), known = std::move(known), entryFor, ready = std::move(ready), stop = cancelled]() {
        QVariantMap entries;
        QStringList missing;
        qint64 bytes = 0;
        const auto send = [this, &ready, &entries, &missing, &bytes](bool finished) {
            post([ready, entries = std::exchange(entries, {}), missing = std::exchange(missing, {}), finished]() {
                ready(entries, missing, finished);
            });
            bytes = 0;
        };
        for (const auto &note : notes) {
            if (*stop)
                return;
            // A note that the search index holds at this stamp is not read (JOPL-0209).
            if (known && known->unchanged(note.id, note.stamp))
                continue;
            const auto item = directory.isEmpty() ? std::nullopt : readItemFile(directory, note.id);
            if (!item || item->type != JoplinItemCodec::noteType) {
                missing.append(note.id);
                continue;
            }
            // A note whose markup the reader cannot show has no body to index.
            const auto entry = entryFor(*item);
            if (entry.isEmpty())
                continue;
            bytes += entry.value(u"body"_s).toString().size() * qint64(sizeof(QChar));
            entries.insert(note.id, entry);
            if (entries.size() >= batchEntries || bytes >= batchBytes)
                send(false);
        }
        send(true);
    });
}

void JoplinServerCache::storeResource(const QString &id, const QByteArray &item, const QByteArray &data)
{
    if (account.isEmpty() || !LibrarySource::validResourceId(id))
        return;
    run([directory = account, id, item, data]() {
        // The file goes first, so a stored item always has its current file.
        if (prepare(directory) && OwnerOnlyFile::write(resourcePath(directory, id), data))
            OwnerOnlyFile::write(itemPath(directory, id), item);
    });
}

void JoplinServerCache::storeResourceFile(const QString &id, const QByteArray &item, const QString &file, std::function<void()> stored)
{
    if (account.isEmpty() || !LibrarySource::validResourceId(id)) {
        post(std::move(stored));
        return;
    }
    run([this, directory = account, id, item, file, stored = std::move(stored)]() {
        if (prepare(directory) && copyFile(file, resourcePath(directory, id)))
            OwnerOnlyFile::write(itemPath(directory, id), item);
        post(stored);
    });
}

void JoplinServerCache::readResource(const QString &id, std::function<void(Resource)> done)
{
    run([this, directory = account, id, done = std::move(done)]() {
        Resource resource;
        resource.item = directory.isEmpty() ? std::nullopt : readItemFile(directory, id);
        if (resource.item && resource.item->type == JoplinItemCodec::resourceType) {
            const QFileInfo blob(resourcePath(directory, id));
            if (LibrarySource::readsIntoMemory(resource.item->fields.value(u"mime"_s).toString())) {
                if (!OwnerOnlyFile::read(blob, LibrarySource::maxResourceSize, resource.data))
                    resource.data.clear();
            } else if (blob.isFile() && OwnerOnlyFile::isPrivate(blob) && blob.size() <= LibrarySource::maxAttachmentSize) {
                resource.file = blob.filePath();
            }
        }
        post([done, resource = std::move(resource)]() {
            done(resource);
        });
    });
}

void JoplinServerCache::removeAccount(const QByteArray &digest)
{
    if (root.isEmpty() || !validAccount(digest))
        return;
    // A later job of the current account would make its folder again.
    if (digest == accountDigest)
        setAccount({});
    run([this, root = root, directory = QDir(root).filePath(QString::fromLatin1(digest))]() {
        removeAccountFolder(root, directory);
        unstored.remove(directory);
    });
}
