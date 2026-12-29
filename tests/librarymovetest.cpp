#include "Api.h"
#include "FaristolClientCredentials.h"
#include "Library.h"
#include "LibraryModel.h"
#include "clipperfixture.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMetaEnum>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

namespace
{
using FaristolTest::ClipperFixture;
using Status = LibrarySource::WriteStatus;

const auto &folderId = ClipperFixture::folderId;
const auto destinationId = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
const auto refusedId = u"cccccccccccccccccccccccccccccccc"_s;
const auto childId = u"dddddddddddddddddddddddddddddddd"_s;
const auto noteId = u"11111111111111111111111111111111"_s;
const auto otherNoteId = u"22222222222222222222222222222222"_s;
const auto parentKey = u"parent_id"_s;
constexpr qint64 priorStamp = 1700000030000;
constexpr int signalTimeout = 15000;

bool writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The value of the metadata line `key` in a sync folder item file, or empty.
QString metadata(const QString &path, const QString &key)
{
    const QRegularExpression line(u"^%1: (.*)$"_s.arg(key), QRegularExpression::MultilineOption);
    return line.match(QString::fromUtf8(readFile(path))).captured(1);
}

QDateTime updatedTime(const QString &path)
{
    return QDateTime::fromString(metadata(path, u"updated_time"_s), Qt::ISODateWithMs);
}

QString statusName(Status status)
{
    return QString::fromLatin1(QMetaEnum::fromType<Status>().valueToKey(int(status)));
}

// Calls `start`, which returns a request ID, and returns the entry that `signal` carries for that
// request. Returns an empty map unless the signal comes once, after control returns to the event loop.
template<typename Signal, typename Start>
QVariantMap finishedEntry(Library &library, Signal signal, Start start)
{
    QSignalSpy finished(&library, signal);
    const QString requestId = start();
    const auto arrived = [&finished] {
        return !finished.isEmpty();
    };
    if (arrived() || !QTest::qWaitFor(arrived, signalTimeout))
        return {};
    QCoreApplication::processEvents();
    const auto arguments = finished.first();
    return finished.count() == 1 && arguments.at(0).toString() == requestId ? arguments.at(1).toMap() : QVariantMap();
}

QVariantMap moveNote(Library &library, const QString &id, const QString &notebook, const QString &key)
{
    return finishedEntry(library, &Library::noteMoveFinished, [&] {
        return library.moveNote(id, notebook, key);
    });
}

QVariantMap renameNotebook(Library &library, const QString &id, const QString &title, const QString &key)
{
    return finishedEntry(library, &Library::notebookRenameFinished, [&] {
        return library.renameNotebook(id, title, key);
    });
}

QVariantMap moveNotebook(Library &library, const QString &id, const QString &parent, const QString &key)
{
    return finishedEntry(library, &Library::notebookMoveFinished, [&] {
        return library.moveNotebook(id, parent, key);
    });
}

// A move that Faristol refused with `status` and a reason the person reads.
bool refused(const QVariantMap &entry, Status status)
{
    return !entry.isEmpty() && !entry.value(u"ok"_s).toBool() && entry.value(u"status"_s).toString() == statusName(status)
        && !entry.value(u"reason"_s).toString().isEmpty();
}

// A move that a backend refused because of its destination. The pipeline reports a destination
// that it cannot find on the notebook path as ItemNotFound, so the reason is the contract here.
bool destinationRefused(const QVariantMap &entry)
{
    return !entry.isEmpty() && !entry.value(u"ok"_s).toBool() && entry.value(u"reason"_s).toString() == Library::moveReason(Status::InvalidParent);
}

// A Joplin sync folder on disk, and the index directory where Library keeps its write journal.
struct SyncFolder {
    QTemporaryDir directory;
    QDir files{directory.filePath(u"library"_s)};
    QString index = directory.filePath(u"index"_s);

    bool seed(bool encrypted = false)
    {
        const QByteArray info = encrypted ? R"({"version":3,"e2ee":{"value":true,"updatedTime":0}})" : R"({"version":3})";
        return directory.isValid() && QDir().mkpath(files.path()) && writeFile(files.filePath(u"info.json"_s), info)
            && addNotebook(folderId, u"Fixture notebook"_s) && addNotebook(destinationId, u"Destination notebook"_s);
    }

    // `extra` adds metadata lines, such as "share_id: …".
    bool addNotebook(const QString &id, const QString &title, qint64 deleted = 0, const QString &extra = {}, const QString &parent = {})
    {
        return writeFile(path(id),
                         u"%1\n\nid: %2\nparent_id: %3\nupdated_time: 2023-11-14T22:13:20.000Z\ndeleted_time: %4\n%5type_: 2"_s.arg(title, id, parent)
                             .arg(deleted)
                             .arg(extra.isEmpty() ? QString() : extra + u'\n')
                             .toUtf8());
    }

