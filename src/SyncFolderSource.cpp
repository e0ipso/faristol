#include "SyncFolderSource.h"
#include "SearchIndex.h"
#include "SyncFolderCache.h"
#include "SyncTarget.h"
#include <QBuffer>
#include <QCollator>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMutexLocker>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QThreadPool>
#include <QTimeZone>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <filesystem>
#include <limits>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

using namespace Qt::StringLiterals;

namespace
{
// Joplin item types (BaseModel.ts).
constexpr int noteType = 1;
constexpr int folderType = 2;
constexpr int resourceType = 4;
// A larger file is not a note that Faristol can show. It is skipped like a malformed file.
constexpr qint64 maxItemSize = 32 * 1024 * 1024;
// Encrypted data that Faristol cannot read. It never reaches QML.
const auto cipherText = u"encryption_cipher_text"_s;
// Joplin reads a file only when its mtime differs from the one it recorded. File systems may
// keep the mtime to the second, so a write moves it forward by at least this much.
constexpr qint64 mtimeStep = 1000;
// Faristol's temporary files. Joplin reads only root files named <id>.md as items.
const auto tempDirName = u"temp"_s;
const auto tempSuffix = u".faristol-tmp-"_s;
// The folder of resource blobs: .resource/<id>, without an extension.
const auto resourceDirName = u".resource"_s;

// Joplin writes these properties as `YYYY-MM-DDTHH:mm:ss.SSSZ`, and 0 as an empty value.
const QStringList timeFields{u"created_time"_s, u"updated_time"_s, u"sync_time"_s, u"user_created_time"_s, u"user_updated_time"_s};
// Whole-number properties that Faristol reads. Joplin writes null as an empty value.
const QStringList integerFields{u"type_"_s,
                                u"deleted_time"_s,
                                u"is_conflict"_s,
                                u"encryption_applied"_s,
                                u"is_locked"_s,
                                u"markup_language"_s,
                                u"is_todo"_s,
                                u"todo_completed"_s,
                                u"todo_due"_s,
                                u"is_shared"_s};

const QRegularExpression &itemId()
{
    static const QRegularExpression pattern(u"^[0-9a-fA-F]{32}$"_s);
    return pattern;
}

const QRegularExpression &itemFileName()
{
    static const QRegularExpression pattern(u"^[0-9a-fA-F]{32}\\.md$"_s);
    return pattern;
}

// Reverses Joplin's escaping of a property value, in the order BaseItem.unserialize_format uses.
QString unescapeValue(QString value)
{
    value.replace(u"\\n"_s, u"\n"_s);
    value.replace(u"\\r"_s, u"\r"_s);
    value.replace(u"\\\n"_s, u"\\n"_s);
    value.replace(u"\\\r"_s, u"\\r"_s);
    return value;
}

std::optional<qint64> integerValue(const QString &value)
{
    if (value.isEmpty())
        return 0;
    bool number = false;
    const auto result = value.toLongLong(&number);
    return number ? std::optional(result) : std::nullopt;
}

std::optional<qint64> timeValue(const QString &value)
{
    if (value.isEmpty())
        return 0;
    const auto time = QDateTime::fromString(value, Qt::ISODateWithMs);
    return time.isValid() ? std::optional(time.toMSecsSinceEpoch()) : std::nullopt;
}

bool flag(const QVariantMap &item, const QString &key)
{
    return item.value(key).toLongLong() != 0;
}

// Reads a regular file of at most maxItemSize bytes. Symbolic links are not item files.
std::optional<QByteArray> readItemFile(const QFileInfo &info)
{
    if (info.isSymLink() || !info.isFile() || info.size() > maxItemSize)
        return std::nullopt;
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    auto content = file.read(maxItemSize + 1);
    if (content.size() > maxItemSize)
        return std::nullopt;
    return content;
}

// Joplin's time format: `YYYY-MM-DDTHH:mm:ss.SSSZ` in UTC.
QString joplinTime(qint64 time)
{
    return QDateTime::fromMSecsSinceEpoch(time, QTimeZone::UTC).toString(Qt::ISODateWithMs);
}

// The next `updated_time` of an item: now, but always later than the item's current times.
qint64 nextTime(const QVariantMap &fields)
{
    const auto previous = std::max(fields.value(u"updated_time"_s).toLongLong(), fields.value(u"user_updated_time"_s).toLongLong());
    return std::max(QDateTime::currentMSecsSinceEpoch(), previous + 1);
}

// The parts of an item file, split as BaseItem.unserialize reads them. `properties` keeps each
// property line exactly as it is in the file.
struct ItemText {
    QString title;
    QString body;
    QStringList properties;
};

std::optional<ItemText> splitItem(const QByteArray &content)
{
    const auto lines = QString::fromUtf8(content).split(u'\n');
    qsizetype start = lines.size();
    while (start > 0 && !lines.at(start - 1).trimmed().isEmpty())
        --start;
    // `start - 1` is the blank line above the properties. A note without a title line above it
    // is not one that Faristol writes.
    const auto blank = start - 1;
    if (blank < 1 || start == lines.size())
        return std::nullopt;
    return ItemText{lines.at(0), blank > 2 ? lines.mid(2, blank - 2).join(u'\n') : QString(), lines.mid(start)};
}

// BaseItem.serialize: the title, the body when it is not empty, then the properties, with a
// blank line between them and no newline at the end.
QByteArray serializeItem(const ItemText &item)
{
    QStringList parts{item.title};
    if (!item.body.isEmpty())
        parts.append(item.body);
    parts.append(item.properties.join(u'\n'));
    return parts.join(u"\n\n"_s).toUtf8();
}

// Replaces the value of the property `key`, or adds it above the last property, `type_`.
void setItemProperty(QStringList &properties, const QString &key, const QString &value)
{
    const auto line = key + u": "_s + value;
    for (auto &property : properties) {
        if (property.left(property.indexOf(u':')).trimmed() == key) {
            property = line;
            return;
        }
    }
    properties.insert(std::max<qsizetype>(properties.size() - 1, 0), line);
}

// A title is one line in the item file.
bool validTitle(const QString &title)
{
    return !title.contains(u'\n') && !title.contains(u'\r');
}

QByteArray newFolderContent(const QString &id, const QString &parent, const QString &title, qint64 time)
{
    const auto stamp = joplinTime(time);
    return serializeItem({title,
                          {},
                          {u"id: "_s + id,
                           u"created_time: "_s + stamp,
                           u"updated_time: "_s + stamp,
                           u"user_created_time: "_s + stamp,
                           u"user_updated_time: "_s + stamp,
                           u"encryption_cipher_text: "_s,
                           u"encryption_applied: 0"_s,
                           u"parent_id: "_s + parent,
                           u"is_shared: 0"_s,
                           u"share_id: "_s,
                           u"master_key_id: "_s,
                           u"icon: "_s,
                           u"user_data: "_s,
                           u"deleted_time: 0"_s,
                           u"type_: 2"_s}});
}

QVariantList sortedFolders(const QHash<QString, QVariantMap> &folders)
{
    QVariantList rows;
    for (const auto &folder : folders) {
        if (!flag(folder, u"deleted_time"_s))
            rows.append(folder);
    }
    QCollator collator;
    std::sort(rows.begin(), rows.end(), [&collator](const QVariant &a, const QVariant &b) {
        const auto left = a.toMap();
        const auto right = b.toMap();
        const auto order = collator.compare(left.value(u"title"_s).toString(), right.value(u"title"_s).toString());
        return order ? order < 0 : left.value(u"id"_s).toString() < right.value(u"id"_s).toString();
    });
    return rows;
}
}

namespace
{
// BaseItem.unserialize: properties are read upward from the last line up to the first blank
// line. Returns the properties and sets `end` to the index of that blank line, or 0 when every
// line is a property. `complete` is false when the lines ran out before a blank line, so the
// lines may be only the end of a file. Returns nothing when a property line is not valid.
std::optional<QVariantMap> parseProperties(const QStringList &lines, qsizetype &end, bool &complete)
{
    QVariantMap fields;
    end = lines.size();
    complete = false;
    while (end > 0) {
        const auto line = lines.at(end - 1).trimmed();
        --end;
        if (line.isEmpty()) {
            complete = true;
            break;
        }
        const auto colon = line.indexOf(u':');
        if (colon < 0)
            return std::nullopt;
        const auto key = line.left(colon).trimmed();
        const auto raw = line.mid(colon + 1).trimmed();
        if (timeFields.contains(key)) {
            const auto time = timeValue(raw);
            if (!time)
                return std::nullopt;
            fields.insert(key, *time);
        } else if (integerFields.contains(key)) {
            const auto number = integerValue(raw);
            if (!number)
                return std::nullopt;
            fields.insert(key, *number);
        } else {
            fields.insert(key, unescapeValue(raw));
        }
    }
    return fields;
}

bool validFields(const QVariantMap &fields, const QString &id)
{
    return fields.contains(u"type_"_s) && fields.value(u"id"_s).toString() == id && itemId().match(id).hasMatch();
}

// A larger item file is read in two parts for its metadata: the first line, which is the title,
// and the end of the file, which holds the properties (JOPL-0208).
constexpr qint64 metadataPart = 4096;

// Reads the title and the properties of the item file `info` without its body, so the library
// loads in a time that does not grow with the size of the bodies (JOPL-0208). The result is
// parseItem's, without the body of a note. A file whose title line or property block does not
// fit in metadataPart bytes is read whole.
std::optional<SyncFolderSource::Item> readItemMetadata(const QFileInfo &info, const QString &id)
{
    const auto whole = [&info, &id]() -> std::optional<SyncFolderSource::Item> {
        const auto content = readItemFile(info);
        auto item = content ? SyncFolderSource::parseItem(*content, id) : std::nullopt;
        if (item)
            item->fields.remove(u"body"_s);
        return item;
    };
    if (info.isSymLink() || !info.isFile() || info.size() > maxItemSize)
        return std::nullopt;
    if (info.size() <= 2 * metadataPart)
        return whole();
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const auto head = file.read(metadataPart);
    const auto titleEnd = head.indexOf('\n');
    if (titleEnd < 0 || !file.seek(file.size() - metadataPart))
        return whole();
    const auto tail = file.read(metadataPart);
    // The first line of the tail may start inside a line, so only the lines after it are read.
    const auto firstLine = tail.indexOf('\n');
    if (firstLine < 0)
        return whole();
    const auto lines = QString::fromUtf8(tail.mid(firstLine + 1)).split(u'\n');
    qsizetype end = 0;
    bool complete = false;
    auto fields = parseProperties(lines, end, complete);
    if (fields && !complete)
        return whole();
    if (!fields || !validFields(*fields, id))
        return std::nullopt;
    SyncFolderSource::Item item;
    item.type = fields->value(u"type_"_s).toInt();
    fields->insert(u"title"_s, QString::fromUtf8(head.left(titleEnd)));
    item.fields = std::move(*fields);
    return item;
}
}

