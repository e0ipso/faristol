#include "Api.h"
#include "FaristolClientCredentials.h"
#include "Library.h"
#include "clipperfixture.h"
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

using namespace Qt::StringLiterals;

namespace
{
using FaristolTest::ClipperFixture;

const auto &folderId = ClipperFixture::folderId;
const auto parentId = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
const auto childId = u"cccccccccccccccccccccccccccccccc"_s;
const auto noteId = u"11111111111111111111111111111111"_s;
const auto childNoteId = u"22222222222222222222222222222222"_s;
const auto oldNoteId = u"33333333333333333333333333333333"_s;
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

// The deleted_time of a sync folder item file, or -1 when the file has none.
qint64 deletedTime(const QString &path)
{
    static const QRegularExpression line(u"^deleted_time: (\\d+)$"_s, QRegularExpression::MultilineOption);
    const auto match = line.match(QString::fromUtf8(readFile(path)));
    return match.hasMatch() ? match.captured(1).toLongLong() : -1;
}

// The result of the one signal for `requestId` on `spy`, or an empty map.
QVariantMap signalResult(QSignalSpy &spy, const QString &requestId)
{
    if (!QTest::qWaitFor(
            [&spy] {
                return !spy.isEmpty();
            },
            signalTimeout))
        return {};
    const auto arguments = spy.takeFirst();
    return arguments.at(0).toString() == requestId ? arguments.at(1).toMap() : QVariantMap();
}

struct Trashed {
    QString revision;
    QVariantMap result;
};

Trashed moveToTrash(Library &library, bool notebook, const QString &id, const QString &key, const QString &revision = {})
{
    QSignalSpy read(&library, &Library::trashRevisionRead);
    QSignalSpy finished(&library, &Library::trashFinished);
    const auto requestId = library.moveToTrash(notebook, id, key, revision);
    auto result = signalResult(finished, requestId);
    const auto readRevision = read.isEmpty() || read.first().at(0).toString() != requestId ? QString() : read.first().at(1).toString();
    return {readRevision, result};
}

QVariantMap restoreFromTrash(Library &library, bool notebook, const QString &id, const QString &etag, const QString &key)
{
    QSignalSpy finished(&library, &Library::trashFinished);
    return signalResult(finished, library.restoreFromTrash(notebook, id, etag, key));
}

QVariantMap inspectTrash(Library &library, bool notebook, const QString &id)
{
    QSignalSpy inspected(&library, &Library::trashInspected);
    return signalResult(inspected, library.inspectTrash(notebook, id));
}

// A Joplin sync folder on disk, and the index directory where Library keeps its trash journal.
struct SyncFolder {
    QTemporaryDir directory;
    QDir files{directory.filePath(u"library"_s)};
    QString index = directory.filePath(u"index"_s);

    bool seed(bool encrypted = false)
    {
        const QByteArray info = encrypted ? R"({"version":3,"e2ee":{"value":true,"updatedTime":0}})" : R"({"version":3})";
        return directory.isValid() && QDir().mkpath(files.path()) && writeFile(files.filePath(u"info.json"_s), info)
            && addNotebook(folderId, {}, u"Fixture notebook"_s);
    }

    bool addNotebook(const QString &id, const QString &parent, const QString &title = u"Nested notebook"_s)
    {
        return writeFile(path(id),
                         u"%1\n\nid: %2\nparent_id: %3\nupdated_time: 2023-11-14T22:13:20.000Z\ndeleted_time: 0\ntype_: 2"_s.arg(title, id, parent).toUtf8());
    }

    // `extra` adds metadata lines, such as "is_conflict: 1".
    bool addNote(const QString &id, const QString &parent, qint64 deleted = 0, const QString &extra = {})
    {
        return writeFile(path(id),
                         u"Fixture note\n\nThe note body.\n\nid: %1\nparent_id: %2\nupdated_time: 2023-11-14T22:13:20.000Z\n"
                         "deleted_time: %3\n%4markup_language: 1\ntype_: 1"_s.arg(id, parent)
                             .arg(deleted)
                             .arg(extra.isEmpty() ? QString() : extra + u'\n')
                             .toUtf8());
    }