    bool addNote(const QString &id, const QString &parent)
    {
        return writeFile(path(id),
                         u"Fixture note\n\nThe note body.\n\nid: %1\nparent_id: %2\nupdated_time: 2023-11-14T22:13:20.000Z\n"
                         "deleted_time: 0\nmarkup_language: 1\ntype_: 1"_s.arg(id, parent)
                             .toUtf8());
    }

    // The notebook folderId with a note and the notebook childId, which has a note too.
    bool seedNested(bool encrypted = false)
    {
        return seed(encrypted) && addNotebook(childId, u"Child notebook"_s, 0, {}, folderId) && addNote(noteId, folderId) && addNote(otherNoteId, childId);
    }

    // Sets the metadata line `key` of the item `id`, as when another Joplin client changes the item.
    bool setMetadata(const QString &id, const QString &key, const QString &value)
    {
        auto item = QString::fromUtf8(readFile(path(id)));
        item.remove(QRegularExpression(u"^%1: .*\\n"_s.arg(key), QRegularExpression::MultilineOption));
        item.insert(item.lastIndexOf(u"type_: "_s), u"%1: %2\n"_s.arg(key, value));
        return writeFile(path(id), item.toUtf8());
    }

    // The content of every item file, by file name.
    QMap<QString, QByteArray> items() const
    {
        QMap<QString, QByteArray> items;
        for (const auto &name : files.entryList({u"*.md"_s}, QDir::Files))
            items.insert(name, readFile(files.filePath(name)));
        return items;
    }

    QString path(const QString &id) const
    {
        return files.filePath(id + u".md"_s);
    }
};

// Opens `folder` in `library` and waits until the write pipeline can use it.
bool open(Library &library, const SyncFolder &folder)
{
    return library.openSyncFolder(folder.files.path()).isEmpty()
        && QTest::qWaitFor(
               [&library] {
                   return library.apiMetadataReady();
               },
               signalTimeout);
}
}

// Move note on the desktop Library, against a sync folder and a Web Clipper fixture, with the
// retry and refusal rules that the Move dialog and the notebook tree drop rely on.
class LibraryMoveTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void crossShareMove_data();
    void crossShareMove();
    void syncFolderMove();
    void syncFolderRefusesDestination_data();
    void syncFolderRefusesDestination();
    void readOnlySyncFolderRefuses();
    void clipperMove();
    void syncFolderRename();
    void syncFolderRenameRefusals();
    void readOnlySyncFolderRefusesRename();
    void clipperRename();
    void syncFolderNotebookMove();
    void syncFolderNotebookMoveRefusals_data();
    void syncFolderNotebookMoveRefusals();
    void readOnlySyncFolderRefusesNotebookMove();
    void clipperNotebookMove();
};

void LibraryMoveTest::crossShareMove_data()
{
    QTest::addColumn<QVariantMap>("item");
    QTest::addColumn<QString>("destinationId");
    QTest::addColumn<QVariantMap>("destination");
    QTest::addColumn<bool>("refused");
    const QVariantMap unshared{{parentKey, folderId}};
    const QVariantMap sharedA{{parentKey, folderId}, {u"share_id"_s, u"share-a"_s}};
    const QVariantMap emptyShare{{parentKey, destinationId}, {u"share_id"_s, QString()}};
    const QVariantMap destinationA{{u"id"_s, destinationId}, {u"share_id"_s, u"share-a"_s}};
    const QVariantMap destinationB{{u"id"_s, destinationId}, {u"share_id"_s, u"share-b"_s}};
    QTest::newRow("unshared to unshared") << unshared << destinationId << emptyShare << false;
    QTest::newRow("inside one share") << sharedA << destinationId << destinationA << false;
    QTest::newRow("shared to unshared") << sharedA << destinationId << emptyShare << true;
    QTest::newRow("unshared to shared") << unshared << destinationId << destinationA << true;
    QTest::newRow("share A to share B") << sharedA << destinationId << destinationB << true;
    QTest::newRow("shared to the root") << sharedA << QString() << QVariantMap() << true;
    QTest::newRow("unshared to the root") << unshared << QString() << QVariantMap() << false;
    // A share's top notebook stays at the root, and a restore to the original parent is no move.
    QTest::newRow("same parent") << QVariantMap{{u"share_id"_s, u"share-a"_s}} << QString() << QVariantMap() << false;
}

// One rule decides every move: the item and the destination must be in the same share.
void LibraryMoveTest::crossShareMove()
{
    QFETCH(QVariantMap, item);
    QFETCH(QString, destinationId);
    QFETCH(QVariantMap, destination);
    QFETCH(bool, refused);
    QCOMPARE(LibrarySource::movesAcrossShares(item, destinationId, destination), refused);
}

