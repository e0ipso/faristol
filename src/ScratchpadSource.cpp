#include "ScratchpadSource.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
const auto notebookId = u"scratchpad"_s;
const auto notePrefix = u"note-"_s;
const auto noteSuffix = u".json"_s;

QString newId()
{
    return QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex());
}

bool writeFile(const QString &path, const QByteArray &data, QFileDevice::Permissions permissions)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(permissions) && file.write(data) == data.size() && file.commit();
}
}

ScratchpadSource::ScratchpadSource(const QString &path)
    : directory(path)
{
}

QString ScratchpadSource::defaultDirectory()
{
    if (!qEnvironmentVariableIsEmpty("FLATPAK_ID"))
        return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(u"scratchpad"_s);
    return QDir::temp().filePath(u"faristol-scratchpad-"_s + QString::number(geteuid()));
}

bool ScratchpadSource::privateDirectory() const
{
    struct stat status{};
    const auto path = QFile::encodeName(directory.absolutePath());
    return lstat(path.constData(), &status) == 0 && S_ISDIR(status.st_mode) && status.st_uid == geteuid() && (status.st_mode & 0777) == 0700;
}

QString ScratchpadSource::open()
{
    const QFileInfo path(directory.absolutePath());
    // mkdir applies the private mode at creation. Never follow a symlink or reuse a shared directory.
    if (QDir().mkpath(path.absolutePath()))
        mkdir(QFile::encodeName(path.absoluteFilePath()).constData(), 0700);
    if (!privateDirectory())
        return tr("Faristol could not open a private directory for Scratchpad.");

    directory.refresh();
    listLibrary(
        [this](QVariantList folders, QVariantList notes) {
            Q_EMIT libraryReady(folders, notes);
            searchBodies(std::move(notes));
        },
        [](const QString &) { });
    return {};
}

LibrarySource::Kind ScratchpadSource::kind() const
{
    return Kind::Scratchpad;
}

LibrarySource::Capabilities ScratchpadSource::capabilities() const
{
    return {.saveNotes = true};
}

QVariantMap ScratchpadSource::notebook() const
{
    return {{u"id"_s, notebookId}, {u"parent_id"_s, QString()}, {u"title"_s, tr("Scratchpad")}};
}

QString ScratchpadSource::notePath(const QString &id) const
{
    return directory.filePath(notePrefix + id.toLower() + noteSuffix);
}

QDir ScratchpadSource::resourceDirectory(const QString &id) const
{
    return QDir(directory.filePath(u"resource-"_s + id.toLower()));
}

QVariantMap ScratchpadSource::readNote(const QString &id) const
{
    if (!validResourceId(id) || !privateDirectory())
        return {};
    QFile file(notePath(id));
    if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly))
        return {};
    auto note = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
    if (note.value(u"title"_s).typeId() != QMetaType::QString || note.value(u"body"_s).typeId() != QMetaType::QString
        || note.value(u"updated_time"_s).toLongLong() <= 0)
        return {};
    note.insert({{u"id"_s, id.toLower()}, {u"parent_id"_s, notebookId}, {u"markup_language"_s, 1}, {u"is_todo"_s, 0}});
    return note;
}

void ScratchpadSource::listFolders(RowsReady ready, Failure)
{
    ready({notebook()});
}

void ScratchpadSource::listNotes(RowsReady ready, Failure)
{
    QVariantList notes;
    if (privateDirectory()) {
        for (const auto &name : directory.entryList({notePrefix + u'*' + noteSuffix}, QDir::Files | QDir::NoSymLinks)) {
            auto note = readNote(name.mid(notePrefix.size(), name.size() - notePrefix.size() - noteSuffix.size()));
            if (!note.isEmpty()) {
                note.remove(u"body"_s);
                notes.append(note);
            }
        }
    }
    ready(std::move(notes));
}

