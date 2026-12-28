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

// Moves `id` to `notebook` and returns the one noteMoveFinished entry for the request, or an empty map.
QVariantMap moveNote(Library &library, const QString &id, const QString &notebook, const QString &key)
{
    QSignalSpy finished(&library, &Library::noteMoveFinished);
    const auto requestId = library.moveNote(id, notebook, key);
    if (!QTest::qWaitFor(
            [&finished] {
                return !finished.isEmpty();
            },
            signalTimeout))
        return {};
    const auto arguments = finished.takeFirst();
    return arguments.at(0).toString() == requestId ? arguments.at(1).toMap() : QVariantMap();
}

// Renames the notebook `id` to `title` and returns the one notebookRenameFinished entry for the
// request, or an empty map.
QVariantMap renameNotebook(Library &library, const QString &id, const QString &title, const QString &key)
{
    QSignalSpy finished(&library, &Library::notebookRenameFinished);
    const auto requestId = library.renameNotebook(id, title, key);
    if (!QTest::qWaitFor(
            [&finished] {
                return !finished.isEmpty();
            },
            signalTimeout))
        return {};
    const auto arguments = finished.takeFirst();
    return arguments.at(0).toString() == requestId ? arguments.at(1).toMap() : QVariantMap();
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
    bool addNotebook(const QString &id, const QString &title, qint64 deleted = 0, const QString &extra = {})
    {
        return writeFile(path(id),
                         u"%1\n\nid: %2\nparent_id: \nupdated_time: 2023-11-14T22:13:20.000Z\ndeleted_time: %3\n%4type_: 2"_s.arg(title, id)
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
    QVERIFY(!LibrarySource::crossShareReason().isEmpty());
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

QTEST_GUILESS_MAIN(LibraryMoveTest)
#include "librarymovetest.moc"