// A move writes the new parent and a later updated_time, moves the counts, refuses the current
// notebook, and a retry with the same key replays the result without a second write.
void LibraryMoveTest::syncFolderMove()
{
    SyncFolder folder;
    QVERIFY(folder.seed());
    QVERIFY(folder.addNote(noteId, folderId));
    Library library(nullptr, nullptr, folder.index);
    QVERIFY(open(library, folder));
    QVERIFY(library.canTrash());
    const auto file = folder.path(noteId);
    const auto before = updatedTime(file);
    QVERIFY(before.isValid());
    QCOMPARE(library.notes()->childCount(folderId), 1);
    QCOMPARE(library.notes()->childCount(destinationId), 0);

    const auto current = readFile(file);
    QVERIFY(refused(moveNote(library, noteId, folderId, u"same-notebook"_s), Status::InvalidParent));
    QCOMPARE(readFile(file), current);

    const auto moved = moveNote(library, noteId, destinationId, u"sync-move"_s);
    QVERIFY2(moved.value(u"ok"_s).toBool(), qPrintable(moved.value(u"status"_s).toString()));
    QCOMPARE(moved.value(u"status"_s).toString(), u"Confirmed"_s);
    QCOMPARE(moved.value(u"reason"_s).toString(), QString());
    QCOMPARE(moved.value(u"unconfirmed"_s).toBool(), false);
    QCOMPARE(moved.value(u"id"_s).toString(), noteId);
    QCOMPARE(moved.value(u"title"_s).toString(), u"Fixture note"_s);
    QCOMPARE(moved.value(u"notebookId"_s).toString(), destinationId);
    QCOMPARE(metadata(file, parentKey), destinationId);
    QVERIFY2(updatedTime(file) > before, qPrintable(metadata(file, u"updated_time"_s)));
    QCOMPARE(library.notes()->childCount(folderId), 0);
    QCOMPARE(library.notes()->childCount(destinationId), 1);
    QCOMPARE(library.notes()->get(noteId).toMap().value(parentKey).toString(), destinationId);

    // The note is now in the destination, so only the known request skips the current-notebook check.
    const auto movedBytes = readFile(file);
    QCOMPARE(moveNote(library, noteId, destinationId, u"sync-move"_s), moved);
    QCOMPARE(readFile(file), movedBytes);
    QVERIFY(refused(moveNote(library, noteId, destinationId, u"new-key"_s), Status::InvalidParent));
    QCOMPARE(readFile(file), movedBytes);
}

void LibraryMoveTest::syncFolderRefusesDestination_data()
{
    QTest::addColumn<qint64>("deleted");
    QTest::addColumn<QString>("extra");
    QTest::newRow("trashed") << priorStamp << QString();
    QTest::newRow("encrypted") << qint64(0) << u"encryption_applied: 1"_s;
    QTest::newRow("shared") << qint64(0) << u"share_id: 0123456789abcdef0123456789abcdef"_s;
}

// The backends refuse a destination that Faristol must not write into, and the note stays put.
void LibraryMoveTest::syncFolderRefusesDestination()
{
    QFETCH(qint64, deleted);
    QFETCH(QString, extra);
    SyncFolder folder;
    QVERIFY(folder.seed());
    QVERIFY(folder.addNotebook(refusedId, u"Refused notebook"_s, deleted, extra));
    QVERIFY(folder.addNote(noteId, folderId));
    Library library(nullptr, nullptr, folder.index);
    QVERIFY(open(library, folder));
    const auto before = readFile(folder.path(noteId));

    const auto entry = moveNote(library, noteId, refusedId, u"refused-move"_s);
    QVERIFY2(destinationRefused(entry), qPrintable(entry.value(u"status"_s).toString()));
    QCOMPARE(readFile(folder.path(noteId)), before);
    QCOMPARE(library.notes()->childCount(folderId), 1);
}

void LibraryMoveTest::readOnlySyncFolderRefuses()
{
    SyncFolder folder;
    QVERIFY(folder.seed(true));
    QVERIFY(folder.addNote(noteId, folderId));
    Library library(nullptr, nullptr, folder.index);
    QCOMPARE(library.openSyncFolder(folder.files.path()), QString());
    QTRY_COMPARE(library.sourceKind(), LibrarySource::Kind::Folder);
    QVERIFY(library.syncFolderReadOnly());
    QVERIFY(!library.canTrash());
    const auto before = readFile(folder.path(noteId));

    const auto entry = moveNote(library, noteId, destinationId, u"read-only-move"_s);
    QVERIFY2(refused(entry, Status::ReadOnly), qPrintable(entry.value(u"status"_s).toString()));
    QCOMPARE(readFile(folder.path(noteId)), before);
}