std::optional<SyncFolderSource::Item> SyncFolderSource::parseItem(const QByteArray &content, const QString &id)
{
    // The first line above the properties is the title, the next line is skipped, and the rest
    // is the body of a note.
    const auto lines = QString::fromUtf8(content).split(u'\n');
    qsizetype end = 0;
    bool complete = false;
    auto fields = parseProperties(lines, end, complete);
    if (!fields || !validFields(*fields, id))
        return std::nullopt;

    Item item;
    item.type = fields->value(u"type_"_s).toInt();
    if (end > 0)
        fields->insert(u"title"_s, lines.at(0));
    else
        fields->insert(u"title"_s, QString());
    if (item.type == noteType)
        fields->insert(u"body"_s, end > 2 ? lines.mid(2, end - 2).join(u'\n') : QString());
    item.fields = std::move(*fields);
    return item;
}

SyncFolderSource::~SyncFolderSource()
{
    close();
}

void SyncFolderSource::setCacheDirectory(const QString &directory)
{
    cacheDirectory = directory;
}

void SyncFolderSource::open(const QString &folder, bool canWrite)
{
    close();
    path = folder;
    writable = canWrite;
    started = false;
    checking = false;
    // Main.qml resets its lists after openSyncFolder returns. The watcher reports the read through
    // the event loop, so the library always arrives later.
    auto promise = std::make_shared<QPromise<ScanPart>>();
    promise->start();
    auto *watcher = new QFutureWatcher<ScanPart>(this);
    reading = watcher;
    connect(watcher, &QFutureWatcherBase::resultsReadyAt, this, [this, watcher, expected = generation](int begin, int end) {
        for (int index = begin; index < end; ++index) {
            if (watcher != reading || expected != generation || watcher->isCanceled())
                return;
            apply(watcher->resultAt(index));
        }
    });
    connect(watcher, &QFutureWatcherBase::finished, watcher, &QObject::deleteLater);
    // The worker reports how many item files it has read. Progress reaches the GUI thread at most
    // a few times a second. A check of the cached library shows no progress.
    auto report = [this, watcher]() {
        if (watcher == reading && !checking)
            Q_EMIT loadProgress(true, watcher->progressValue(), watcher->progressMaximum());
    };
    connect(watcher, &QFutureWatcherBase::progressRangeChanged, this, report);
    connect(watcher, &QFutureWatcherBase::progressValueChanged, this, report);
    Q_EMIT loadProgress(true, 0, 0);
    watcher->setFuture(promise->future());
    // The worker gets only the paths and the promise, never this object.
    QThreadPool::globalInstance()->start([promise, folder, canWrite, cacheFile = SyncFolderCache::fileFor(cacheDirectory, folder)]() {
        scan(folder, canWrite, cacheFile, *promise);
        promise->finish();
    });
}

void SyncFolderSource::close()
{
    ++generation;
    if (reading) {
        // The worker stops at its next file. A result it still reports is never used.
        reading->cancel();
        reading->deleteLater();
        reading = nullptr;
        Q_EMIT loadProgress(false, 0, 0);
    }
    if (searching) {
        searching->cancel();
        searching->deleteLater();
        searching = nullptr;
    }
    // A resource delete that has not removed a file yet stops; its answer is false.
    for (auto *watcher : std::as_const(deleting))
        watcher->cancel();
    searchFailed.clear();
    writtenDuringSearch.clear();
    opened.clear();
    path.clear();
    writable = false;
    unconfirmedCreate.clear();
    folders.clear();
    notes.clear();
    skipped = 0;
}

namespace
{
// A cold read sends what it found at most this often, so the shelf fills while it reads.
constexpr qint64 foundInterval = 100;

// The cache entry of the item file `info`, parsed again.
SyncFolderCache::Entry readEntry(const QFileInfo &info, const QString &id)
{
    SyncFolderCache::Entry entry{info.size(), info.lastModified().toMSecsSinceEpoch(), 0, {}};
    auto item = readItemMetadata(info, id);
    if (!item)
        return entry;
    entry.type = item->type;
    // Encrypted data never reaches QML, so the cache does not keep it either.
    if (item->type == folderType || item->type == noteType) {
        entry.fields = std::move(item->fields);
        entry.fields.remove(cipherText);
    }
    return entry;
}

// Adds the notebook or note of `entry` to `part`. Returns false for any other file.
template<typename Part>
bool addEntry(Part &part, const QString &id, const SyncFolderCache::Entry &entry)
{
    if (entry.type == folderType) {
        auto row = entry.fields;
        if (flag(row, u"encryption_applied"_s))
            row.insert(u"title"_s, SyncFolderSource::tr("Encrypted notebook"));
        part.folders.insert(id, row);
        return true;
    }
    if (entry.type == noteType) {
        part.notes.insert(id, entry.fields);
        return true;
    }
    return false;
}

int skippedFiles(const SyncFolderCache::Entries &entries)
{
    return int(std::count_if(entries.cbegin(), entries.cend(), [](const SyncFolderCache::Entry &entry) {
        return entry.type == 0;
    }));
}
}

void SyncFolderSource::listPart(ScanPart &part, bool canWrite)
{
    part.hidden = part.removed;
    part.folderRows = sortedFolders(part.folders);
    for (auto folder = part.folders.cbegin(); folder != part.folders.cend(); ++folder) {
        if (flag(*folder, u"deleted_time"_s))
            part.hidden.append(folder.key());
    }
    part.noteRows = noteRows(part.notes, canWrite);
    for (auto note = part.notes.cbegin(); note != part.notes.cend(); ++note) {
        if (!listed(*note))
            part.hidden.append(note.key());
    }
}

void SyncFolderSource::scan(const QString &folder, bool canWrite, const QString &cacheFile, QPromise<ScanPart> &promise)
{
    const auto cached = SyncFolderCache::read(cacheFile, folder);
    if (cached) {
        ScanPart part;
        part.kind = ScanPart::Kind::Cached;
        for (auto entry = cached->cbegin(); entry != cached->cend(); ++entry)
            addEntry(part, entry.key(), *entry);
        part.skipped = skippedFiles(*cached);
        listPart(part, canWrite);
        promise.addResult(std::move(part));
    }
    // Only root files are items. locks/, .resource/, temp/ and other directories are never read.
    auto entries = QDir(folder).entryInfoList(QDir::Files | QDir::System | QDir::Hidden, QDir::Name);
    entries.removeIf([](const QFileInfo &entry) {
        return !itemFileName().match(entry.fileName()).hasMatch();
    });
    promise.setProgressRange(0, int(std::min<qsizetype>(entries.size(), std::numeric_limits<int>::max())));
    SyncFolderCache::Entries current;
    current.reserve(entries.size());
    ScanPart found;
    QElapsedTimer sent;
    sent.start();
    int read = 0;
    for (const auto &info : std::as_const(entries)) {
        if (promise.isCanceled())
            return;
        promise.setProgressValue(int(std::min<qsizetype>(read++, std::numeric_limits<int>::max())));
        const auto id = info.fileName().chopped(3);
        // A file with the cached size and modification time has the cached metadata.
        const auto known = cached ? cached->constFind(id) : SyncFolderCache::Entries::const_iterator();
        if (cached && known != cached->cend() && known->size == info.size() && known->modified == info.lastModified().toMSecsSinceEpoch()) {
            current.insert(id, *known);
            continue;
        }
        const auto entry = readEntry(info, id);
        current.insert(id, entry);
        // A cached item that is no longer a notebook or a note leaves the library.
        if (!addEntry(found, id, entry) && cached && cached->contains(id))
            found.removed.append(id);
        if (!cached && sent.elapsed() >= foundInterval && (!found.folders.isEmpty() || !found.notes.isEmpty())) {
            listPart(found, canWrite);
            promise.addResult(std::exchange(found, {}));
            sent.restart();
        }
    }
    if (promise.isCanceled())
        return;
    // Qt throttles progress, but always sends the maximum, so the status shows the full count.
    promise.setProgressValue(int(std::min<qsizetype>(read, std::numeric_limits<int>::max())));
    if (cached) {
        for (auto entry = cached->cbegin(); entry != cached->cend(); ++entry) {
            if (!current.contains(entry.key()))
                found.removed.append(entry.key());
        }
    }
    found.kind = ScanPart::Kind::Done;
    found.skipped = skippedFiles(current);
    const bool changed = !cached || *cached != current;
    listPart(found, canWrite);
    promise.addResult(std::move(found));
    // The next start opens from the cache. A cache that cannot be written only makes it slower.
    if (changed && !cacheFile.isEmpty() && !SyncFolderCache::write(cacheFile, folder, current))
        qWarning("Sync folder: the metadata cache could not be written");
}