    QString path(const QString &id) const
    {
        return files.filePath(id + u".md"_s);
    }
};

// Opens `folder` in `library` and waits until the trash pipeline can use it.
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

// Move to trash and Restore from trash on the desktop Library, against a sync folder and a
// Web Clipper fixture, with the retry and read-only rules that the UI relies on.
class LibraryTrashTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void syncFolderNoteTrashAndRestore();
    void syncFolderNotebookTrashAndRestore();
    void retryAfterRestartReplays();
    void unwritableMemberBlocksNotebook_data();
    void unwritableMemberBlocksNotebook();
    void canTrashFollowsSource();
    void capabilitiesFollowSource();
    void clipperTrash();
};

// A note trash is a soft delete, a retry with the same key replays it, and Undo restores it.
void LibraryTrashTest::syncFolderNoteTrashAndRestore()
{
    SyncFolder folder;
    QVERIFY(folder.seed());
    QVERIFY(folder.addNote(noteId, folderId));
    Library library(nullptr, nullptr, folder.index);
    QVERIFY(open(library, folder));
    QVERIFY(library.canTrash());

    const auto [revision, trashed] = moveToTrash(library, false, noteId, u"note-trash"_s);
    QVERIFY(!revision.isEmpty());
    QVERIFY2(trashed.value(u"ok"_s).toBool(), qPrintable(trashed.value(u"reason"_s).toString()));
    QCOMPARE(trashed.value(u"status"_s).toString(), u"Confirmed"_s);
    QCOMPARE(trashed.value(u"restore"_s).toBool(), false);
    QCOMPARE(trashed.value(u"id"_s).toString(), noteId);
    QCOMPARE(trashed.value(u"title"_s).toString(), u"Fixture note"_s);
    QCOMPARE(trashed.value(u"changedCount"_s).toInt(), 1);
    QCOMPARE(trashed.value(u"reason"_s).toString(), QString());
    const auto etag = trashed.value(u"etag"_s).toString();
    QVERIFY(!etag.isEmpty());
    QVERIFY(deletedTime(folder.path(noteId)) > 0);
    const auto trashedBytes = readFile(folder.path(noteId));

    // The item has changed since the first read, so the replay must send the first revision.
    const auto replay = moveToTrash(library, false, noteId, u"note-trash"_s);
    QCOMPARE(replay.revision, revision);
    QCOMPARE(replay.result, trashed);
    QCOMPARE(readFile(folder.path(noteId)), trashedBytes);

    const auto restored = restoreFromTrash(library, false, noteId, etag, u"note-restore"_s);
    QVERIFY2(restored.value(u"ok"_s).toBool(), qPrintable(restored.value(u"reason"_s).toString()));
    QCOMPARE(restored.value(u"restore"_s).toBool(), true);
    QCOMPARE(restored.value(u"title"_s).toString(), u"Fixture note"_s);
    QCOMPARE(deletedTime(folder.path(noteId)), 0);
}