// The Web Clipper service moves a note with one PUT and replays a retry. It refuses a shared
// destination and a note in an unconfirmed trash batch without a write. A sync folder cannot
// leave a trash batch unconfirmed without a fault-injecting source, so the pending trash case
// runs here, where the fixture can refuse the trash PUT.
void LibraryMoveTest::clipperMove()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    FaristolClientCredentials credentials(directory.filePath(u"clients.json"_s));
    ClipperFixture clipper;
    QVERIFY(clipper.start(credentials));
    clipper.seedItem(u"folders"_s, destinationId, {{parentKey, QString()}, {u"title"_s, u"Destination notebook"_s}});
    clipper.seedItem(u"folders"_s, refusedId, {{parentKey, QString()}, {u"title"_s, u"Shared notebook"_s}});
    clipper.folders[refusedId].insert(u"share_id"_s, u"0123456789abcdef0123456789abcdef"_s);
    clipper.seedItem(u"notes"_s, noteId, {{parentKey, folderId}, {u"title"_s, u"Fixture note"_s}, {u"body"_s, u"The note body."_s}});
    clipper.seedItem(u"notes"_s, otherNoteId, {{parentKey, folderId}, {u"title"_s, u"Other note"_s}, {u"body"_s, u"The note body."_s}});
    Api service;
    Library library(&service, nullptr, directory.filePath(u"index"_s));
    library.connectService(u"loopback-clipper-fixture"_s, clipper.port());
    QTRY_VERIFY_WITH_TIMEOUT(library.apiMetadataReady(), signalTimeout);
    QCOMPARE(library.sourceKind(), LibrarySource::Kind::Service);
    QVERIFY(library.canTrash());
    QCOMPARE(library.notes()->childCount(folderId), 2);

    auto writes = clipper.mutationRequests;
    const auto puts = clipper.links;
    const auto moved = moveNote(library, noteId, destinationId, u"clipper-move"_s);
    QVERIFY2(moved.value(u"ok"_s).toBool(), qPrintable(moved.value(u"status"_s).toString()));
    QCOMPARE(moved.value(u"reason"_s).toString(), QString());
    // The fixture counts each PUT /<collection>/<id> in links and applies its fields.
    QCOMPARE(clipper.links, puts + 1);
    QCOMPARE(clipper.mutationRequests, writes + 1);
    QCOMPARE(clipper.notes.value(noteId).value(parentKey).toString(), destinationId);
    QCOMPARE(library.notes()->childCount(folderId), 1);
    QCOMPARE(library.notes()->childCount(destinationId), 1);

    QCOMPARE(moveNote(library, noteId, destinationId, u"clipper-move"_s), moved);
    QCOMPARE(clipper.mutationRequests, writes + 1);

    writes = clipper.mutationRequests;
    const auto shared = moveNote(library, otherNoteId, refusedId, u"clipper-shared-move"_s);
    QVERIFY2(destinationRefused(shared), qPrintable(shared.value(u"status"_s).toString()));
    QCOMPARE(clipper.mutationRequests, writes);
    QCOMPARE(clipper.notes.value(otherNoteId).value(parentKey).toString(), folderId);

    QSignalSpy trashed(&library, &Library::trashFinished);
    clipper.refuseLink = true;
    library.moveToTrash(false, otherNoteId, u"clipper-unconfirmed-trash"_s);
    QTRY_VERIFY_WITH_TIMEOUT(!trashed.isEmpty(), signalTimeout);
    QCOMPARE(trashed.first().at(1).toMap().value(u"status"_s).toString(), u"WriteUnconfirmed"_s);
    writes = clipper.mutationRequests;
    const auto pending = moveNote(library, otherNoteId, destinationId, u"clipper-pending-move"_s);
    QCOMPARE(pending.value(u"unconfirmed"_s).toBool(), false);
    QVERIFY2(refused(pending, Status::OperationInProgress), qPrintable(pending.value(u"status"_s).toString()));
    QCOMPARE(clipper.mutationRequests, writes);
    QCOMPARE(clipper.notes.value(otherNoteId).value(parentKey).toString(), folderId);
}