void SyncFolderSource::apply(const ScanPart &part)
{
    // The worker listed the rows, so the GUI thread only keeps the items and passes the rows on.
    for (const auto &id : part.removed) {
        folders.remove(id);
        notes.remove(id);
        opened.remove(id);
    }
    folders.insert(part.folders);
    for (auto note = part.notes.cbegin(); note != part.notes.cend(); ++note) {
        notes.insert(note.key(), *note);
        if (part.kind != ScanPart::Kind::Cached)
            opened.remove(note.key());
    }
    const auto &folderRows = part.folderRows;
    const auto &noteRowList = part.noteRows;
    const auto &removed = part.hidden;

    if (part.kind == ScanPart::Kind::Cached) {
        // The cached library shows at once; the check runs without progress (JOPL-0211).
        checking = true;
        Q_EMIT loadProgress(false, 0, 0);
    }
    // A receiver may open another library; then this read is over.
    const auto expected = generation;
    if (!started) {
        started = true;
        Q_EMIT libraryStarted(folderRows, noteRowList);
    } else if (!folderRows.isEmpty() || !noteRowList.isEmpty() || !removed.isEmpty()) {
        Q_EMIT libraryChanged(folderRows, noteRowList, removed);
    }
    if (part.kind != ScanPart::Kind::Done || expected != generation)
        return;

    reading = nullptr;
    skipped = part.skipped;
    if (!checking)
        Q_EMIT loadProgress(false, 0, 0);
    checking = false;
    const auto count = skipped;
    Q_EMIT libraryListed();
    // The body read needs only the IDs; sorting every row here would block the window.
    QStringList ids;
    ids.reserve(notes.size());
    for (auto note = notes.cbegin(); note != notes.cend(); ++note) {
        if (listed(*note) && !flag(*note, u"encryption_applied"_s) && !flag(*note, u"is_locked"_s))
            ids.append(note.key());
    }
    readSearchBodies(ids);
    if (count == 1)
        Q_EMIT failed(tr("Faristol skipped 1 file in the sync folder because it is not a valid Joplin item."));
    else if (count > 1)
        Q_EMIT failed(tr("Faristol skipped %1 files in the sync folder because they are not valid Joplin items.").arg(count));
}

void SyncFolderSource::listFolders(RowsReady ready, Failure)
{
    ready(sortedFolders(folders));
}

void SyncFolderSource::listNotes(RowsReady ready, Failure)
{
    ready(noteRows(notes, writable));
}

bool SyncFolderSource::listed(const QVariantMap &note)
{
    return !flag(note, u"deleted_time"_s) && !flag(note, u"is_conflict"_s);
}

QVariantList SyncFolderSource::noteRows(const QHash<QString, QVariantMap> &items, bool canWrite)
{
    // Trashed notes and conflict copies stay out of notebooks, as in Joplin Desktop. Both can
    // still be opened by ID.
    QVariantList rows;
    for (const auto &note : items) {
        if (!listed(note))
            continue;
        auto row = forReader(note, canWrite);
        row.remove(u"body"_s);
        rows.append(row);
    }
    std::sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        const auto left = a.toMap();
        const auto right = b.toMap();
        const auto leftTime = left.value(u"updated_time"_s).toLongLong();
        const auto rightTime = right.value(u"updated_time"_s).toLongLong();
        return leftTime != rightTime ? leftTime > rightTime : left.value(u"id"_s).toString() < right.value(u"id"_s).toString();
    });
    return rows;
}

void SyncFolderSource::searchBodies(QVariantList rows)
{
    // The bodies are read on a worker thread, a batch at a time, and only the window keeps them
    // (JOPL-0208). Notes whose rows say they have no readable body are not read.
    QStringList ids;
    for (const auto &row : std::as_const(rows)) {
        const auto note = row.toMap();
        if (!flag(note, u"encryption_applied"_s) && !flag(note, u"is_locked"_s) && !flag(note, u"deleted_time"_s))
            ids.append(note.value(u"id"_s).toString());
    }
    readSearchBodies(ids);
}

void SyncFolderSource::readSearchBodies(const QStringList &ids)
{
    if (searching) {
        searching->cancel();
        searching->deleteLater();
        searching = nullptr;
    }
    searchFailed.clear();
    writtenDuringSearch.clear();
    auto batches = std::make_shared<BodyBatches>();
    auto promise = std::make_shared<QPromise<void>>();
    promise->start();
    auto *watcher = new QFutureWatcher<void>(this);
    searching = watcher;
    // The worker wakes the GUI thread through its progress; each wake-up emits what it has read.
    connect(watcher, &QFutureWatcherBase::progressValueChanged, this, [this, watcher, batches]() {
        if (watcher == searching)
            emitSearchBatch(*batches);
    });
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, batches, expected = generation]() {
        watcher->deleteLater();
        if (watcher != searching || expected != generation || watcher->isCanceled())
            return;
        searching = nullptr;
        emitSearchBatch(*batches);
        writtenDuringSearch.clear();
        Q_EMIT searchLoadFinished(searchFailed.isEmpty());
    });
    watcher->setFuture(promise->future());
    QThreadPool::globalInstance()->start([promise, batches, ids, folder = path, canWrite = writable, known = indexedStamps]() {
        readBodies(folder, canWrite, ids, known, *batches, *promise);
        promise->finish();
    });
}

void SyncFolderSource::readBodies(const QString &folder,
                                  bool canWrite,
                                  const QStringList &ids,
                                  const std::shared_ptr<const IndexStamps> &known,
                                  BodyBatches &batches,
                                  QPromise<void> &promise)
{
    promise.setProgressRange(0, int(std::min<qsizetype>(ids.size(), std::numeric_limits<int>::max())));
    const QDir root(folder);
    int read = 0;
    for (const auto &id : ids) {
        if (promise.isCanceled())
            return;
        const QFileInfo info(root.filePath(id + u".md"_s));
        // The stamp is taken before the read, so a file that changes during the read is read
        // again next time (JOPL-0209). A note the search index holds at this stamp is not read.
        const auto noteStamp = indexStamp(info);
        if (known && info.isFile() && known->unchanged(id, noteStamp)) {
            promise.setProgressValue(int(std::min<qsizetype>(++read, std::numeric_limits<int>::max())));
            continue;
        }
        const auto content = readItemFile(info);
        const auto item = content ? parseItem(*content, id) : std::nullopt;
        {
            const QMutexLocker lock(&batches.mutex);
            if (!item || item->type != noteType) {
                // A file that is gone was deleted after the library loaded; any other file may be
                // readable on a retry.
                (info.exists() || info.isSymLink() ? batches.failed : batches.removed).append(id);
            } else {
                const auto note = forReader(item->fields, canWrite);
                if (note.contains(u"body"_s) && !flag(note, u"deleted_time"_s)) {
                    auto entry = searchBodyEntry(note);
                    entry.insert(u"stamp"_s, noteStamp);
                    batches.bodies.insert(id, entry);
                }
            }
        }
        promise.setProgressValue(int(std::min<qsizetype>(++read, std::numeric_limits<int>::max())));
    }
}

void SyncFolderSource::emitSearchBatch(BodyBatches &batches)
{
    QVariantMap bodies;
    QStringList removed;
    {
        const QMutexLocker lock(&batches.mutex);
        bodies = std::exchange(batches.bodies, {});
        removed = std::exchange(batches.removed, {});
        searchFailed.append(std::exchange(batches.failed, {}));
    }
    // A worker can finish reading an older file before a confirmed save reaches the index.
    // Its queued batch must not put that older body back.
    if (!writtenDuringSearch.isEmpty()) {
        const QDir root(path);
        for (auto body = bodies.begin(); body != bodies.end();) {
            if (writtenDuringSearch.contains(body.key())
                && body->toMap().value(u"stamp"_s).toString() != indexStamp(QFileInfo(root.filePath(body.key() + u".md"_s))))
                body = bodies.erase(body);
            else
                ++body;
        }
        const auto written = [this, &root](const QString &id) {
            return writtenDuringSearch.contains(id) && QFileInfo(root.filePath(id + u".md"_s)).isFile();
        };
        removed.removeIf(written);
        searchFailed.removeIf(written);
    }
    if (!removed.isEmpty()) {
        for (const auto &id : std::as_const(removed)) {
            notes.remove(id);
            opened.remove(id);
        }
        Q_EMIT searchNotesReconciled({}, removed);
    }
    if (!bodies.isEmpty())
        Q_EMIT searchBodiesReady(bodies);
}

void SyncFolderSource::retrySearchLoad()
{
    if (searching || searchFailed.isEmpty()) {
        if (!searching)
            Q_EMIT searchLoadFinished(true);
        return;
    }
    readSearchBodies(std::exchange(searchFailed, {}));
}

std::optional<NoteCache::Stamp> SyncFolderSource::noteFile(const QString &id, QFileInfo &info) const
{
    // The ID comes from QML, so it must be an item ID before it becomes part of a path.
    if (path.isEmpty() || !itemId().match(id).hasMatch())
        return std::nullopt;
    info = QFileInfo(QDir(path).filePath(id + u".md"_s));
    if (info.isSymLink() || !info.isFile())
        return std::nullopt;
    return stamp(info);
}

NoteCache::Stamp SyncFolderSource::stamp(const QFileInfo &info)
{
    return {info.size(), info.lastModified().toMSecsSinceEpoch()};
}

QString SyncFolderSource::indexStamp(const QFileInfo &info)
{
    const auto file = stamp(info);
    return u"file:%1:%2"_s.arg(file.size).arg(file.modified);
}