// A notebook trash moves its live subtree as one batch; restore brings back only that batch.
void LibraryTrashTest::syncFolderNotebookTrashAndRestore()
{
    SyncFolder folder;
    QVERIFY(folder.seed());
    QVERIFY(folder.addNotebook(parentId, folderId));
    QVERIFY(folder.addNotebook(childId, parentId));
    QVERIFY(folder.addNote(noteId, parentId));
    QVERIFY(folder.addNote(childNoteId, childId));
    QVERIFY(folder.addNote(oldNoteId, childId, priorStamp));
    Library library(nullptr, nullptr, folder.index);
    QVERIFY(open(library, folder));
    const auto oldNoteBytes = readFile(folder.path(oldNoteId));
    const QStringList batch{parentId, childId, noteId, childNoteId};

    const auto inspection = inspectTrash(library, true, parentId);
    QCOMPARE(inspection.value(u"notebooks"_s).toInt(), 1);
    QCOMPARE(inspection.value(u"notes"_s).toInt(), 2);
    QCOMPARE(inspection.value(u"blockedReason"_s).toString(), QString());

    const auto trashed = moveToTrash(library, true, parentId, u"notebook-trash"_s).result;
    QVERIFY2(trashed.value(u"ok"_s).toBool(), qPrintable(trashed.value(u"reason"_s).toString()));
    QCOMPARE(trashed.value(u"notebook"_s).toBool(), true);
    QCOMPARE(trashed.value(u"title"_s).toString(), u"Nested notebook"_s);
    QCOMPARE(trashed.value(u"changedCount"_s).toInt(), batch.size());
    for (const auto &id : batch)
        QVERIFY2(deletedTime(folder.path(id)) > 0, qPrintable(id));
    QCOMPARE(readFile(folder.path(oldNoteId)), oldNoteBytes);

    const auto restored = restoreFromTrash(library, true, parentId, trashed.value(u"etag"_s).toString(), u"notebook-restore"_s);
    QVERIFY2(restored.value(u"ok"_s).toBool(), qPrintable(restored.value(u"reason"_s).toString()));
    QCOMPARE(restored.value(u"changedCount"_s).toInt(), batch.size());
    for (const auto &id : batch)
        QVERIFY2(deletedTime(folder.path(id)) == 0, qPrintable(id));
    QCOMPARE(deletedTime(folder.path(oldNoteId)), priorStamp);
    QCOMPARE(readFile(folder.path(oldNoteId)), oldNoteBytes);
}

// The journal outlives Library: a retry with the same key and the revision that the first attempt
// read replays the trash instead of refusing the reused key.
void LibraryTrashTest::retryAfterRestartReplays()
{
    SyncFolder folder;
    QVERIFY(folder.seed());
    QVERIFY(folder.addNote(noteId, folderId));
    const auto key = u"restart-trash"_s;
    Trashed first;
    {
        Library library(nullptr, nullptr, folder.index);
        QVERIFY(open(library, folder));
        first = moveToTrash(library, false, noteId, key);
    }
    QVERIFY2(first.result.value(u"ok"_s).toBool(), qPrintable(first.result.value(u"reason"_s).toString()));
    QVERIFY(!first.revision.isEmpty());
    const auto trashedBytes = readFile(folder.path(noteId));

    Library restarted(nullptr, nullptr, folder.index);
    QVERIFY(open(restarted, folder));
    const auto retry = moveToTrash(restarted, false, noteId, key, first.revision);
    QVERIFY2(retry.result.value(u"ok"_s).toBool(), qPrintable(retry.result.value(u"status"_s).toString()));
    QCOMPARE(retry.revision, first.revision);
    QCOMPARE(retry.result.value(u"etag"_s), first.result.value(u"etag"_s));
    QCOMPARE(readFile(folder.path(noteId)), trashedBytes);
}

void LibraryTrashTest::unwritableMemberBlocksNotebook_data()
{
    QTest::addColumn<QString>("metadata");
    QTest::newRow("conflict copy") << u"is_conflict: 1"_s;
    QTest::newRow("encrypted") << u"encryption_applied: 1"_s;
}

// A notebook with a note that Faristol must not change is reported blocked and stays unchanged.
void LibraryTrashTest::unwritableMemberBlocksNotebook()
{
    QFETCH(QString, metadata);
    SyncFolder folder;
    QVERIFY(folder.seed());
    QVERIFY(folder.addNotebook(parentId, folderId));
    QVERIFY(folder.addNote(noteId, parentId));
    QVERIFY(folder.addNote(childNoteId, parentId, 0, metadata));
    Library library(nullptr, nullptr, folder.index);
    QVERIFY(open(library, folder));

    const auto inspection = inspectTrash(library, true, parentId);
    QVERIFY(!inspection.value(u"blockedReason"_s).toString().isEmpty());

    const auto before = readFile(folder.path(parentId));
    const auto trashed = moveToTrash(library, true, parentId, u"blocked-trash"_s).result;
    QVERIFY(!trashed.isEmpty());
    QVERIFY(!trashed.value(u"ok"_s).toBool());
    QVERIFY(!trashed.value(u"reason"_s).toString().isEmpty());
    QCOMPARE(readFile(folder.path(parentId)), before);
    QCOMPARE(deletedTime(folder.path(noteId)), 0);
}