// A rename writes the trimmed title and a later updated_time, as Joplin does, keeps the other
// fields, updates the notebook rows, and a retry with the same key replays the result.
void LibraryMoveTest::syncFolderRename()
{
    SyncFolder folder;
    QVERIFY(folder.seed());
    QVERIFY(folder.addNote(noteId, folderId));
    Library library(nullptr, nullptr, folder.index);
    QVERIFY(open(library, folder));
    const auto file = folder.path(folderId);
    const auto before = updatedTime(file);
    QVERIFY(before.isValid());

    const auto renamed = renameNotebook(library, folderId, u"  Renamed notebook  "_s, u"sync-rename"_s);
    QVERIFY2(renamed.value(u"ok"_s).toBool(), qPrintable(renamed.value(u"status"_s).toString()));
    QCOMPARE(renamed.value(u"status"_s).toString(), u"Confirmed"_s);
    QCOMPARE(renamed.value(u"reason"_s).toString(), QString());
    QCOMPARE(renamed.value(u"unconfirmed"_s).toBool(), false);
    QCOMPARE(renamed.value(u"id"_s).toString(), folderId);
    QCOMPARE(renamed.value(u"title"_s).toString(), u"Renamed notebook"_s);
    const auto bytes = readFile(file);
    QVERIFY2(bytes.startsWith("Renamed notebook\n\n"), bytes.constData());
    QCOMPARE(metadata(file, u"id"_s), folderId);
    QCOMPARE(metadata(file, parentKey), QString());
    QCOMPARE(metadata(file, u"type_"_s), u"2"_s);
    QVERIFY2(updatedTime(file) > before, qPrintable(metadata(file, u"updated_time"_s)));
    QCOMPARE(metadata(file, u"user_updated_time"_s), metadata(file, u"updated_time"_s));
    QCOMPARE(library.notebooks()->get(folderId).toMap().value(u"title"_s).toString(), u"Renamed notebook"_s);
    QCOMPARE(library.notes()->childCount(folderId), 1);

    QCOMPARE(renameNotebook(library, folderId, u"  Renamed notebook  "_s, u"sync-rename"_s), renamed);
    QCOMPARE(readFile(file), bytes);
}

// Empty and multi-line titles, a missing notebook and a notebook that Faristol must not write to
// are refused before anything is written.
void LibraryMoveTest::syncFolderRenameRefusals()
{
    SyncFolder folder;
    QVERIFY(folder.seed());
    QVERIFY(folder.addNotebook(refusedId, u"Shared notebook"_s, 0, u"share_id: 0123456789abcdef0123456789abcdef"_s));
    Library library(nullptr, nullptr, folder.index);
    QVERIFY(open(library, folder));
    const auto before = readFile(folder.path(folderId));
    const auto shared = readFile(folder.path(refusedId));

    QVERIFY(refused(renameNotebook(library, folderId, QString(), u"empty"_s), Status::InvalidRequest));
    QVERIFY(refused(renameNotebook(library, folderId, u" \t "_s, u"blank"_s), Status::InvalidRequest));
    QVERIFY(refused(renameNotebook(library, folderId, u"Two\nlines"_s, u"lines"_s), Status::InvalidRequest));
    QVERIFY(refused(renameNotebook(library, otherNoteId, u"Missing"_s, u"missing"_s), Status::ItemNotFound));
    QVERIFY(refused(renameNotebook(library, refusedId, u"Renamed"_s, u"shared"_s), Status::ReadOnly));
    QCOMPARE(readFile(folder.path(folderId)), before);
    QCOMPARE(readFile(folder.path(refusedId)), shared);
    QCOMPARE(library.notebooks()->get(folderId).toMap().value(u"title"_s).toString(), u"Fixture notebook"_s);
}

void LibraryMoveTest::readOnlySyncFolderRefusesRename()
{
    SyncFolder folder;
    QVERIFY(folder.seed(true));
    Library library(nullptr, nullptr, folder.index);
    QCOMPARE(library.openSyncFolder(folder.files.path()), QString());
    QTRY_COMPARE(library.sourceKind(), LibrarySource::Kind::Folder);
    QVERIFY(library.syncFolderReadOnly());
    const auto before = readFile(folder.path(folderId));

    const auto entry = renameNotebook(library, folderId, u"Renamed"_s, u"read-only-rename"_s);
    QVERIFY2(refused(entry, Status::ReadOnly), qPrintable(entry.value(u"status"_s).toString()));
    QCOMPARE(readFile(folder.path(folderId)), before);
}