void SyncFolderSource::readNote(const QString &id, std::function<void(std::optional<QVariantMap>)> done)
{
    // A note is read on a worker thread, so a large one does not block the window. The answer
    // always waits for the event loop. An unchanged file that was read recently comes from the
    // cache.
    QFileInfo info;
    const auto expected = noteFile(id, info);
    auto cached = expected ? opened.find(id, *expected) : std::nullopt;
    if (!expected || cached) {
        QTimer::singleShot(0, this, [this, done, note = std::move(cached), expected = generation]() {
            if (expected == generation)
                done(note ? std::optional(forReader(*note)) : std::nullopt);
        });
        return;
    }
    auto promise = std::make_shared<QPromise<NoteRead>>();
    promise->start();
    auto *watcher = new QFutureWatcher<NoteRead>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, id, done, expected = generation]() {
        watcher->deleteLater();
        if (expected != generation)
            return;
        const auto read = watcher->result();
        if (!read.item || read.item->type != noteType) {
            opened.remove(id);
            done(std::nullopt);
            return;
        }
        if (read.stamp)
            opened.insert(id, *read.stamp, read.item->fields);
        else
            opened.remove(id);
        done(forReader(read.item->fields));
    });
    watcher->setFuture(promise->future());
    QThreadPool::globalInstance()->start([promise, info, id]() {
        promise->addResult(readNoteFile(info, id));
        promise->finish();
    });
}

SyncFolderSource::NoteRead SyncFolderSource::readNoteFile(const QFileInfo &file, const QString &id)
{
    const QFileInfo before(file.filePath());
    const auto content = readItemFile(before);
    NoteRead read{content ? parseItem(*content, id) : std::nullopt, std::nullopt};
    // A file that changed during the read gets no stamp, so the cache does not keep it.
    const QFileInfo after(file.filePath());
    if (read.item && stamp(after) == stamp(before) && before.size() == content->size())
        read.stamp = stamp(before);
    return read;
}

void SyncFolderSource::loadNote(QString id, int requestId)
{
    readNote(id, [this, requestId](std::optional<QVariantMap> note) {
        if (!note) {
            Q_EMIT noteOpenFailed(requestId, tr("Faristol cannot read this note from the sync folder. It may have been deleted or changed by another app."));
            return;
        }
        Q_EMIT noteReady(requestId, *note);
    });
}

void SyncFolderSource::previewNote(QString id, int requestId)
{
    readNote(id, [this, requestId](std::optional<QVariantMap> note) {
        if (!note) {
            Q_EMIT notePreviewFailed(requestId, tr("Faristol cannot read this note from the sync folder. It may have been deleted or changed by another app."));
            return;
        }
        if (flag(*note, u"deleted_time"_s))
            note->remove(u"body"_s);
        Q_EMIT notePreviewReady(requestId, *note);
    });
}

void SyncFolderSource::loadNotebook(QString id, int requestId)
{
    const auto found = folders.constFind(id);
    if (found == folders.cend() || flag(*found, u"deleted_time"_s)) {
        Q_EMIT notebookResolved(requestId, {}, tr("Could not load this note’s notebook from the sync folder."));
        return;
    }
    Q_EMIT notebookResolved(requestId, *found, {});
}

std::optional<SyncFolderSource::ItemFile> SyncFolderSource::readTarget(const QString &id) const
{
    if (!path.isEmpty() && itemId().match(id).hasMatch()) {
        const QFileInfo file(QDir(path).filePath(id + u".md"_s));
        if (const auto content = readItemFile(file)) {
            if (auto item = parseItem(*content, id))
                return ItemFile{file, *content, std::move(*item)};
        }
    }
    return std::nullopt;
}

bool SyncFolderSource::writableNotebook(const QString &id, bool notebookWrite) const
{
    const auto found = readTarget(id);
    return found && found->item.type == folderType && !flag(found->item.fields, u"deleted_time"_s) && !flag(found->item.fields, u"encryption_applied"_s)
        && (!notebookWrite || (!flag(found->item.fields, u"is_shared"_s) && !flag(found->item.fields, u"is_locked"_s)))
        && found->item.fields.value(u"share_id"_s).toString().isEmpty();
}

void SyncFolderSource::saveNote(QString folder, QVariantMap original, QVariantMap edits)
{
    const auto id = original.value(u"id"_s).toString();
    writeNote(
        {std::move(folder), id, std::move(original), std::move(edits), {}, false},
        [] {
            return true;
        },
        [this](const WriteResult &result) {
            emitSaveResult(result);
        });
}

bool SyncFolderSource::supportsApiWrites() const
{
    return true;
}

QString SyncFolderSource::noteFilePath(const QString &id) const
{
    if (path.isEmpty() || !itemId().match(id).hasMatch())
        return {};
    const QFileInfo file(QDir(path).filePath(id + u".md"_s));
    return file.isFile() ? file.filePath() : QString();
}

QByteArray SyncFolderSource::mutationIdentity() const
{
    const auto folder = path.isEmpty() ? QString() : QFileInfo(path).canonicalFilePath();
    return folder.isEmpty() ? QByteArray() : "folder:" + QFile::encodeName(folder);
}

void SyncFolderSource::verifyApiNotebookPath(NotebookPath path, StillCurrent current, PathVerified done)
{
    if (!current()) {
        done(false);
        return;
    }
    for (const auto &[id, parent] : path) {
        const auto item = readTarget(id);
        if (!item || item->item.type != folderType || flag(item->item.fields, u"deleted_time"_s)
            || item->item.fields.value(u"parent_id"_s).toString() != parent) {
            done(false);
            return;
        }
    }
    done(true);
}

void SyncFolderSource::readNoteForWrite(const QString &id, StillCurrent current, WriteDone done)
{
    const auto note = current() ? readTarget(id) : std::nullopt;
    if (note && note->item.type == noteType)
        done({WriteStatus::Confirmed, forReader(note->item.fields), {}});
    else if (!current())
        done({WriteStatus::LibraryChanged, {}, tr("The selected sync folder changed.")});
    else if (const QFileInfo file(QDir(path).filePath(id + u".md"_s)); file.exists() || file.isSymLink())
        done({WriteStatus::BackendUnavailable, {}, tr("The note could not be verified in the sync folder.")});
    else
        done({WriteStatus::ItemNotFound, {}, tr("The note is unavailable.")});
}

void SyncFolderSource::readNotebookForWrite(const QString &id, StillCurrent current, WriteDone done)
{
    if (!current()) {
        done({WriteStatus::LibraryChanged, {}, {}});
        return;
    }
    const auto item = readTarget(id);
    if (!item || item->item.type != folderType || flag(item->item.fields, u"deleted_time"_s))
        done({WriteStatus::ItemNotFound, {}, {}});
    else
        done({WriteStatus::Confirmed, item->item.fields, {}});
}

void SyncFolderSource::readNotebookTree(StillCurrent current, NotebookTreeDone done)
{
    readApiTree(false, std::move(current), std::move(done));
}

void SyncFolderSource::readTrashTree(StillCurrent current, NotebookTreeDone done)
{
    readApiTree(true, std::move(current), std::move(done));
}

void SyncFolderSource::readApiTree(bool includeTrash, StillCurrent current, NotebookTreeDone done)
{
    auto promise = std::make_shared<QPromise<std::optional<NotebookTree>>>();
    auto *watcher = new QFutureWatcher<std::optional<NotebookTree>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, current, done, expected = generation] {
        auto tree = watcher->result();
        watcher->deleteLater();
        if (!current() || expected != generation)
            done(WriteStatus::LibraryChanged, {});
        else if (!tree)
            done(WriteStatus::BackendUnavailable, {});
        else
            done(WriteStatus::Confirmed, std::move(*tree));
    });
    watcher->setFuture(promise->future());
    QThreadPool::globalInstance()->start([promise, folder = path, includeTrash] {
        promise->start();
        NotebookTree tree;
        const QDir root(folder);
        const auto files = root.entryInfoList(QDir::Files | QDir::System | QDir::Hidden, QDir::NoSort);
        if (!root.exists() || !root.isReadable()) {
            promise->addResult(std::nullopt);
            promise->finish();
            return;
        }
        for (const auto &file : files) {
            if (!itemFileName().match(file.fileName()).hasMatch())
                continue;
            auto item = readItemMetadata(file, file.completeBaseName());
            if (!item) {
                promise->addResult(std::nullopt);
                promise->finish();
                return;
            }
            if (!includeTrash && flag(item->fields, u"deleted_time"_s))
                continue;
            if (item->type == folderType)
                tree.folders.append(std::move(item->fields));
            else if (item->type == noteType)
                tree.notes.append(std::move(item->fields));
        }
        tree.completeTrashInventory = includeTrash;
        promise->addResult(std::optional(std::move(tree)));
        promise->finish();
    });
}

void SyncFolderSource::readTrashItem(bool notebook, const QString &id, StillCurrent current, WriteDone done)
{
    if (!notebook) {
        readNoteForWrite(id, std::move(current), std::move(done));
        return;
    }
    if (!current()) {
        done({WriteStatus::LibraryChanged, {}, {}});
        return;
    }
    const auto item = readTarget(id);
    if (!item || item->item.type != folderType)
        done({WriteStatus::ItemNotFound, {}, {}});
    else
        done({WriteStatus::Confirmed, item->item.fields, {}});
}

SyncFolderSource::WriteStatus SyncFolderSource::trashWriteStatus() const
{
    if (!writable)
        return WriteStatus::ReadOnly;
    return SyncTarget::writeProblem(path).isEmpty() ? WriteStatus::Confirmed : WriteStatus::BackendUnavailable;
}

