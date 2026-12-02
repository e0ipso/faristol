#include "SyncFolderSource.h"
#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
// Joplin item types (BaseModel.ts).
constexpr int noteType = 1;
constexpr int folderType = 2;
// A larger file is not a note that Folio can show. It is skipped like a malformed file.
constexpr qint64 maxItemSize = 32 * 1024 * 1024;
// Encrypted data that Folio cannot read. It never reaches QML.
const auto cipherText = u"encryption_cipher_text"_s;

// Joplin writes these properties as `YYYY-MM-DDTHH:mm:ss.SSSZ`, and 0 as an empty value.
const QStringList timeFields{u"created_time"_s, u"updated_time"_s, u"sync_time"_s, u"user_created_time"_s, u"user_updated_time"_s};
// Whole-number properties that Folio reads. Joplin writes null as an empty value.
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

std::optional<SyncFolderSource::Item> SyncFolderSource::parseItem(const QByteArray &content, const QString &id)
{
    // BaseItem.unserialize: properties are read upward from the last line up to the first blank
    // line. The first line above them is the title, the next line is skipped, and the rest is
    // the body of a note.
    const auto lines = QString::fromUtf8(content).split(u'\n');
    QVariantMap fields;
    qsizetype end = lines.size();
    while (end > 0) {
        const auto line = lines.at(end - 1).trimmed();
        --end;
        if (line.isEmpty())
            break;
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
    if (!fields.contains(u"type_"_s) || fields.value(u"id"_s).toString() != id || !itemId().match(id).hasMatch())
        return std::nullopt;

    Item item;
    item.type = fields.value(u"type_"_s).toInt();
    if (end > 0)
        fields.insert(u"title"_s, lines.at(0));
    else
        fields.insert(u"title"_s, QString());
    if (item.type == noteType)
        fields.insert(u"body"_s, end > 2 ? lines.mid(2, end - 2).join(u'\n') : QString());
    item.fields = fields;
    return item;
}

void SyncFolderSource::open(const QString &folder)
{
    close();
    path = folder;
    // Main.qml resets its lists after openSyncFolder returns, so the library arrives later.
    QMetaObject::invokeMethod(
        this,
        [this, folder, expected = generation]() {
            if (expected == generation)
                load(folder);
        },
        Qt::QueuedConnection);
}

void SyncFolderSource::close()
{
    ++generation;
    path.clear();
    folders.clear();
    notes.clear();
    skipped = 0;
}

void SyncFolderSource::load(const QString &folder)
{
    // Only root files are items. locks/, .resource/, temp/ and other directories are never read.
    const auto entries = QDir(folder).entryInfoList(QDir::Files | QDir::System | QDir::Hidden, QDir::Name);
    for (const auto &entry : entries) {
        const auto name = entry.fileName();
        if (!itemFileName().match(name).hasMatch())
            continue;
        const auto content = readItemFile(entry);
        const auto item = content ? parseItem(*content, name.chopped(3)) : std::nullopt;
        if (!item) {
            ++skipped;
            continue;
        }
        const auto id = item->fields.value(u"id"_s).toString();
        if (item->type == folderType) {
            auto row = item->fields;
            row.remove(cipherText);
            if (flag(row, u"encryption_applied"_s))
                row.insert(u"title"_s, tr("Encrypted notebook"));
            folders.insert(id, row);
        } else if (item->type == noteType) {
            notes.insert(id, item->fields);
        }
    }

    listLibrary(
        [this](QVariantList listedFolders, QVariantList listedNotes) {
            const auto count = skipped;
            Q_EMIT libraryReady(listedFolders, listedNotes);
            searchBodies(listedNotes);
            if (count == 1)
                Q_EMIT failed(tr("Folio skipped 1 file in the sync folder because it is not a valid Joplin item."));
            else if (count > 1)
                Q_EMIT failed(tr("Folio skipped %1 files in the sync folder because they are not valid Joplin items.").arg(count));
        },
        [this](QString reason) {
            Q_EMIT failed(reason);
        });
}

void SyncFolderSource::listFolders(RowsReady ready, Failure)
{
    ready(sortedFolders(folders));
}

void SyncFolderSource::listNotes(RowsReady ready, Failure)
{
    // Trashed notes and conflict copies stay out of notebooks, as in Joplin Desktop. Both can
    // still be opened by ID.
    QVariantList rows;
    for (const auto &note : std::as_const(notes)) {
        if (flag(note, u"deleted_time"_s) || flag(note, u"is_conflict"_s))
            continue;
        auto row = forReader(note);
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
    ready(rows);
}

void SyncFolderSource::searchBodies(QVariantList rows)
{
    QVariantMap bodies;
    for (const auto &row : std::as_const(rows)) {
        const auto id = row.toMap().value(u"id"_s).toString();
        const auto found = notes.constFind(id);
        if (found == notes.cend())
            continue;
        const auto note = forReader(*found);
        if (note.contains(u"body"_s) && !flag(note, u"deleted_time"_s))
            bodies.insert(id, searchBodyEntry(note));
    }
    if (!bodies.isEmpty())
        Q_EMIT searchBodiesReady(bodies);
    Q_EMIT searchLoadFinished(true);
}

void SyncFolderSource::retrySearchLoad()
{
    // Every body was read with the library, so no read is left to retry.
    Q_EMIT searchLoadFinished(true);
}

std::optional<QVariantMap> SyncFolderSource::readNote(const QString &id) const
{
    // The ID comes from QML, so it must be an item ID before it becomes part of a path.
    if (path.isEmpty() || !itemId().match(id).hasMatch())
        return std::nullopt;
    const auto content = readItemFile(QFileInfo(QDir(path).filePath(id + u".md"_s)));
    const auto item = content ? parseItem(*content, id) : std::nullopt;
    if (!item || item->type != noteType)
        return std::nullopt;
    return forReader(item->fields);
}

void SyncFolderSource::loadNote(QString id, int requestId)
{
    const auto note = readNote(id);
    if (!note) {
        Q_EMIT noteOpenFailed(requestId, tr("Folio cannot read this note from the sync folder. It may have been deleted or changed by another app."));
        return;
    }
    Q_EMIT noteReady(requestId, *note);
}

void SyncFolderSource::previewNote(QString id, int requestId)
{
    auto note = readNote(id);
    if (!note) {
        Q_EMIT notePreviewFailed(requestId, tr("Folio cannot read this note from the sync folder. It may have been deleted or changed by another app."));
        return;
    }
    if (flag(*note, u"deleted_time"_s))
        note->remove(u"body"_s);
    Q_EMIT notePreviewReady(requestId, *note);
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

void SyncFolderSource::savePreflight(const QString &, const QString &, qint64, std::function<void()>)
{
    Q_EMIT failed(tr("Folio cannot save notes to the sync folder yet. Edit this note in Joplin Desktop."));
}

void SyncFolderSource::saveNote(QString folder, QVariantMap original, QVariantMap)
{
    // The source is read-only, so the preflight always refuses.
    savePreflight(folder, original.value(u"id"_s).toString(), original.value(u"updated_time"_s).toLongLong(), {});
}

void SyncFolderSource::discardCreateDraft()
{
    // The source never creates notes, so no draft remains.
}

bool SyncFolderSource::editable(const QVariantMap &) const
{
    return false;
}

// Applies the reader rules of the other sources: no body for encrypted or locked notes, or for
// markup Folio cannot show. An encrypted note shows as locked, with no content.
QVariantMap SyncFolderSource::forReader(QVariantMap note) const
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
    // The folder source saves nothing, so a note with no other reason is read-only as part of the library.
    const auto reason = readOnlyReason(locked, markup, flag(note, u"deleted_time"_s), !note.value(u"share_id"_s).toString().isEmpty());
    note.insert(u"editable"_s, false);
    note.insert(u"read_only_reason"_s, reason.isEmpty() ? u"library"_s : reason);
    return note;
}