// The Web Clipper service renames a notebook with one PUT /folders/:id that carries the title. A
// failed PUT reports an unconfirmed rename and leaves the rows alone; a retry with the same key
// finishes it.
void LibraryMoveTest::clipperRename()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    FaristolClientCredentials credentials(directory.filePath(u"clients.json"_s));
    ClipperFixture clipper;
    QVERIFY(clipper.start(credentials));
    clipper.seedItem(u"folders"_s, destinationId, {{parentKey, folderId}, {u"title"_s, u"Child notebook"_s}});
    Api service;
    Library library(&service, nullptr, directory.filePath(u"index"_s));
    library.connectService(u"loopback-clipper-fixture"_s, clipper.port());
    QTRY_VERIFY_WITH_TIMEOUT(library.apiMetadataReady(), signalTimeout);
    QCOMPARE(library.sourceKind(), LibrarySource::Kind::Service);

    auto writes = clipper.mutationRequests;
    clipper.refuseLink = true;
    const auto failed = renameNotebook(library, destinationId, u"Renamed child"_s, u"clipper-rename"_s);
    QVERIFY2(!failed.value(u"ok"_s).toBool(), qPrintable(failed.value(u"status"_s).toString()));
    QCOMPARE(failed.value(u"status"_s).toString(), u"WriteUnconfirmed"_s);
    QCOMPARE(failed.value(u"unconfirmed"_s).toBool(), true);
    QCOMPARE(failed.value(u"reason"_s).toString(), Library::renameReason(Status::WriteUnconfirmed));
    QCOMPARE(clipper.mutationRequests, writes + 1);
    QCOMPARE(clipper.folders.value(destinationId).value(u"title"_s).toString(), u"Child notebook"_s);
    QCOMPARE(library.notebooks()->get(destinationId).toMap().value(u"title"_s).toString(), u"Child notebook"_s);

    const auto puts = clipper.links;
    const auto renamed = renameNotebook(library, destinationId, u"Renamed child"_s, u"clipper-rename"_s);
    QVERIFY2(renamed.value(u"ok"_s).toBool(), qPrintable(renamed.value(u"status"_s).toString()));
    QCOMPARE(clipper.links, puts + 1);
    QCOMPARE(clipper.folders.value(destinationId).value(u"title"_s).toString(), u"Renamed child"_s);
    QCOMPARE(clipper.folders.value(destinationId).value(parentKey).toString(), folderId);
    const auto row = library.notebooks()->get(destinationId).toMap();
    QCOMPARE(row.value(u"title"_s).toString(), u"Renamed child"_s);
    QCOMPARE(row.value(parentKey).toString(), folderId);

    writes = clipper.mutationRequests;
    QCOMPARE(renameNotebook(library, destinationId, u"Renamed child"_s, u"clipper-rename"_s), renamed);
    QCOMPARE(clipper.mutationRequests, writes);
}

// A move writes the new parent and the times of the notebook and nothing else, so its notes and
// nested notebooks move with it. An empty parent is the top level. A retry with the same key replays
// the result, and a new key refuses the parent that the notebook has now.
void LibraryMoveTest::syncFolderNotebookMove()
{
    SyncFolder folder;
    QVERIFY(folder.seedNested());
    Library library(nullptr, nullptr, folder.index);
    QVERIFY(open(library, folder));
    const auto file = folder.path(folderId);
    const auto before = updatedTime(file);
    QVERIFY(before.isValid());
    // The item files without the lines that a move may change in the moved notebook.
    const auto unmoved = [&folder] {
        static const QRegularExpression changed(u"^(parent_id|updated_time|user_updated_time): .*\\n"_s, QRegularExpression::MultilineOption);
        auto items = folder.items();
        auto &notebook = items[folderId + u".md"_s];
        notebook = QString::fromUtf8(notebook).remove(changed).toUtf8();
        return items;
    };
    const auto rest = unmoved();
    QCOMPARE(rest.size(), 5);

    const auto moved = moveNotebook(library, folderId, destinationId, u"nest"_s);
    const QVariantMap expected{{u"ok"_s, true},
                               {u"id"_s, folderId},
                               {u"title"_s, u"Fixture notebook"_s},
                               {u"parentId"_s, destinationId},
                               {u"status"_s, u"Confirmed"_s},
                               {u"reason"_s, QString()},
                               {u"unconfirmed"_s, false}};
    QCOMPARE(moved, expected);
    QCOMPARE(metadata(file, parentKey), destinationId);
    QVERIFY2(updatedTime(file) > before, qPrintable(metadata(file, u"updated_time"_s)));
    QCOMPARE(unmoved(), rest);
    QCOMPARE(library.notebooks()->get(folderId).toMap().value(parentKey).toString(), destinationId);
    QCOMPARE(library.notebooks()->get(childId).toMap().value(parentKey).toString(), folderId);
    QCOMPARE(library.notes()->childCount(folderId), 1);

    auto items = folder.items();
    QCOMPARE(moveNotebook(library, folderId, destinationId, u"nest"_s), moved);
    const auto again = moveNotebook(library, folderId, destinationId, u"nest-again"_s);
    QVERIFY2(refused(again, Status::InvalidParent), qPrintable(again.value(u"status"_s).toString()));
    QCOMPARE(folder.items(), items);

    const auto top = moveNotebook(library, folderId, QString(), u"top"_s);
    QVERIFY2(top.value(u"ok"_s).toBool(), qPrintable(top.value(u"reason"_s).toString()));
    QCOMPARE(top.value(u"parentId"_s).toString(), QString());
    QVERIFY(readFile(file).contains("\nparent_id: \n"));
    QCOMPARE(unmoved(), rest);
    QCOMPARE(library.notebooks()->get(folderId).toMap().value(parentKey).toString(), QString());

    items = folder.items();
    QCOMPARE(moveNotebook(library, folderId, QString(), u"top"_s), top);
    QCOMPARE(folder.items(), items);
}

