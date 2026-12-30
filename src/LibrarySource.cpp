#include "LibrarySource.h"
#include "SearchIndex.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QScopedValueRollback>

using namespace Qt::StringLiterals;

qint64 LibrarySource::PlannedCreate::dataSize() const
{
    return staged.file ? staged.file->size() : data.size();
}

QByteArray LibrarySource::PlannedCreate::dataDigest() const
{
    return staged.file ? staged.digest : QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

QByteArray LibrarySource::noteETag(const QVariantMap &note)
{
    const auto representation = QJsonDocument::fromVariant(note).toJson(QJsonDocument::Compact);
    return '"' + QCryptographicHash::hash(representation, QCryptographicHash::Sha256).toHex() + '"';
}

void LibrarySource::readTrashTree(StillCurrent, NotebookTreeDone done)
{
    done(WriteStatus::BackendUnavailable, {});
}

void LibrarySource::syncLibrary(ShownRows, StillCurrent, SyncDone done)
{
    done(tr("Faristol cannot sync this library."));
}

void LibrarySource::resumeListing()
{
}

void LibrarySource::readTrashItem(bool, const QString &, StillCurrent, WriteDone done)
{
    done({WriteStatus::BackendUnavailable, {}, {}});
}

void LibrarySource::readTrashMember(bool, const QString &, StillCurrent, WriteDone done)
{
    done({WriteStatus::BackendUnavailable, {}, {}});
}

void LibrarySource::writeTrashItem(const TrashStep &, StillCurrent, WriteDone done)
{
    done({WriteStatus::BackendUnavailable, {}, {}});
}

LibrarySource::WriteStatus LibrarySource::trashWriteStatus() const
{
    return WriteStatus::Confirmed;
}

QByteArray LibrarySource::trashProof(QVariantMap item, bool) const
{
    return noteETag(item);
}

QByteArray LibrarySource::plannedTrashProof(QVariantMap item, const TrashStep &step) const
{
    item.insert(u"parent_id"_s, step.parent);
    item.insert(u"deleted_time"_s, step.deletedTime);
    item.insert(u"updated_time"_s, step.updatedTime);
    item.insert(u"user_updated_time"_s, step.updatedTime);
    if (!step.notebook) {
        item.insert(u"editable"_s, step.deletedTime == 0);
        item.insert(u"read_only_reason"_s, step.deletedTime == 0 ? QString() : u"trash"_s);
    }
    return trashProof(std::move(item), step.notebook);
}

bool LibrarySource::matchesTrashStep(const QVariantMap &item, const TrashStep &step) const
{
    if (!step.confirmed.isEmpty())
        return noteETag(item) == step.confirmed;
    return item.value(u"updated_time"_s).toLongLong() > step.previousTime && trashProof(item, step.notebook) == step.after;
}

bool LibrarySource::matchesRevision(const NoteWrite &write, const QVariantMap &note)
{
    if (write.fromApi)
        return write.ifMatch == noteETag(note);
    const auto version = write.original.value(u"updated_time"_s).toLongLong();
    return version > 0 && version == note.value(u"updated_time"_s).toLongLong()
        && write.original.value(u"title"_s).toString() == note.value(u"title"_s).toString()
        && write.original.value(u"body"_s).toString() == note.value(u"body"_s).toString();
}

LibrarySource::Capabilities LibrarySource::capabilities() const
{
    return {};
}

bool LibrarySource::supportsApiWrites() const
{
    return false;
}

QString LibrarySource::noteFilePath(const QString &) const
{
    return {};
}

QByteArray LibrarySource::mutationIdentity() const
{
    return {};
}

void LibrarySource::writePlannedCreate(PlannedCreate, bool, StillCurrent, WriteDone done)
{
    done({WriteStatus::BackendUnavailable, {}, tr("The selected library does not support this write.")});
}

void LibrarySource::readNoteForWrite(const QString &, StillCurrent, WriteDone done)
{
    done({WriteStatus::BackendUnavailable, {}, tr("The selected library does not support this write.")});
}

void LibrarySource::readNotebookForWrite(const QString &, StillCurrent, WriteDone done)
{
    done({WriteStatus::BackendUnavailable, {}, {}});
}

void LibrarySource::readNotebookTree(StillCurrent, NotebookTreeDone done)
{
    done(WriteStatus::BackendUnavailable, {});
}

void LibrarySource::writeNotebook(const QString &, const QVariantMap &, const QByteArray &, StillCurrent, WriteDone done)
{
    done({WriteStatus::BackendUnavailable, {}, {}});
}

void LibrarySource::verifyApiNotebookPath(NotebookPath, StillCurrent, PathVerified done)
{
    done(WriteStatus::ItemNotFound);
}

bool LibrarySource::collectingLocalSave() const
{
    return collectingSave;
}

void LibrarySource::writeNote(NoteWrite write, StillCurrent, WriteDone done)
{
    WriteResult result{WriteStatus::BackendUnavailable, {}, tr("Faristol could not save this note.")};
    {
        const QScopedValueRollback collecting(collectingSave, true);
        const auto success = connect(this, &LibrarySource::saved, this, [&result](const QVariantMap &note) {
            result = {WriteStatus::Confirmed, note, {}};
        });
        const auto conflict = connect(this, &LibrarySource::saveConflict, this, [&result](const QString &reason) {
            result = {WriteStatus::StaleRevision, {}, reason};
        });
        const auto failure = connect(this, &LibrarySource::failed, this, [&result](const QString &reason) {
            result.reason = reason;
        });
        saveNote(std::move(write.notebook), std::move(write.original), std::move(write.edits));
        disconnect(success);
        disconnect(conflict);
        disconnect(failure);
    }
    done(std::move(result));
}

void LibrarySource::emitSaveResult(const WriteResult &result)
{
    switch (result.status) {
    case WriteStatus::Confirmed:
        Q_EMIT saved(result.note);
        break;
    case WriteStatus::StaleRevision:
        Q_EMIT saveConflict(result.reason);
        break;
    default:
        Q_EMIT failed(result.reason);
        break;
    }
}

QString LibrarySource::readOnlyReason(bool locked, qint64 markup, bool trashed, bool shared)
{
    if (locked)
        return u"encrypted"_s;
    if (markup != 1 && markup != 2)
        return u"format"_s;
    if (trashed)
        return u"trash"_s;
    if (shared)
        return u"shared"_s;
    if (markup == 2)
        return u"html"_s;
    return {};
}

bool LibrarySource::movesAcrossShares(const QVariantMap &item, const QString &destinationId, const QVariantMap &destination)
{
    const auto share = u"share_id"_s;
    return item.value(u"parent_id"_s).toString() != destinationId && item.value(share).toString() != destination.value(share).toString();
}

QString LibrarySource::crossShareReason()
{
    return tr("Faristol can't move items between shared and unshared notebooks, or between different shares.");
}

QVariantMap LibrarySource::searchBodyEntry(const QVariantMap &note)
{
    return {{u"body"_s, note.value(u"body"_s)}, {u"markup_language"_s, note.value(u"markup_language"_s, 1)}};
}

QVariantMap LibrarySource::joplinNoteForReader(QVariantMap note, bool canWrite, bool sharesEnforced)
{
    const auto flag = [&note](const QString &key) {
        return note.value(key).toLongLong() != 0;
    };
    // Encrypted data that Faristol cannot read. It never reaches QML.
    note.remove(u"encryption_cipher_text"_s);
    const bool encrypted = flag(u"encryption_applied"_s);
    if (encrypted)
        note.insert(u"title"_s, tr("Encrypted note"));
    if (!note.contains(u"markup_language"_s))
        note.insert(u"markup_language"_s, 1);
    const auto markup = note.value(u"markup_language"_s).toInt();
    const bool locked = encrypted || flag(u"is_locked"_s);
    if (locked || (markup != 1 && markup != 2))
        note.remove(u"body"_s);
    const bool shared = !sharesEnforced && !note.value(u"share_id"_s).toString().isEmpty();
    const auto reason = readOnlyReason(locked, markup, flag(u"deleted_time"_s), shared);
    // A library with end-to-end encryption is read-only as a whole.
    note.insert(u"editable"_s, canWrite && reason.isEmpty());
    note.insert(u"read_only_reason"_s, reason.isEmpty() && !canWrite ? u"library"_s : reason);
    return note;
}

bool LibrarySource::listedJoplinNote(const QVariantMap &note)
{
    return note.value(u"deleted_time"_s).toLongLong() == 0 && note.value(u"is_conflict"_s).toLongLong() == 0;
}

void LibrarySource::setIndexedStamps(std::shared_ptr<const IndexStamps> stamps)
{
    indexedStamps = std::move(stamps);
}

void LibrarySource::listLibrary(LibraryListed listed, Failure failure)
{
    listFolders(
        [this, listed, failure](QVariantList folders) {
            listNotes(
                [listed, folders](QVariantList notes) {
                    listed(folders, notes);
                },
                failure);
        },
        failure);
}

bool LibrarySource::validResourceId(const QString &id)
{
    static const QRegularExpression pattern(u"^[0-9a-fA-F]{32}$"_s);
    return pattern.match(id).hasMatch();
}

QString LibrarySource::attachmentName(QString filename)
{
    filename.replace(u'\\', u'/');
    return filename.section(u'/', -1);
}

bool LibrarySource::validAttachmentFilename(const QString &filename)
{
    static const QRegularExpression controlCharacter(u"[\\x00-\\x1f\\x7f]"_s);
    const auto name = attachmentName(filename);
    return !name.isEmpty() && name != u"." && name != u".." && !controlCharacter.match(filename).hasMatch();
}

void LibrarySource::readApiAttachment(const QString &, bool, StillCurrent, AttachmentDone done)
{
    done(WriteStatus::BackendUnavailable, {}, {});
}

QVariantMap LibrarySource::resourceEntry(const QString &id, const QVariantMap &metadata, const QByteArray &data)
{
    auto title = metadata.value(u"title"_s).toString();
    if (title.isEmpty())
        title = metadata.value(u"filename"_s).toString();
    return {{u"id"_s, id}, {u"title"_s, title}, {u"mime"_s, metadata.value(u"mime"_s).toString()}, {u"data"_s, data}};
}

QVariantMap LibrarySource::resourceFileEntry(const QString &id, const QVariantMap &metadata, const QString &file, bool temporary)
{
    auto entry = resourceEntry(id, metadata, {});
    entry.remove(u"data"_s);
    entry.insert(u"file"_s, file);
    entry.insert(u"temporary"_s, temporary);
    return entry;
}

bool LibrarySource::readsIntoMemory(const QString &mime)
{
    return mime.startsWith(u"image/"_s);
}