void ScratchpadSource::searchBodies(QVariantList notes)
{
    QVariantMap bodies;
    for (const auto &row : std::as_const(notes)) {
        const auto id = row.toMap().value(u"id"_s).toString();
        const auto note = readNote(id);
        if (!note.isEmpty())
            bodies.insert(id, searchBodyEntry(note));
    }
    Q_EMIT searchBodiesReady(bodies);
    Q_EMIT searchLoadFinished(true);
}

void ScratchpadSource::retrySearchLoad()
{
    listNotes(
        [this](QVariantList rows) {
            searchBodies(std::move(rows));
        },
        [](const QString &) { });
}

void ScratchpadSource::loadNote(QString id, int requestId)
{
    const auto note = readNote(id);
    if (note.isEmpty())
        Q_EMIT noteOpenFailed(requestId, tr("This note is no longer in Scratchpad."));
    else
        Q_EMIT noteReady(requestId, note);
}

void ScratchpadSource::previewNote(QString id, int requestId)
{
    const auto note = readNote(id);
    if (note.isEmpty())
        Q_EMIT notePreviewFailed(requestId, tr("This note is no longer in Scratchpad."));
    else
        Q_EMIT notePreviewReady(requestId, note);
}

void ScratchpadSource::loadNotebook(QString id, int requestId)
{
    if (id == notebookId)
        Q_EMIT notebookResolved(requestId, notebook(), {});
    else
        Q_EMIT notebookResolved(requestId, {}, tr("This notebook is not in Scratchpad."));
}

void ScratchpadSource::savePreflight(const QString &folder, const QString &id, qint64 version, std::function<void()> proceed)
{
    if (folder != notebookId || !privateDirectory()) {
        Q_EMIT failed(tr("Faristol could not open the Scratchpad directory to save this note."));
        return;
    }
    QLockFile lock(directory.filePath(u"notes.lock"_s));
    if (!lock.tryLock(0)) {
        Q_EMIT failed(tr("Scratchpad is busy. Try saving again."));
        return;
    }
    if (!id.isEmpty()) {
        const auto note = readNote(id);
        if (note.isEmpty()) {
            Q_EMIT failed(tr("This note is no longer in Scratchpad."));
            return;
        }
        if (version != note.value(u"updated_time"_s).toLongLong()) {
            Q_EMIT saveConflict(tr("This Scratchpad note changed. Reload to see the current version."));
            return;
        }
    }
    proceed();
}

