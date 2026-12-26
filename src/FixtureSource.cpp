#include "FixtureSource.h"
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QUuid>
#include <algorithm>

using namespace Qt::StringLiterals;

void FixtureSource::open(const QVariantList &folderRows, const QVariantList &noteRows)
{
    folders = folderRows;
    notes = noteRows;
    indexNotes();
    reopen();
}

LibrarySource::Kind FixtureSource::kind() const
{
    return Kind::Fixture;
}

LibrarySource::Capabilities FixtureSource::capabilities() const
{
    return {.saveNotes = true};
}

void FixtureSource::reopen()
{
    listLibrary(
        [this](QVariantList listedFolders, QVariantList listedNotes) {
            Q_EMIT libraryReady(listedFolders, listedNotes);
            searchBodies(listedNotes);
        },
        [this](QString reason) {
            Q_EMIT failed(reason);
        });
}

void FixtureSource::listFolders(RowsReady ready, Failure)
{
    ready(folders);
}

void FixtureSource::listNotes(RowsReady ready, Failure)
{
    QVariantList rows;
    for (const auto &value : std::as_const(notes)) {
        auto row = value.toMap();
        if (row.value(u"deleted_time"_s).toLongLong())
            continue;
        row.remove(u"body"_s);
        rows.append(row);
    }
    ready(rows);
}

void FixtureSource::searchBodies(QVariantList rows)
{
    QVariantMap bodies;
    for (const auto &row : std::as_const(rows)) {
        const auto index = noteIndex(row.toMap().value(u"id"_s).toString());
        if (index < 0)
            continue;
        const auto note = forReader(notes.at(index).toMap());
        if (note.contains(u"body"_s) && !note.value(u"deleted_time"_s).toLongLong())
            bodies.insert(note.value(u"id"_s).toString(), searchBodyEntry(note));
    }
    if (!bodies.isEmpty())
        Q_EMIT searchBodiesReady(bodies);
    Q_EMIT searchLoadFinished(true);
}

void FixtureSource::retrySearchLoad()
{
    // Every body is in memory, so no read is left to retry.
    Q_EMIT searchLoadFinished(true);
}

void FixtureSource::loadNote(QString id, int requestId)
{
    const auto index = noteIndex(id);
    if (index < 0) {
        Q_EMIT noteOpenFailed(requestId, tr("This note is no longer in the sample library."));
        return;
    }
    Q_EMIT noteReady(requestId, forReader(notes.at(index).toMap()));
}

void FixtureSource::previewNote(QString id, int requestId)
{
    const auto index = noteIndex(id);
    if (index < 0) {
        Q_EMIT notePreviewFailed(requestId, tr("This note is no longer in the sample library."));
        return;
    }
    auto note = forReader(notes.at(index).toMap());
    if (note.value(u"deleted_time"_s).toLongLong())
        note.remove(u"body"_s);
    Q_EMIT notePreviewReady(requestId, note);
}

void FixtureSource::loadNotebook(QString id, int requestId)
{
    for (const auto &value : std::as_const(folders)) {
        const auto folder = value.toMap();
        if (folder.value(u"id"_s).toString() == id) {
            Q_EMIT notebookResolved(requestId, folder, {});
            return;
        }
    }
    Q_EMIT notebookResolved(requestId, {}, tr("Could not load this note’s notebook from the sample library."));
}

void FixtureSource::savePreflight(const QString &folder, const QString &id, qint64 version, std::function<void()> proceed)
{
    if (id.isEmpty()) {
        if (folder.isEmpty() || !hasFolder(folder)) {
            Q_EMIT failed(tr("The draft’s original notebook is no longer in the sample library."));
            return;
        }
        proceed();
        return;
    }
    const auto index = noteIndex(id);
    const auto note = index < 0 ? QVariantMap() : notes.at(index).toMap();
    if (folder.isEmpty() || note.value(u"parent_id"_s).toString() != folder || note.value(u"deleted_time"_s).toLongLong()) {
        Q_EMIT failed(tr("The draft’s original note could not be verified in its notebook."));
        return;
    }
    if (version <= 0 || note.value(u"updated_time"_s).toLongLong() != version) {
        Q_EMIT saveConflict(
            tr("This note changed in the sample library, so Faristol did not save it. Reload to see the current version. Your draft stays available."));
        return;
    }
    proceed();
}

void FixtureSource::saveNote(QString folder, QVariantMap original, QVariantMap edits)
{
    const bool creating = original.isEmpty();
    const auto id = original.value(u"id"_s).toString();
    const auto version = original.value(u"updated_time"_s).toLongLong();
    QVariantMap change;
    for (const auto &field : {u"title"_s, u"body"_s}) {
        if (edits.contains(field))
            change.insert(field, edits.value(field));
    }
    auto expected = original;
    expected.insert(change);
    if ((!creating && id.isEmpty()) || change.isEmpty() || expected.value(u"title"_s).typeId() != QMetaType::QString
        || expected.value(u"body"_s).typeId() != QMetaType::QString) {
        Q_EMIT failed(tr("The draft is missing its original note or edited content."));
        return;
    }
    savePreflight(folder, creating ? QString() : id, version, [this, creating, folder, id, version, change]() {
        const auto now = QDateTime::currentMSecsSinceEpoch();
        QVariantMap note;
        if (creating) {
            note = {
                {u"id"_s, QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex())},
                {u"parent_id"_s, folder},
                {u"title"_s, QString()},
                {u"body"_s, QString()},
                {u"markup_language"_s, 1},
                {u"is_todo"_s, 0},
            };
        } else {
            note = notes.at(noteIndex(id)).toMap();
        }
        note.insert(change);
        note.insert(u"updated_time"_s, std::max(now, version + 1));
        if (creating) {
            notes.prepend(note);
            indexNotes();
        } else {
            notes[noteIndex(id)] = note;
        }
        Q_EMIT saved(forReader(note));
    });
}