void LibraryTrashTest::canTrashFollowsSource()
{
    SyncFolder readOnly;
    QVERIFY(readOnly.seed(true));
    QVERIFY(readOnly.addNote(noteId, folderId));
    SyncFolder writable;
    QVERIFY(writable.seed());
    Library library(nullptr, nullptr, writable.index);
    QSignalSpy changed(&library, &Library::canTrashChanged);

    library.openFixture({QVariantMap{{u"id"_s, folderId}, {u"title"_s, u"Fixture notebook"_s}, {u"parent_id"_s, QString()}}}, {});
    QTRY_COMPARE(library.sourceKind(), LibrarySource::Kind::Fixture);
    QVERIFY(!library.canTrash());

    QCOMPARE(library.openSyncFolder(readOnly.files.path()), QString());
    QTRY_COMPARE(library.sourceKind(), LibrarySource::Kind::Folder);
    QVERIFY(library.syncFolderReadOnly());
    QVERIFY(!library.canTrash());
    const auto refused = moveToTrash(library, false, noteId, {}).result;
    QCOMPARE(refused.value(u"status"_s).toString(), u"ReadOnly"_s);
    QVERIFY(!refused.value(u"reason"_s).toString().isEmpty());
    QCOMPARE(deletedTime(readOnly.path(noteId)), 0);

    changed.clear();
    QVERIFY(open(library, writable));
    QVERIFY(library.canTrash());
    QVERIFY(!changed.isEmpty());
}

// Each source declares what Faristol may offer. A sync folder answers while it opens, before its
// rows arrive, and a folder with end-to-end encryption offers no writes.
void LibraryTrashTest::capabilitiesFollowSource()
{
    SyncFolder writable;
    QVERIFY(writable.seed());
    SyncFolder readOnly;
    QVERIFY(readOnly.seed(true));
    Library library(nullptr, nullptr, writable.index);
    // {canSaveNotes, canCreateNotebooks, canTrashNotebooks, canOpenInJoplin, canEditShared}
    const auto capabilities = [](const Library &shown) {
        return QList<bool>{shown.canSaveNotes(), shown.canCreateNotebooks(), shown.canTrashNotebooks(), shown.canOpenInJoplin(), shown.canEditShared()};
    };
    // What the properties answered at each change signal.
    QList<QList<bool>> notified;
    connect(&library, &Library::capabilitiesChanged, &library, [&]() {
        notified.append(capabilities(library));
    });
    QCOMPARE(library.sourceKind(), LibrarySource::Kind::None);
    QCOMPARE(capabilities(library), QList<bool>({false, false, false, false, false}));

    // No library is active yet, so only the opening folder can change the answers.
    QCOMPARE(library.openSyncFolder(writable.files.path()), QString());
    QCOMPARE(library.sourceKind(), LibrarySource::Kind::None);
    QCOMPARE(capabilities(library), QList<bool>({true, true, true, true, false}));
    QVERIFY(!notified.isEmpty());
    QCOMPARE(notified.last(), capabilities(library));
    QTRY_COMPARE(library.sourceKind(), LibrarySource::Kind::Folder);
    QCOMPARE(capabilities(library), QList<bool>({true, true, true, true, false}));
    QCOMPARE(library.notebookTrashRefusal(), QString());

    notified.clear();
    QCOMPARE(library.openSyncFolder(readOnly.files.path()), QString());
    QCOMPARE(capabilities(library), QList<bool>({false, false, false, true, false}));
    QCOMPARE(notified.last(), capabilities(library));
    QTRY_COMPARE(library.sourceKind(), LibrarySource::Kind::Folder);
    QCOMPARE(capabilities(library), QList<bool>({false, false, false, true, false}));

    notified.clear();
    library.openFixture({QVariantMap{{u"id"_s, folderId}, {u"title"_s, u"Fixture notebook"_s}, {u"parent_id"_s, QString()}}}, {});
    QTRY_COMPARE(library.sourceKind(), LibrarySource::Kind::Fixture);
    QCOMPARE(capabilities(library), QList<bool>({true, false, false, false, false}));
    QCOMPARE(notified.last(), capabilities(library));

    auto *scratchpad = library.scratchpad();
    QVERIFY(scratchpad);
    QCOMPARE(scratchpad->openScratchpad(), QString());
    QTRY_COMPARE(scratchpad->sourceKind(), LibrarySource::Kind::Scratchpad);
    QCOMPARE(capabilities(*scratchpad), QList<bool>({true, false, false, false, false}));

    notified.clear();
    library.close();
    QCOMPARE(library.sourceKind(), LibrarySource::Kind::None);
    QCOMPARE(capabilities(library), QList<bool>({false, false, false, false, false}));
    QCOMPARE(notified.last(), capabilities(library));
}