void SyncFolderSource::writeTrashItem(const TrashStep &step, StillCurrent current, WriteDone done)
{
    if (!current()) {
        done({WriteStatus::LibraryChanged, {}, {}});
        return;
    }
    if (const auto status = trashWriteStatus(); status != WriteStatus::Confirmed) {
        done({status, {}, {}});
        return;
    }
    const auto before = readTarget(step.id);
    const auto type = step.notebook ? folderType : noteType;
    if (!before || before->item.type != type || noteETag(step.notebook ? before->item.fields : forReader(before->item.fields)) != step.before) {
        done({WriteStatus::RecoveryRequired, {}, {}});
        return;
    }
    auto item = splitItem(before->content);
    if (!item) {
        done({WriteStatus::RecoveryRequired, {}, {}});
        return;
    }
    setItemProperty(item->properties, u"deleted_time"_s, QString::number(step.deletedTime));
    if (step.parent != step.originalParent)
        setItemProperty(item->properties, u"parent_id"_s, step.parent);
    const auto stamp = joplinTime(step.updatedTime);
    setItemProperty(item->properties, u"updated_time"_s, stamp);
    setItemProperty(item->properties, u"user_updated_time"_s, stamp);
    const auto content = serializeItem(*item);
    const auto planned = parseItem(content, step.id);
    if (content.size() > maxItemSize || !planned || noteETag(step.notebook ? planned->fields : forReader(planned->fields)) != step.after) {
        done({WriteStatus::RecoveryRequired, {}, {}});
        return;
    }
    done(commitItem(step.id, content, before->file, before->content, type));
}

void SyncFolderSource::writeNotebook(const QString &id, const QVariantMap &edits, const QByteArray &ifMatch, StillCurrent current, WriteDone done)
{
    if (!current()) {
        done({WriteStatus::LibraryChanged, {}, {}});
        return;
    }
    if (const auto problem = SyncTarget::writeProblem(path); !problem.isEmpty()) {
        done({WriteStatus::BackendUnavailable, {}, problem});
        return;
    }
    if (!writable) {
        done({WriteStatus::ReadOnly, {}, {}});
        return;
    }
    const auto before = readTarget(id);
    if (!before || before->item.type != folderType) {
        done({WriteStatus::ItemNotFound, {}, {}});
        return;
    }
    if (noteETag(before->item.fields) != ifMatch) {
        done({WriteStatus::StaleRevision, {}, {}});
        return;
    }
    auto item = splitItem(before->content);
    const auto title = edits.value(u"title"_s, before->item.fields.value(u"title"_s)).toString();
    if (!item || title.isEmpty() || !validTitle(title)) {
        done({WriteStatus::InvalidRequest, {}, {}});
        return;
    }
    item->title = title;
    const auto parent = edits.constFind(u"parent_id"_s);
    if (parent != edits.cend()) {
        if (!parent->toString().isEmpty() && !writableNotebook(parent->toString(), true)) {
            done({WriteStatus::InvalidParent, {}, {}});
            return;
        }
        setItemProperty(item->properties, u"parent_id"_s, parent->toString());
    }
    const auto stamp = joplinTime(nextTime(before->item.fields));
    setItemProperty(item->properties, u"updated_time"_s, stamp);
    setItemProperty(item->properties, u"user_updated_time"_s, stamp);
    const auto content = serializeItem(*item);
    if (content.size() > maxItemSize) {
        done({WriteStatus::PayloadTooLarge, {}, {}});
        return;
    }
    done(commitItem(id, content, before->file, before->content, folderType));
}

void SyncFolderSource::writePlannedCreate(PlannedCreate plan, bool confirmOnly, StillCurrent current, WriteDone done)
{
    if (!current()) {
        done({WriteStatus::LibraryChanged, {}, tr("The selected sync folder changed.")});
        return;
    }
    const auto problem = SyncTarget::writeProblem(path);
    if (!problem.isEmpty())
        done({WriteStatus::BackendUnavailable, {}, problem});
    else if (!writable)
        done({WriteStatus::ReadOnly, {}, tr("Faristol cannot write to this sync folder.")});
    else if (!validTitle(plan.title))
        done({WriteStatus::InvalidRequest, {}, tr("An item title cannot contain a line break.")});
    else if (plan.kind == CreateKind::Attachment)
        done(storePlannedResource(plan, confirmOnly));
    else
        done(storePlannedItem(plan));
}

SyncFolderSource::WriteResult SyncFolderSource::storePlannedItem(const PlannedCreate &plan)
{
    const bool notebook = plan.kind == CreateKind::Notebook;
    const auto type = notebook ? folderType : noteType;
    const QFileInfo file(QDir(path).filePath(plan.id + u".md"_s));
    if (file.exists() || file.isSymLink()) {
        const auto existing = readTarget(plan.id);
        if (existing && existing->item.type == type) {
            const auto &fields = existing->item.fields;
            const bool matches = fields.value(u"parent_id"_s).toString() == plan.parent && fields.value(u"title"_s).toString() == plan.title
                && !flag(fields, u"deleted_time"_s) && !flag(fields, u"encryption_applied"_s) && fields.value(u"share_id"_s).toString().isEmpty()
                && (notebook ? !flag(fields, u"is_shared"_s) && !flag(fields, u"is_locked"_s)
                             : forReader(fields).value(u"editable"_s).toBool() && fields.value(u"body"_s).toString() == plan.body);
            if (matches)
                return acceptStoredItem(plan.id, existing->item);
        }
        return {WriteStatus::RecoveryRequired, {}, tr("The planned item ID is occupied by a different sync item.")};
    }

    if ((!notebook || !plan.parent.isEmpty()) && !writableNotebook(plan.parent, notebook))
        return {WriteStatus::InvalidParent, {}, tr("The destination notebook could not be verified in the sync folder.")};
    const auto time = QDateTime::currentMSecsSinceEpoch();
    const auto content =
        notebook ? newFolderContent(plan.id, plan.parent, plan.title, time) : newNoteContent(plan.id, plan.parent, plan.title, plan.body, time);
    if (content.size() > maxItemSize)
        return {WriteStatus::PayloadTooLarge, {}, tr("The item is too large for the sync folder.")};
    return commitItem(plan.id, content, file, {}, type);
}

void SyncFolderSource::writeNote(NoteWrite write, StillCurrent, WriteDone done)
{
    // Joplin may have changed the target since it was opened.
    if (!path.isEmpty()) {
        const auto problem = SyncTarget::writeProblem(path);
        if (!problem.isEmpty()) {
            done({WriteStatus::BackendUnavailable, {}, problem});
            return;
        }
    }
    if (!writable) {
        done({WriteStatus::ReadOnly, {}, tr("Faristol cannot save notes to this sync folder. Edit this note in Joplin Desktop.")});
        return;
    }
    if (!write.fromApi) {
        write.edits.remove(u"parent_id"_s);
        if (!write.edits.contains(u"title"_s) && !write.edits.contains(u"body"_s))
            write.edits.clear();
    }
    const auto title = write.edits.value(u"title"_s);
    const auto body = write.edits.value(u"body"_s);
    const bool creating = !write.fromApi && write.original.isEmpty();
    if (write.edits.isEmpty() || (!creating && write.id.isEmpty()) || ((creating || title.isValid()) && title.typeId() != QMetaType::QString)
        || ((creating || body.isValid()) && body.typeId() != QMetaType::QString)) {
        done({WriteStatus::InvalidRequest, {}, tr("The draft is missing its original note or edited content.")});
        return;
    }
    if (!validTitle(title.toString())) {
        done({WriteStatus::InvalidRequest, {}, tr("A note title cannot contain a line break.")});
        return;
    }
    done(creating ? createNote(write.notebook, title.toString(), body.toString()) : updateNote(write));
}

SyncFolderSource::WriteResult SyncFolderSource::updateNote(const NoteWrite &write)
{
    const auto destination = write.edits.value(u"parent_id"_s).toString();
    if (!destination.isEmpty() && !writableNotebook(destination))
        return {WriteStatus::InvalidParent, {}, tr("The destination notebook could not be verified in the sync folder.")};
    const auto note = readTarget(write.id);
    if (!note || note->item.type != noteType)
        return {WriteStatus::ItemNotFound, {}, tr("The draft’s original note could not be verified in its notebook.")};
    const auto &fields = note->item.fields;
    const auto reader = forReader(fields);
    if (write.authorize) {
        const auto status = write.authorize(reader);
        if (status != WriteStatus::Confirmed)
            return {status, {}, {}};
    }
    if (flag(fields, u"encryption_applied"_s))
        return {WriteStatus::ReadOnly, {}, tr("This note is encrypted, so Faristol cannot save it. Edit it in Joplin Desktop.")};
    if (!write.fromApi && (write.original.value(u"parent_id"_s).toString() != write.notebook || flag(fields, u"deleted_time"_s)))
        return {WriteStatus::InvalidRequest, {}, tr("The draft’s original note could not be verified in its notebook.")};
    if (!write.fromApi && fields.value(u"parent_id"_s).toString() != write.notebook)
        return {WriteStatus::StaleRevision, {}, tr("This note moved in the sync folder. Reload to see the current version. Your draft stays available.")};
    if (!matchesRevision(write, reader))
        return {WriteStatus::StaleRevision,
                {},
                tr("This note changed in the sync folder, so Faristol did not save it. Reload to see the current version. Your draft stays available.")};
    if (!reader.value(u"editable"_s).toBool())
        return {WriteStatus::ReadOnly, {}, tr("Faristol cannot save this note. Edit it in Joplin Desktop.")};

    // Keep every field the request did not edit, using the file that passed preflight.
    const auto title = write.edits.value(u"title"_s, fields.value(u"title"_s)).toString();
    const auto body = write.edits.value(u"body"_s, fields.value(u"body"_s)).toString();
    const auto content = editedNoteContent(note->content, title, body, nextTime(fields), destination);
    if (!content)
        return {WriteStatus::InvalidRequest, {}, tr("The draft’s original note could not be verified in its notebook.")};
    return commitNote(write.id, *content, note->file, note->content);
}