void FixtureSource::discardCreateDraft()
{
    // A new note is stored as soon as it is saved, so no unconfirmed draft remains.
}

void FixtureSource::loadResource(QString id)
{
    if (const auto created = createdResources.constFind(id.toLower()); created != createdResources.cend()) {
        Q_EMIT resourceLoaded(id, resourceEntry(id, created->first, created->second));
        return;
    }
    // The sample attachments from tests/data/attachments, compiled into the program (JOPL-0126).
    const auto directory = u":/faristol/attachments/"_s;
    QFile manifest(directory + u"attachments.json"_s);
    QVariantMap metadata;
    if (manifest.open(QIODevice::ReadOnly)) {
        for (const auto &value : QJsonDocument::fromJson(manifest.readAll()).array()) {
            if (value.toObject().value(u"id"_s).toString() == id)
                metadata = value.toObject().toVariantMap();
        }
    }
    const auto title = resourceEntry(id, metadata, {}).value(u"title"_s).toString();
    // The file name comes from the compiled-in manifest, never from a note.
    QFile file(directory + metadata.value(u"filename"_s).toString());
    if (metadata.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        Q_EMIT resourceFailed(id, title, tr("The sample library has no attachment with this ID."));
        return;
    }
    Q_EMIT resourceLoaded(id, resourceEntry(id, metadata, file.readAll()));
}

void FixtureSource::createResource(QByteArray data, QVariantMap file, int requestId)
{
    const auto id = QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex());
    const QVariantMap metadata{
        {u"id"_s, id},
        {u"title"_s, file.value(u"title"_s)},
        {u"mime"_s, file.value(u"mime"_s)},
        {u"file_extension"_s, file.value(u"extension"_s)},
    };
    createdResources.insert(id, {metadata, data});
    // The other sources answer after the event loop runs, so the fixture does too.
    QTimer::singleShot(0, this, [this, requestId, metadata]() {
        Q_EMIT resourceCreated(requestId, metadata);
    });
}

QString FixtureSource::unconfirmedNote() const
{
    return {};
}

void FixtureSource::deleteUnlinkedResource(QString id, QString earlierNote)
{
    // Every new note is saved at once, so only the saved notes can link the resource. An earlier
    // note was saved too, if it exists, so its link is among them.
    Q_UNUSED(earlierNote)
    const auto link = u":/"_s + id.toLower();
    const bool linked = std::any_of(notes.cbegin(), notes.cend(), [&link](const QVariant &row) {
        return row.toMap().value(u"body"_s).toString().contains(link, Qt::CaseInsensitive);
    });
    const bool deleted = !linked && createdResources.remove(id.toLower());
    QTimer::singleShot(0, this, [this, id, deleted]() {
        Q_EMIT resourceDeleted(id, deleted);
    });
}

bool FixtureSource::editable(const QVariantMap &note) const
{
    return forReader(note).value(u"editable"_s).toBool();
}

void FixtureSource::indexNotes()
{
    noteRowById.clear();
    noteRowById.reserve(notes.size());
    for (qsizetype index = 0; index < notes.size(); ++index)
        noteRowById.tryEmplace(notes.at(index).toMap().value(u"id"_s).toString(), index);
}

qsizetype FixtureSource::noteIndex(const QString &id) const
{
    if (id.isEmpty())
        return -1;
    return noteRowById.value(id, -1);
}

bool FixtureSource::hasFolder(const QString &id) const
{
    return std::any_of(folders.cbegin(), folders.cend(), [&id](const QVariant &row) {
        return row.toMap().value(u"id"_s).toString() == id;
    });
}

// Applies the same rules as Joplin rows from the service: no body for locked or encrypted notes,
// and edits only for plain Markdown notes that are not in the trash or shared.
QVariantMap FixtureSource::forReader(QVariantMap note) const
{
    const auto markup = note.value(u"markup_language"_s, 1).toInt();
    const bool locked = note.value(u"is_locked"_s).toBool() || note.value(u"encryption_applied"_s).toBool();
    if (locked || (markup != 1 && markup != 2))
        note.remove(u"body"_s);
    const auto reason = readOnlyReason(locked, markup, note.value(u"deleted_time"_s).toLongLong() != 0, !note.value(u"share_id"_s).toString().isEmpty());
    note.insert(u"editable"_s, reason.isEmpty());
    note.insert(u"read_only_reason"_s, reason);
    return note;
}