void ScratchpadSource::saveNote(QString folder, QVariantMap original, QVariantMap edits)
{
    const auto originalId = original.value(u"id"_s).toString();
    if (!original.isEmpty() && !validResourceId(originalId)) {
        Q_EMIT failed(tr("Faristol could not identify the original Scratchpad note."));
        return;
    }
    const auto version = original.value(u"updated_time"_s).toLongLong();
    const auto id = originalId.isEmpty() ? newId() : originalId;
    QVariantMap stored;
    savePreflight(folder, originalId, version, [&]() {
        auto note = originalId.isEmpty() ? QVariantMap() : readNote(id);
        const auto title = edits.value(u"title"_s, note.value(u"title"_s));
        const auto body = edits.value(u"body"_s, note.value(u"body"_s));
        if (title.typeId() != QMetaType::QString || title.toString().trimmed().isEmpty() || body.typeId() != QMetaType::QString) {
            Q_EMIT failed(tr("The Scratchpad draft needs a title and body."));
            return;
        }
        const QVariantMap data{{u"title"_s, title}, {u"body"_s, body}, {u"updated_time"_s, std::max(QDateTime::currentMSecsSinceEpoch(), version + 1)}};
        if (!writeFile(notePath(id),
                       QJsonDocument(QJsonObject::fromVariantMap(data)).toJson(QJsonDocument::Compact),
                       QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
            Q_EMIT failed(tr("Faristol could not save this Scratchpad note."));
            return;
        }
        stored = data;
        stored.insert({{u"id"_s, id}, {u"parent_id"_s, notebookId}, {u"markup_language"_s, 1}, {u"is_todo"_s, 0}});
    });
    if (!stored.isEmpty())
        Q_EMIT saved(stored);
}

QString ScratchpadSource::deleteNote(const QVariantMap &original)
{
    const auto id = original.value(u"id"_s).toString();
    if (!validResourceId(id) || !privateDirectory())
        return tr("This note is no longer in Scratchpad.");
    {
        QLockFile lock(directory.filePath(u"notes.lock"_s));
        if (!lock.tryLock(0))
            return tr("Scratchpad is busy. Try deleting again.");
        const auto note = readNote(id);
        if (note.isEmpty())
            return tr("This note is no longer in Scratchpad.");
        if (note.value(u"updated_time"_s).toLongLong() != original.value(u"updated_time"_s).toLongLong())
            return tr("This Scratchpad note changed. Reopen it before deleting it.");
        if (!QFile::remove(notePath(id)))
            return tr("Faristol could not delete this Scratchpad note.");
    }
    // Other scratch notes or open drafts may link the same attachments. Their files expire with
    // the temporary directory.
    Q_EMIT libraryChanged({}, {}, {id});
    return {};
}

void ScratchpadSource::discardCreateDraft()
{
}

QString ScratchpadSource::unconfirmedNote() const
{
    return {};
}

bool ScratchpadSource::editable(const QVariantMap &note) const
{
    return note.value(u"parent_id"_s) == notebookId && validResourceId(note.value(u"id"_s).toString()) && note.contains(u"body"_s);
}

QString ScratchpadSource::noteFilePath(const QString &id) const
{
    if (!validResourceId(id) || !privateDirectory())
        return {};
    const QFileInfo file(notePath(id));
    return file.isFile() && !file.isSymLink() ? file.filePath() : QString();
}

void ScratchpadSource::loadResource(QString id)
{
    if (validResourceId(id) && privateDirectory()) {
        const auto resource = resourceDirectory(id);
        const auto entries = resource.entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks | QDir::Readable);
        if (!QFileInfo(resource.path()).isSymLink() && entries.size() == 1) {
            const auto &entry = entries.constFirst();
            const auto mime = QMimeDatabase().mimeTypeForFile(entry).name();
            const QVariantMap metadata{{u"title"_s, entry.fileName()}, {u"mime"_s, mime}};
            if (!readsIntoMemory(mime)) {
                Q_EMIT resourceLoaded(id, resourceFileEntry(id, metadata, entry.filePath(), false));
                return;
            }
            QFile file(entry.filePath());
            if (entry.size() <= maxResourceSize && file.open(QIODevice::ReadOnly)) {
                const auto data = file.read(maxResourceSize + 1);
                if (data.size() == entry.size() && file.error() == QFileDevice::NoError) {
                    auto image = resourceEntry(id, metadata, data);
                    image.insert(u"original"_s, entry.filePath());
                    Q_EMIT resourceLoaded(id, image);
                    return;
                }
            }
        }
    }
    Q_EMIT resourceFailed(id, {}, tr("This attachment is no longer in Scratchpad or could not be read."));
}

void ScratchpadSource::createResource(QByteArray data, QVariantMap file, int requestId)
{
    QTimer::singleShot(0, this, [this, data = std::move(data), file = std::move(file), requestId]() mutable {
        const auto id = newId();
        auto resource = resourceDirectory(id);
        const auto title = file.value(u"title"_s).toString();
        if (privateDirectory() && !title.isEmpty() && title != u"."_s && title != u".."_s && QFileInfo(title).fileName() == title
            && directory.mkdir(QFileInfo(resource.path()).fileName())) {
            if (writeFile(resource.filePath(title), data, QFileDevice::ReadOwner)) {
                file.insert(u"id"_s, id);
                Q_EMIT resourceCreated(requestId, file);
                return;
            }
            resource.removeRecursively();
        }
        Q_EMIT resourceCreateFailed(requestId, tr("Faristol could not store this file in Scratchpad."));
    });
}

void ScratchpadSource::deleteUnlinkedResource(QString id, QString)
{
    // Keep attachments until OS cleanup so any draft that links them can still save.
    QTimer::singleShot(0, this, [this, id]() {
        Q_EMIT resourceDeleted(id, false);
    });
}