SyncFolderSource::WriteResult SyncFolderSource::createNote(const QString &folder, const QString &title, const QString &body)
{
    if (!writableNotebook(folder))
        return {WriteStatus::InvalidParent, {}, tr("The draft’s original notebook could not be verified in the sync folder.")};
    const bool retrying = !unconfirmedCreate.isEmpty();
    const auto id = retrying ? unconfirmedCreate : QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex());
    const QFileInfo file(QDir(path).filePath(id + u".md"_s));
    QByteArray content;
    QByteArray before;
    if (file.exists() || file.isSymLink()) {
        // Only an earlier write of this draft can have made the file.
        const auto earlier = retrying ? readTarget(id) : std::nullopt;
        const bool ours = earlier && earlier->item.type == noteType && earlier->item.fields.value(u"parent_id"_s).toString() == folder
            && forReader(earlier->item.fields).value(u"editable"_s).toBool();
        const auto edited = ours ? editedNoteContent(earlier->content, title, body, nextTime(earlier->item.fields)) : std::nullopt;
        if (!edited)
            return {WriteStatus::WriteUnconfirmed,
                    {},
                    tr("Faristol could not save the new note because its file in the sync folder changed. Copy your draft, then reopen the sync folder.")};
        before = earlier->content;
        content = *edited;
    } else {
        content = newNoteContent(id, folder, title, body, QDateTime::currentMSecsSinceEpoch());
    }
    unconfirmedCreate = id;
    auto result = commitNote(id, content, file, before);
    if (result.status == WriteStatus::Confirmed)
        unconfirmedCreate.clear();
    return result;
}

bool SyncFolderSource::replaceFile(const QString &name, const QByteArray &content, const QFileInfo &previous, std::function<bool()> unchanged) const
{
    QBuffer bytes;
    bytes.setData(content);
    bytes.open(QIODevice::ReadOnly);
    return replaceFile(name, bytes, previous, std::move(unchanged));
}

bool SyncFolderSource::replaceFile(const QString &name, QIODevice &content, const QFileInfo &previous, std::function<bool()> unchanged) const
{
    const QDir root(path);
    const QFileInfo tempDir(root.filePath(tempDirName));
    // The rename must stay on the target's file system, so temp/ must be a real folder in it.
    if (tempDir.isSymLink() || (tempDir.exists() && !tempDir.isDir()) || (!tempDir.exists() && !root.mkdir(tempDirName)))
        return false;
    const bool replacing = previous.exists();
    const auto previousTime = replacing ? previous.lastModified().toMSecsSinceEpoch() : 0;
    const auto time = std::max(QDateTime::currentMSecsSinceEpoch(), previousTime + mtimeStep);

    // A random suffix keeps the name unique. NewOnly never opens a file that exists.
    QFile temp;
    bool opened = false;
    for (int attempt = 0; attempt < 8 && !opened; ++attempt) {
        temp.setFileName(
            QDir(tempDir.filePath()).filePath(QFileInfo(name).fileName() + tempSuffix + QString::number(QRandomGenerator::global()->generate(), 16)));
        opened = temp.open(QIODevice::WriteOnly | QIODevice::NewOnly);
    }
    if (!opened)
        return false;
    // Joplin may read the file at any time, so the file is replaced in one rename.
    bool written = true;
    const qint64 size = content.size();
    qint64 copied = 0;
    while (written && copied < size) {
        const auto bytes = content.read(qMin<qint64>(64 * 1024, size - copied));
        written = !bytes.isEmpty() && temp.write(bytes) == bytes.size();
        copied += bytes.size();
    }
    written = written && temp.flush();
#ifdef Q_OS_UNIX
    written = written && ::fsync(temp.handle()) == 0;
#endif
    if (replacing)
        written = written && temp.setPermissions(previous.permissions());
    written = written && temp.setFileTime(QDateTime::fromMSecsSinceEpoch(time, QTimeZone::UTC), QFileDevice::FileModificationTime);
    temp.close();
    std::error_code error;
    written = written && (!unchanged || unchanged());
    if (written)
        std::filesystem::rename(QFileInfo(temp.fileName()).filesystemFilePath(), QFileInfo(root.filePath(name)).filesystemFilePath(), error);
    if (!written || error) {
        // Joplin never clears temp/, so Faristol removes its own temporary file.
        temp.remove();
        return false;
    }
    return true;
}

SyncFolderSource::WriteResult SyncFolderSource::commitNote(const QString &id, const QByteArray &content, const QFileInfo &previous, const QByteArray &before)
{
    return commitItem(id, content, previous, before, noteType);
}

SyncFolderSource::WriteResult
SyncFolderSource::commitItem(const QString &id, const QByteArray &content, const QFileInfo &previous, const QByteArray &before, int type)
{
    const bool notebook = type == folderType;
    const bool replacing = previous.exists();
    const auto previousTime = replacing ? previous.lastModified().toMSecsSinceEpoch() : 0;
    bool changed = false;
    const auto unchanged = [&]() {
        const QFileInfo target(previous.filePath());
        changed = replacing ? readItemFile(target) != std::optional(before) : target.exists() || target.isSymLink();
        return !changed;
    };
    if (!replaceFile(id + u".md"_s, content, previous, unchanged)) {
        if (changed)
            return {
                WriteStatus::StaleRevision,
                {},
                notebook
                    ? tr("This notebook changed in the sync folder before Faristol could save it.")
                    : tr("This note changed in the sync folder, so Faristol did not save it. Reload to see the current version. Your draft stays available.")};
        return {WriteStatus::BackendUnavailable,
                {},
                notebook
                    ? tr("Faristol could not save the notebook to the sync folder. Check the folder’s permissions and free space.")
                    : tr("Faristol could not save the note to the sync folder. Check the folder’s permissions and free space. Your draft stays available.")};
    }

    // Success means the item file holds exactly what Faristol wrote, as Joplin will read it.
    const QFileInfo result(QDir(path).filePath(id + u".md"_s));
    const auto readBack = readItemFile(result);
    const auto item = readBack && *readBack == content ? parseItem(*readBack, id) : std::nullopt;
    if (!item || item->type != type || result.lastModified().toMSecsSinceEpoch() <= previousTime) {
        if (notebook) {
            const auto reason = replacing
                ? tr("Faristol could not confirm the notebook changes in the sync folder. Check the notebook in Joplin Desktop before you try again.")
                : tr("Faristol could not confirm notebook creation in the sync folder. Check the notebook in Joplin Desktop before you try again.");
            return {WriteStatus::WriteUnconfirmed, {}, reason};
        }
        return {
            WriteStatus::WriteUnconfirmed,
            {},
            tr("Faristol could not confirm the save in the sync folder. Your draft stays available. Check the note in Joplin Desktop before you save again.")};
    }
    return acceptStoredItem(id, *item);
}

SyncFolderSource::WriteResult SyncFolderSource::acceptStoredItem(const QString &id, const Item &item)
{
    if (item.type == folderType) {
        folders.insert(id, item.fields);
        return {WriteStatus::Confirmed, item.fields, {}};
    }
    // The library keeps only metadata; the next open reads the saved file again.
    auto fields = item.fields;
    fields.remove(u"body"_s);
    notes.insert(id, fields);
    opened.remove(id);
    if (searching)
        writtenDuringSearch.insert(id);
    return {WriteStatus::Confirmed, forReader(item.fields), {}};
}

void SyncFolderSource::createResource(QByteArray data, QVariantMap file, int requestId)
{
    // The answer waits for the event loop, as from the other sources.
    QTimer::singleShot(0, this, [this, data, file, requestId, expected = generation]() {
        const auto problem = expected == generation ? SyncTarget::writeProblem(path) : tr("The sync folder closed before Faristol stored the file.");
        const auto resource = problem.isEmpty() ? writeResource(data, file) : QVariantMap{{u"reason"_s, problem}};
        if (resource.contains(u"reason"_s))
            Q_EMIT resourceCreateFailed(requestId, resource.value(u"reason"_s).toString());
        else
            Q_EMIT resourceCreated(requestId, resource);
    });
}

QVariantMap SyncFolderSource::writeResource(const QByteArray &data, const QVariantMap &file) const
{
    auto failure = [](const QString &reason) {
        return QVariantMap{{u"reason"_s, reason}};
    };
    if (!writable || path.isEmpty())
        return failure(tr("Faristol cannot add attachments to this sync folder."));
    const auto unsaved = tr("Faristol could not store the file in the sync folder. Check the folder’s permissions and free space. Your draft stays available.");
    const QDir root(path);
    const QFileInfo blobDir(root.filePath(resourceDirName));
    // The blob is renamed from temp/, so .resource/ must be a real folder in the target too.
    if (blobDir.isSymLink() || (blobDir.exists() && !blobDir.isDir()) || (!blobDir.exists() && !root.mkdir(resourceDirName)))
        return failure(unsaved);
    const auto id = QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex());
    const auto blobName = resourceDirName + u'/' + id;
    const QFileInfo blob(root.filePath(blobName));
    const QFileInfo item(root.filePath(id + u".md"_s));
    if (blob.exists() || blob.isSymLink() || item.exists() || item.isSymLink())
        return failure(unsaved);
    // Joplin uploads the blob before the item, so it never reads an item whose file is missing.
    const auto title = file.value(u"title"_s).toString();
    const auto mime = file.value(u"mime"_s).toString();
    const auto content = newResourceContent(id, title, mime, file.value(u"extension"_s).toString(), data.size(), QDateTime::currentMSecsSinceEpoch());
    if (!replaceFile(blobName, data, {}))
        return failure(unsaved);
    if (!replaceFile(id + u".md"_s, content, {})) {
        QFile::remove(blob.filePath());
        return failure(unsaved);
    }
    // Success means both files hold exactly what Faristol wrote.
    const auto storedBlob = readItemFile(QFileInfo(blob.filePath()));
    const auto storedItem = readItemFile(QFileInfo(item.filePath()));
    const auto parsed = storedItem && *storedItem == content ? parseItem(*storedItem, id) : std::nullopt;
    if (!storedBlob || *storedBlob != data || !parsed || parsed->type != resourceType) {
        QFile::remove(item.filePath());
        QFile::remove(blob.filePath());
        return failure(unsaved);
    }
    return {{u"id"_s, id}, {u"title"_s, parsed->fields.value(u"title"_s)}, {u"mime"_s, mime}};
}