void LibraryMoveTest::syncFolderNotebookMoveRefusals_data()
{
    QTest::addColumn<QString>("notebook");
    QTest::addColumn<QString>("parent");
    // The item that has the metadata line, or empty.
    QTest::addColumn<QString>("item");
    QTest::addColumn<QString>("key");
    QTest::addColumn<QString>("value");
    // The item changes after the library read its rows, so only a fresh read shows the problem.
    QTest::addColumn<bool>("late");
    QTest::addColumn<Status>("status");
    QTest::addColumn<QString>("reason");

    const auto inside = u"A notebook cannot move into itself or into a notebook inside it."_s;
    const auto contents = u"Faristol cannot move this notebook. A note or notebook inside it is locked, encrypted or shared."_s;
    const auto shared = u"Faristol cannot move a shared notebook in this library, or move a notebook into one."_s;
    const auto place = u"Faristol cannot confirm where the notebook or its target is now. Check the library, then try again."_s;
    const auto target = Library::notebookMoveReason(Status::InvalidParent);
    const auto source = Library::notebookMoveReason(Status::ReadOnly);
    const auto locked = u"is_locked"_s;
    const auto encrypted = u"encryption_applied"_s;
    const auto deleted = u"deleted_time"_s;
    const auto share = u"share_id"_s;
    const auto one = u"1"_s;
    const auto stamp = QString::number(priorStamp);
    const auto shareId = u"0123456789abcdef0123456789abcdef"_s;
    const QString none;

    QTest::newRow("itself") << folderId << folderId << none << none << none << false << Status::InvalidParent << inside;
    QTest::newRow("notebook inside it") << folderId << childId << none << none << none << false << Status::InvalidParent << inside;
    QTest::newRow("current parent") << childId << folderId << none << none << none << false << Status::InvalidParent
                                    << u"The notebook is already in that notebook."_s;
    QTest::newRow("current top level") << folderId << none << none << none << none << false << Status::InvalidParent
                                       << u"The notebook is already at the top level."_s;
    QTest::newRow("missing notebook") << refusedId << destinationId << none << none << none << false << Status::ItemNotFound
                                      << Library::notebookMoveReason(Status::ItemNotFound);
    QTest::newRow("locked notebook") << folderId << destinationId << folderId << locked << one << false << Status::ReadOnly << source;
    QTest::newRow("shared notebook") << folderId << destinationId << folderId << share << shareId << false << Status::ReadOnly << shared;
    QTest::newRow("missing target") << folderId << refusedId << none << none << none << false << Status::InvalidParent << target;
    QTest::newRow("trashed target") << folderId << destinationId << destinationId << deleted << stamp << false << Status::InvalidParent << target;
    QTest::newRow("target trashed later") << folderId << destinationId << destinationId << deleted << stamp << true << Status::InvalidParent << place;
    QTest::newRow("encrypted target") << folderId << destinationId << destinationId << encrypted << one << false << Status::InvalidParent << target;
    QTest::newRow("shared target") << folderId << destinationId << destinationId << share << shareId << false << Status::InvalidParent << shared;
    QTest::newRow("target shared later") << folderId << destinationId << destinationId << share << shareId << true << Status::InvalidParent << shared;
    QTest::newRow("locked note inside") << folderId << destinationId << otherNoteId << locked << one << false << Status::ReadOnly << contents;
    QTest::newRow("encrypted note inside") << folderId << destinationId << noteId << encrypted << one << true << Status::ReadOnly << contents;
    QTest::newRow("encrypted notebook inside") << folderId << destinationId << childId << encrypted << one << false << Status::ReadOnly << contents;
}

// Each rule refuses with a reason that names it, and no item file changes.
void LibraryMoveTest::syncFolderNotebookMoveRefusals()
{
    QFETCH(QString, notebook);
    QFETCH(QString, parent);
    QFETCH(QString, item);
    QFETCH(QString, key);
    QFETCH(QString, value);
    QFETCH(bool, late);
    QFETCH(Status, status);
    QFETCH(QString, reason);
    SyncFolder folder;
    QVERIFY(folder.seedNested());
    QVERIFY(item.isEmpty() || late || folder.setMetadata(item, key, value));
    Library library(nullptr, nullptr, folder.index);
    QVERIFY(open(library, folder));
    QVERIFY(!late || folder.setMetadata(item, key, value));
    const auto items = folder.items();
    const auto rows = library.notebooks()->rows();

    const auto entry = moveNotebook(library, notebook, parent, u"refused-move"_s);
    QCOMPARE(entry.value(u"reason"_s).toString(), reason);
    QVERIFY2(refused(entry, status), qPrintable(entry.value(u"status"_s).toString()));
    QCOMPARE(entry.value(u"unconfirmed"_s).toBool(), false);
    QCOMPARE(folder.items(), items);
    QCOMPARE(library.notebooks()->rows(), rows);
}