// The Web Clipper service trashes and restores notes, but cannot list locked notes, so it never
// moves a notebook.
void LibraryTrashTest::clipperTrash()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    FaristolClientCredentials credentials(directory.filePath(u"clients.json"_s));
    ClipperFixture clipper;
    QVERIFY(clipper.start(credentials));
    const auto deleted = u"deleted_time"_s;
    clipper.seedItem(u"folders"_s, parentId, {{u"parent_id"_s, folderId}, {u"title"_s, u"Nested notebook"_s}});
    clipper.seedItem(u"notes"_s, noteId, {{u"parent_id"_s, folderId}, {u"title"_s, u"Fixture note"_s}, {u"body"_s, u"The note body."_s}});
    clipper.seedItem(u"notes"_s, childNoteId, {{u"parent_id"_s, parentId}, {u"title"_s, u"Child note"_s}, {u"body"_s, u"The note body."_s}});
    Api service;
    Library library(&service, nullptr, directory.filePath(u"index"_s));
    library.connectService(u"loopback-clipper-fixture"_s, clipper.port());
    QTRY_VERIFY_WITH_TIMEOUT(library.apiMetadataReady(), signalTimeout);
    QCOMPARE(library.sourceKind(), LibrarySource::Kind::Service);
    QVERIFY(library.canTrash());
    QVERIFY(library.canSaveNotes());
    QVERIFY(library.canCreateNotebooks());
    QVERIFY(library.canOpenInJoplin());
    QVERIFY(!library.canTrashNotebooks());
    QVERIFY(!library.notebookTrashRefusal().isEmpty());

    const auto trashed = moveToTrash(library, false, noteId, u"clipper-note-trash"_s).result;
    QVERIFY2(trashed.value(u"ok"_s).toBool(), qPrintable(trashed.value(u"reason"_s).toString()));
    QVERIFY(clipper.notes.value(noteId).value(deleted).toInteger() > 0);
    const auto restored = restoreFromTrash(library, false, noteId, trashed.value(u"etag"_s).toString(), u"clipper-note-restore"_s);
    QVERIFY2(restored.value(u"ok"_s).toBool(), qPrintable(restored.value(u"reason"_s).toString()));
    QCOMPARE(clipper.notes.value(noteId).value(deleted).toInteger(), 0);

    QVERIFY(!inspectTrash(library, true, parentId).value(u"blockedReason"_s).toString().isEmpty());
    const auto writes = clipper.mutationRequests;
    const auto notebook = moveToTrash(library, true, parentId, u"clipper-notebook-trash"_s).result;
    QVERIFY(!notebook.isEmpty());
    QVERIFY(!notebook.value(u"ok"_s).toBool());
    QVERIFY(!notebook.value(u"reason"_s).toString().isEmpty());
    QCOMPARE(clipper.mutationRequests, writes);
    QCOMPARE(clipper.folders.value(parentId).value(deleted).toInteger(), 0);
    QCOMPARE(clipper.notes.value(childNoteId).value(deleted).toInteger(), 0);
}

QTEST_GUILESS_MAIN(LibraryTrashTest)
#include "librarytrashtest.moc"