SyncFolderSource::WriteResult SyncFolderSource::storePlannedResource(const PlannedCreate &plan, bool confirmOnly) const
{
    const WriteResult unconfirmed{WriteStatus::WriteUnconfirmed, {}, tr("The sync folder did not confirm the planned attachment.")};
    const WriteResult mismatch{WriteStatus::RecoveryRequired, {}, tr("The planned attachment does not match the stored sync item.")};
    const QDir root(path);
    const QFileInfo blobDir(root.filePath(resourceDirName));
    if (blobDir.isSymLink() || (blobDir.exists() && !blobDir.isDir()))
        return mismatch;
    if (!blobDir.exists() && (confirmOnly || !root.mkdir(resourceDirName)))
        return unconfirmed;
    const QString blobName = resourceDirName + u'/' + plan.id;
    const QString itemName = plan.id + u".md"_s;
    const auto absent = [&root](const QString &name) {
        const QFileInfo file(root.filePath(name));
        return !file.exists() && !file.isSymLink();
    };
    const auto readMetadata = [&]() {
        const auto bytes = readItemFile(QFileInfo(root.filePath(itemName)));
        return bytes ? parseItem(*bytes, plan.id) : std::nullopt;
    };
    const auto matches = [&plan](const std::optional<Item> &item) {
        if (!item || item->type != resourceType)
            return false;
        const auto &fields = item->fields;
        return fields.value(u"title"_s).toString() == plan.title && fields.value(u"mime"_s).toString() == plan.mime
            && fields.value(u"file_extension"_s).toString() == plan.extension && fields.value(u"size"_s).toLongLong() == plan.dataSize()
            && !flag(fields, u"encryption_applied"_s) && !flag(fields, u"encryption_blob_encrypted"_s) && !flag(fields, u"is_locked"_s)
            && fields.value(u"share_id"_s).toString().isEmpty();
    };

    // Both files can independently survive a crash. Verify surviving bytes before filling in a
    // missing item, and never replace a file whose content has changed.
    const bool itemExists = !absent(itemName);
    if (itemExists && !matches(readMetadata()))
        return mismatch;
    if (absent(blobName)) {
        if (confirmOnly || itemExists)
            return mismatch;
        const auto unchanged = [&]() {
            return absent(blobName) && absent(itemName);
        };
        bool stored;
        if (plan.staged.file) {
            QFile staged(plan.staged.file->fileName());
            stored = staged.open(QIODevice::ReadOnly) && replaceFile(blobName, staged, {}, unchanged);
        } else {
            stored = replaceFile(blobName, plan.data, {}, unchanged);
        }
        if (!stored)
            return unconfirmed;
    }
    const QFileInfo blob(root.filePath(blobName));
    if (blob.isSymLink() || !blob.isFile() || blob.size() != plan.dataSize())
        return mismatch;
    QFile contents(blob.filePath());
    if (!contents.open(QIODevice::ReadOnly))
        return unconfirmed;
    QCryptographicHash digest(QCryptographicHash::Sha256);
    if (!digest.addData(&contents))
        return unconfirmed;
    if (digest.result() != plan.dataDigest())
        return mismatch;
    if (!itemExists) {
        if (confirmOnly)
            return mismatch;
        const auto content = newResourceContent(plan.id, plan.title, plan.mime, plan.extension, plan.dataSize(), QDateTime::currentMSecsSinceEpoch());
        if (!replaceFile(itemName, content, {}, [&]() {
                return absent(itemName);
            }))
            return unconfirmed;
    }
    const auto verified = readMetadata();
    if (!matches(verified))
        return unconfirmed;
    return {WriteStatus::Confirmed, {{u"id"_s, plan.id}, {u"title"_s, plan.title}, {u"mime"_s, plan.mime}}, {}};
}

void SyncFolderSource::deleteUnlinkedResource(QString id, QString earlierNote)
{
    // The note to check is the one unconfirmed now: a discardCreateDraft may follow this call.
    QStringList unconfirmed{earlierNote, unconfirmedCreate};
    unconfirmed.removeAll(QString());
    // The check starts after control returns to the event loop, so a close in the same turn
    // drops it before any file is read.
    QTimer::singleShot(0, this, [this, id, expected = generation, unconfirmed]() {
        if (expected != generation) {
            Q_EMIT resourceDeleted(id, false);
            return;
        }
        // Each note file is read to check for a link, so a worker thread does it, as the scan
        // does (JOPL-0218). The worker gets copies of what it reads, never this object.
        auto promise = std::make_shared<QPromise<bool>>();
        promise->start();
        auto *watcher = new QFutureWatcher<bool>(this);
        deleting.append(watcher);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, id, expected]() {
            deleting.removeOne(watcher);
            watcher->deleteLater();
            const bool deleted = expected == generation && !watcher->isCanceled() && watcher->future().resultCount() && watcher->result();
            Q_EMIT resourceDeleted(id, deleted);
        });
        watcher->setFuture(promise->future());
        QThreadPool::globalInstance()->start([promise, folder = path, canWrite = writable, id, unconfirmed, noteIds = notes.keys()]() {
            promise->addResult(removeResource(folder, canWrite, id, unconfirmed, noteIds, *promise));
            promise->finish();
        });
    });
}

QString SyncFolderSource::unconfirmedNote() const
{
    return unconfirmedCreate;
}

bool SyncFolderSource::removeResource(const QString &folder,
                                      bool canWrite,
                                      const QString &id,
                                      const QStringList &unconfirmedNotes,
                                      const QStringList &noteIds,
                                      const QPromise<bool> &promise)
{
    if (!canWrite || folder.isEmpty() || !itemId().match(id).hasMatch())
        return false;
    const QDir root(folder);
    // A note whose save was not confirmed may be in the folder and link the resource.
    for (const auto &unconfirmedNote : unconfirmedNotes) {
        if (!itemId().match(unconfirmedNote).hasMatch())
            return false;
        const QFileInfo note(root.filePath(unconfirmedNote + u".md"_s));
        if (note.exists() || note.isSymLink())
            return false;
    }
    // The library keeps no bodies (JOPL-0208), so each note file is read again: a note may
    // link the resource. A note that cannot be read may link it too.
    const auto link = u":/"_s + id;
    for (const auto &note : noteIds) {
        if (promise.isCanceled())
            return false;
        const QFileInfo file(root.filePath(note + u".md"_s));
        if (!file.exists() && !file.isSymLink())
            continue;
        const auto content = readItemFile(file);
        const auto item = content ? parseItem(*content, note) : std::nullopt;
        if (!item || item->fields.value(u"body"_s).toString().contains(link, Qt::CaseInsensitive))
            return false;
    }
    // A close stops the delete before it removes a file.
    if (promise.isCanceled())
        return false;
    // Only a resource item is deleted, never a note or a notebook.
    const QFileInfo item(root.filePath(id + u".md"_s));
    const auto content = readItemFile(item);
    const auto parsed = content ? parseItem(*content, id) : std::nullopt;
    if (!parsed || parsed->type != resourceType || !QFile::remove(item.filePath()))
        return false;
    // Joplin reads the missing item file as a deleted resource on every client
    // (docs/research/joplin-filesystem-sync.md). The item goes first, so no client reads an item
    // whose file is already gone.
    const QFileInfo blob(root.filePath(resourceDirName + u'/' + id));
    return !(blob.exists() || blob.isSymLink()) || QFile::remove(blob.filePath());
}

void SyncFolderSource::discardCreateDraft()
{
    unconfirmedCreate.clear();
}

void SyncFolderSource::loadResource(QString id)
{
    // Images are read when a note shows them, on the GUI thread; an image is at most
    // maxResourceSize bytes. Other files are only checked here. The answer waits for the event
    // loop, as from the other sources.
    QTimer::singleShot(0, this, [this, id, expected = generation]() {
        if (expected != generation)
            return;
        const auto resource = readResource(id);
        if (resource.contains(u"reason"_s))
            Q_EMIT resourceFailed(id, resource.value(u"title"_s).toString(), resource.value(u"reason"_s).toString());
        else
            Q_EMIT resourceLoaded(id, resource);
    });
}