void LibraryMoveTest::readOnlySyncFolderRefusesNotebookMove()
{
    SyncFolder folder;
    QVERIFY(folder.seedNested(true));
    Library library(nullptr, nullptr, folder.index);
    QCOMPARE(library.openSyncFolder(folder.files.path()), QString());
    QTRY_COMPARE(library.sourceKind(), LibrarySource::Kind::Folder);
    QVERIFY(library.syncFolderReadOnly());
    const auto items = folder.items();

    const auto entry = moveNotebook(library, folderId, destinationId, u"read-only-notebook-move"_s);
    QVERIFY2(refused(entry, Status::ReadOnly), qPrintable(entry.value(u"status"_s).toString()));
    QCOMPARE(folder.items(), items);
}

// The Web Clipper service moves a notebook with one PUT, although it cannot trash notebooks. When
// the PUT lands but Faristol cannot confirm it, a retry with the same key finishes the move without
// a second PUT. A note of the notebook in an unconfirmed trash batch refuses a new move.
void LibraryMoveTest::clipperNotebookMove()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    FaristolClientCredentials credentials(directory.filePath(u"clients.json"_s));
    ClipperFixture clipper;
    QVERIFY(clipper.start(credentials));
    clipper.seedItem(u"folders"_s, destinationId, {{parentKey, QString()}, {u"title"_s, u"Destination notebook"_s}});
    clipper.seedItem(u"folders"_s, childId, {{parentKey, folderId}, {u"title"_s, u"Child notebook"_s}});
    clipper.seedItem(u"notes"_s, noteId, {{parentKey, childId}, {u"title"_s, u"Fixture note"_s}, {u"body"_s, u"The note body."_s}});
    Api service;
    Library library(&service, nullptr, directory.filePath(u"index"_s));
    library.connectService(u"loopback-clipper-fixture"_s, clipper.port());
    QTRY_VERIFY_WITH_TIMEOUT(library.apiMetadataReady(), signalTimeout);
    QVERIFY(!library.canTrashNotebooks());
    const auto rowParent = [&library] {
        return library.notebooks()->get(folderId).toMap().value(parentKey).toString();
    };

    const auto child = clipper.folders.value(childId);
    auto writes = clipper.mutationRequests;
    clipper.missLinkConfirmation = true;
    const auto unconfirmed = moveNotebook(library, folderId, destinationId, u"clipper-notebook-move"_s);
    QCOMPARE(unconfirmed.value(u"status"_s).toString(), u"WriteUnconfirmed"_s);
    QCOMPARE(unconfirmed.value(u"ok"_s).toBool(), false);
    QCOMPARE(unconfirmed.value(u"unconfirmed"_s).toBool(), true);
    QCOMPARE(unconfirmed.value(u"reason"_s).toString(), Library::notebookMoveReason(Status::WriteUnconfirmed));
    QCOMPARE(clipper.mutationRequests, writes + 1);
    QCOMPARE(clipper.folders.value(folderId).value(parentKey).toString(), destinationId);
    QCOMPARE(rowParent(), QString());

    const auto moved = moveNotebook(library, folderId, destinationId, u"clipper-notebook-move"_s);
    QVERIFY2(moved.value(u"ok"_s).toBool(), qPrintable(moved.value(u"status"_s).toString()));
    QCOMPARE(rowParent(), destinationId);
    QCOMPARE(moveNotebook(library, folderId, destinationId, u"clipper-notebook-move"_s), moved);
    QCOMPARE(clipper.mutationRequests, writes + 1);
    QCOMPARE(clipper.folders.value(childId), child);

    QSignalSpy trashed(&library, &Library::trashFinished);
    clipper.refuseLink = true;
    library.moveToTrash(false, noteId, u"clipper-trash-inside"_s);
    QTRY_VERIFY_WITH_TIMEOUT(!trashed.isEmpty(), signalTimeout);
    QCOMPARE(trashed.first().at(1).toMap().value(u"status"_s).toString(), u"WriteUnconfirmed"_s);
    writes = clipper.mutationRequests;
    const auto pending = moveNotebook(library, folderId, QString(), u"clipper-pending-notebook-move"_s);
    QVERIFY2(refused(pending, Status::OperationInProgress), qPrintable(pending.value(u"status"_s).toString()));
    QCOMPARE(pending.value(u"unconfirmed"_s).toBool(), false);
    QCOMPARE(clipper.mutationRequests, writes);
    QCOMPARE(clipper.folders.value(folderId).value(parentKey).toString(), destinationId);
}

QTEST_GUILESS_MAIN(LibraryMoveTest)
#include "librarymovetest.moc"