void SyncFolderSource::readApiAttachment(const QString &id, bool download, StillCurrent current, AttachmentDone done)
{
    if (!current()) {
        done(WriteStatus::LibraryChanged, {}, {});
        return;
    }
    if (!validResourceId(id)) {
        done(WriteStatus::ItemNotFound, {}, {});
        return;
    }
    const QDir folder(path);
    const auto bytes = readItemFile(QFileInfo(folder.filePath(id + u".md"_s)));
    const auto item = bytes ? parseItem(*bytes, id) : std::nullopt;
    const QFileInfo directory(folder.filePath(resourceDirName));
    const QFileInfo blob(folder.filePath(resourceDirName + u'/' + id));
    if (!item || item->type != resourceType || directory.isSymLink() || blob.isSymLink() || !blob.isFile() || flag(item->fields, u"encryption_applied"_s)
        || flag(item->fields, u"encryption_blob_encrypted"_s) || flag(item->fields, u"is_locked"_s)) {
        done(WriteStatus::ItemNotFound, {}, {});
        return;
    }
    auto file = std::make_unique<QFile>(blob.filePath());
    if (!file->open(QIODevice::ReadOnly) || file->peek(5) == "JED01") {
        done(WriteStatus::ItemNotFound, {}, {});
        return;
    }
    auto metadata = resourceEntry(id, item->fields, {});
    metadata.remove(u"data"_s);
    const auto size = file->size();
    const auto mime = metadata.value(u"mime"_s).toString().toLower();
    if (download && size > (readsIntoMemory(mime) ? maxResourceSize : maxAttachmentSize)) {
        done(WriteStatus::AttachmentTooLarge, {}, {});
        return;
    }
    metadata.insert(u"size"_s, size);
    done(WriteStatus::Confirmed, std::move(metadata), download ? std::move(file) : nullptr);
}

QVariantMap SyncFolderSource::readResource(const QString &id) const
{
    auto failure = [](const QString &title, const QString &reason) {
        return QVariantMap{{u"title"_s, title}, {u"reason"_s, reason}};
    };
    if (path.isEmpty() || !itemId().match(id).hasMatch())
        return failure({}, tr("The sync folder has no attachment with this ID."));
    // The resource item <id>.md holds the metadata; .resource/<id>, without an extension, holds
    // the bytes (docs/research/joplin-filesystem-sync.md).
    const QDir folder(path);
    const auto content = readItemFile(QFileInfo(folder.filePath(id + u".md"_s)));
    const auto item = content ? parseItem(*content, id) : std::nullopt;
    if (!item || item->type != resourceType)
        return failure({}, tr("The sync folder has no attachment with this ID."));
    const auto title = resourceEntry(id, item->fields, {}).value(u"title"_s).toString();
    if (flag(item->fields, u"encryption_applied"_s) || flag(item->fields, u"encryption_blob_encrypted"_s))
        return failure(title, tr("This attachment is encrypted."));
    const QFileInfo blob(folder.filePath(u".resource/"_s + id));
    if (!readsIntoMemory(item->fields.value(u"mime"_s).toString()))
        return attachmentFile(id, item->fields, blob, title);
    if (blob.size() > maxResourceSize)
        return failure(title, tr("This attachment is too large to show."));
    const auto data = readItemFile(blob);
    if (!data)
        return failure(title, tr("The sync folder does not have this attachment’s file yet."));
    // An encrypted blob keeps its name and starts with Joplin's encryption header.
    if (data->startsWith("JED01"))
        return failure(title, tr("This attachment is encrypted."));
    return resourceEntry(id, item->fields, *data);
}

QVariantMap SyncFolderSource::attachmentFile(const QString &id, const QVariantMap &fields, const QFileInfo &blob, const QString &title)
{
    // Library copies a video or another file without reading it into memory (JOPL-0184), so only
    // its first bytes are read here.
    auto failure = [&title](const QString &reason) {
        return QVariantMap{{u"title"_s, title}, {u"reason"_s, reason}};
    };
    if (blob.isSymLink() || !blob.isFile())
        return failure(tr("The sync folder does not have this attachment’s file yet."));
    if (blob.size() > maxAttachmentSize)
        return failure(tr("This attachment is too large to show."));
    QFile file(blob.filePath());
    if (!file.open(QIODevice::ReadOnly))
        return failure(tr("The sync folder does not have this attachment’s file yet."));
    if (file.read(5) == "JED01")
        return failure(tr("This attachment is encrypted."));
    return resourceFileEntry(id, fields, blob.filePath(), false);
}

bool SyncFolderSource::editable(const QVariantMap &note) const
{
    return writable && forReader(note).value(u"editable"_s).toBool();
}

QByteArray SyncFolderSource::newNoteContent(const QString &id, const QString &folder, const QString &title, const QString &body, qint64 time)
{
    // The properties of a note that Joplin Desktop 3.7.24 wrote, in its order. Joplin writes an
    // empty value as `key: `.
    const auto stamp = joplinTime(time);
    const QList<std::pair<QString, QString>> values{
        {u"id"_s, id},
        {u"parent_id"_s, folder},
        {u"created_time"_s, stamp},
        {u"updated_time"_s, stamp},
        {u"is_conflict"_s, u"0"_s},
        {u"latitude"_s, u"0.00000000"_s},
        {u"longitude"_s, u"0.00000000"_s},
        {u"altitude"_s, u"0.0000"_s},
        {u"author"_s, {}},
        {u"source_url"_s, {}},
        {u"is_todo"_s, u"0"_s},
        {u"todo_due"_s, u"0"_s},
        {u"todo_completed"_s, u"0"_s},
        {u"source"_s, u"faristol"_s},
        {u"source_application"_s, u"com.canpicasoft.faristol"_s},
        {u"application_data"_s, {}},
        {u"order"_s, QString::number(time)},
        {u"user_created_time"_s, stamp},
        {u"user_updated_time"_s, stamp},
        {u"encryption_cipher_text"_s, {}},
        {u"encryption_applied"_s, u"0"_s},
        {u"markup_language"_s, u"1"_s},
        {u"is_shared"_s, u"0"_s},
        {u"share_id"_s, {}},
        {u"conflict_original_id"_s, {}},
        {u"master_key_id"_s, {}},
        {u"user_data"_s, {}},
        {u"deleted_time"_s, u"0"_s},
        {u"is_locked"_s, u"0"_s},
        {u"extracted_resource_ids"_s, {}},
        {u"type_"_s, QString::number(noteType)},
    };
    ItemText item{title, body, {}};
    for (const auto &[key, value] : values)
        item.properties.append(key + u": "_s + value);
    return serializeItem(item);
}

QByteArray
SyncFolderSource::newResourceContent(const QString &id, const QString &title, const QString &mime, const QString &extension, qint64 size, qint64 time)
{
    // The properties of a resource that Joplin Desktop 3.7.24 wrote, in its order
    // (docs/research/joplin-filesystem-sync.md). Values are those of a new resource.
    const auto stamp = joplinTime(time);
    const QList<std::pair<QString, QString>> values{
        {u"id"_s, id},
        {u"mime"_s, mime},
        {u"filename"_s, {}},
        {u"created_time"_s, stamp},
        {u"updated_time"_s, stamp},
        {u"user_created_time"_s, stamp},
        {u"user_updated_time"_s, stamp},
        {u"file_extension"_s, extension},
        {u"encryption_cipher_text"_s, {}},
        {u"encryption_applied"_s, u"0"_s},
        {u"encryption_blob_encrypted"_s, u"0"_s},
        {u"size"_s, QString::number(size)},
        {u"is_shared"_s, u"0"_s},
        {u"share_id"_s, {}},
        {u"master_key_id"_s, {}},
        {u"user_data"_s, {}},
        {u"blob_updated_time"_s, QString::number(time)},
        {u"ocr_text"_s, {}},
        {u"ocr_details"_s, {}},
        {u"ocr_status"_s, u"0"_s},
        {u"ocr_error"_s, {}},
        {u"ocr_driver_id"_s, u"1"_s},
        {u"is_locked"_s, u"0"_s},
        {u"type_"_s, QString::number(resourceType)},
    };
    // The title is one line of the file.
    auto line = title;
    line.replace(u'\r', u' ').replace(u'\n', u' ');
    ItemText item{line, {}, {}};
    for (const auto &[key, value] : values)
        item.properties.append(key + u": "_s + value);
    return serializeItem(item);
}

std::optional<QByteArray>
SyncFolderSource::editedNoteContent(const QByteArray &content, const QString &title, const QString &body, qint64 time, const QString &parent)
{
    auto item = splitItem(content);
    if (!item || !validTitle(title))
        return std::nullopt;
    item->title = title;
    item->body = body;
    if (!parent.isEmpty())
        setItemProperty(item->properties, u"parent_id"_s, parent);
    setItemProperty(item->properties, u"updated_time"_s, joplinTime(time));
    setItemProperty(item->properties, u"user_updated_time"_s, joplinTime(time));
    return serializeItem(*item);
}

// Applies the reader rules of the other sources: no body for encrypted or locked notes, or for
// markup Faristol cannot show. An encrypted note shows as locked, with no content.
QVariantMap SyncFolderSource::forReader(QVariantMap note) const
{
    return forReader(std::move(note), writable);
}

QVariantMap SyncFolderSource::forReader(QVariantMap note, bool canWrite)
{
    note.remove(cipherText);
    const bool encrypted = flag(note, u"encryption_applied"_s);
    if (encrypted)
        note.insert(u"title"_s, tr("Encrypted note"));
    if (!note.contains(u"markup_language"_s))
        note.insert(u"markup_language"_s, 1);
    const auto markup = note.value(u"markup_language"_s).toInt();
    const bool locked = encrypted || flag(note, u"is_locked"_s);
    if (locked || (markup != 1 && markup != 2))
        note.remove(u"body"_s);
    const auto reason = readOnlyReason(locked, markup, flag(note, u"deleted_time"_s), !note.value(u"share_id"_s).toString().isEmpty());
    // A folder with end-to-end encryption is read-only as a whole.
    note.insert(u"editable"_s, canWrite && reason.isEmpty());
    note.insert(u"read_only_reason"_s, reason.isEmpty() && !canWrite ? u"library"_s : reason);
    return note;
}
