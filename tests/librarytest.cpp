#include "FaristolServer.h"
#include "JoplinItemCodec.h"
#include "LibraryOperations.h"
#include "SyncFolderSource.h"
#include "SyncTarget.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#ifdef Q_OS_UNIX
#include <csignal>
#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

using namespace Qt::StringLiterals;

namespace
{
// Exercise the shared server lifecycle on a real loopback socket. Production HTTP
// and TLS handling will supply a separate listener.
class LoopbackListener : public FaristolServer::Listener
{
public:
    QString start(LibraryOperations &library, FaristolClientCredentials &, const FaristolListenerSettings &settings, const FaristolServerPaths &paths) override
    {
        if (!socket.listen(settings.address, settings.port))
            return socket.errorString();
        operations = &library;
        statePaths = paths;
        return {};
    }

    void stop() override
    {
        socket.close();
    }

    QTcpServer socket;
    LibraryOperations *operations = nullptr;
    FaristolServerPaths statePaths;
};

bool writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size() && file.flush();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Every entry name, hidden ones included, with the content of each file.
QMap<QString, QByteArray> folderSnapshot(const QString &path)
{
    QMap<QString, QByteArray> snapshot;
    const QDir dir(path);
    for (const auto &name : dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
        snapshot.insert(name, readFile(dir.filePath(name)));
    return snapshot;
}

// A source whose sync answers at once, with the rows that the library shows.
class SyncingSource : public SyncFolderSource
{
public:
    Capabilities capabilities() const override
    {
        return {.sync = true};
    }

    void syncLibrary(ShownRows shown, StillCurrent current, SyncDone done) override
    {
        ++syncs;
        Q_EMIT libraryChanged({}, {QVariantMap{{u"id"_s, u"added"_s}, {u"title"_s, u"Added"_s}}}, {});
        rows = shown();
        done(current() ? u"Fixture reason"_s : u"Not current"_s);
    }

    int syncs = 0;
    NotebookTree rows;
};

// Keeps the worker threads busy, so a job that starts now runs after release.
class WorkerHold
{
public:
    WorkerHold()
        : held(QThreadPool::globalInstance()->maxThreadCount())
    {
        for (int i = 0; i < held; ++i)
            QThreadPool::globalInstance()->start([gate = gate]() {
                gate->acquire();
            });
    }

    ~WorkerHold()
    {
        release();
    }

    void release()
    {
        gate->release(std::exchange(held, 0));
    }

private:
    std::shared_ptr<QSemaphore> gate = std::make_shared<QSemaphore>();
    int held;
};

QString itemIdOf(char digit)
{
    return QString(32, QLatin1Char(digit));
}

const auto travel = itemIdOf('a');
const auto archive = itemIdOf('b');
const auto packing = itemIdOf('1');
const auto route = itemIdOf('2');
const auto ferry = itemIdOf('3');
const auto hotel = itemIdOf('4');

// A sync folder with two notebooks and four notes, open in a library as Faristol's window opens it.
// The test changes the files as Joplin does.
struct SyncFolderLibrary {
    QTemporaryDir directory;
    const QDir folder{directory.filePath(u"sync"_s)};
    SyncFolderSource source;
    LibraryOperations library{source, directory.filePath(u"search"_s), u"fixture"_s};
    QSignalSpy indexed{&library, &LibraryOperations::searchLoadFinished};
    QSignalSpy synced{&library, &LibraryOperations::syncFinished};
    QSignalSpy changed{&source, &LibrarySource::libraryChanged};
    QSignalSpy bodies{&source, &LibrarySource::searchBodiesReady};
    // The signals that a sync must not emit.
    QSignalSpy started{&source, &LibrarySource::libraryStarted};
    QSignalSpy listed{&source, &LibrarySource::libraryListed};
    QSignalSpy progress{&source, &LibrarySource::loadProgress};
    QSignalSpy failed{&source, &LibrarySource::failed};
    qint64 time = 1700000000000;

    SyncFolderLibrary()
    {
        QDir().mkpath(folder.path());
        setEncryption(false);
        writeNotebook(travel, {}, u"Travel"_s);
        writeNotebook(archive, travel, u"Archive"_s);
        writeNote(packing, travel, u"Packing"_s, u"passport"_s);
        writeNote(route, travel, u"Route"_s, u"coastal"_s);
        writeNote(ferry, archive, u"Ferry"_s, u"harbour"_s);
        writeNote(hotel, archive, u"Hotel"_s, u"balcony"_s);
    }

    QString path(const QString &id) const
    {
        return folder.filePath(id + u".md"_s);
    }

    // Writes an item file with a later time, in the file and on it.
    bool write(const QString &id, const QByteArray &content)
    {
        QFile file(path(id));
        return writeFile(path(id), content) && file.open(QIODevice::ReadWrite)
            && file.setFileTime(QDateTime::fromMSecsSinceEpoch(time), QFileDevice::FileModificationTime);
    }

    bool writeNote(const QString &id, const QString &parent, const QString &title, const QString &body)
    {
        return write(id, JoplinItemCodec::newNoteContent(id, parent, title, body, time += 5000, {}));
    }

    bool writeNotebook(const QString &id, const QString &parent, const QString &title)
    {
        return write(id, JoplinItemCodec::newFolderContent(id, parent, title, time += 5000, {}));
    }

    // Sets a property of an item, as Joplin does when it trashes or encrypts the item.
    bool setProperty(const QString &id, const QString &key, const QString &value)
    {
        auto item = JoplinItemCodec::splitItem(readFile(path(id)));
        if (!item)
            return false;
        JoplinItemCodec::setItemProperty(item->properties, key, value);
        JoplinItemCodec::setItemProperty(item->properties, u"updated_time"_s, JoplinItemCodec::joplinTime(time += 5000));
        return write(id, JoplinItemCodec::serializeItem(*item));
    }

    bool setEncryption(bool on)
    {
        return writeFile(folder.filePath(u"info.json"_s), on ? R"({"version":3,"e2ee":{"value":true}})" : R"({"version":3,"e2ee":{"value":false}})");
    }

    void clear()
    {
        for (auto *spy : {&indexed, &synced, &changed, &bodies, &started, &listed, &progress, &failed})
            spy->clear();
    }

    // Opens the folder and waits for the index.
    bool open()
    {
        source.open(folder.path(), true);
        const bool ready = QTest::qWaitFor([this]() {
            return indexed.count() == 1;
        });
        clear();
        return ready;
    }

    // Syncs, and gives the reason or "no answer".
    QString sync()
    {
        clear();
        library.sync();
        return answer();
    }

    QString answer()
    {
        const bool answered = QTest::qWaitFor([this]() {
            return !synced.isEmpty();
        });
        return answered ? synced.first().first().toString() : u"no answer"_s;
    }

    // A sync says nothing but its rows, its bodies and its answer.
    bool quiet() const
    {
        return started.isEmpty() && listed.isEmpty() && progress.isEmpty() && failed.isEmpty();
    }

    // The rows and the removed IDs of the one libraryChanged since the last sync started, sorted.
    QStringList changedIds(int argument) const
    {
        QStringList ids;
        if (changed.count() != 1)
            return {u"%1 libraryChanged"_s.arg(changed.count())};
        if (argument == 2)
            ids = changed.first().at(2).toStringList();
        for (const auto &row : argument < 2 ? changed.first().at(argument).toList() : QVariantList())
            ids.append(row.toMap().value(u"id"_s).toString());
        ids.sort();
        return ids;
    }

    QStringList bodyIds() const
    {
        QStringList ids;
        for (const auto &batch : bodies)
            ids.append(batch.first().toMap().keys());
        ids.sort();
        return ids;
    }

    QVariant value(const QString &id, const QString &key)
    {
        const auto *rows = library.notebooks()->has(id) ? library.notebooks() : library.notes();
        return rows->get(id).toMap().value(key);
    }

    // The notes whose title or body holds `term`, from the index.
    QStringList find(const QString &term)
    {
        bool flushed = false;
        library.searchIndex()->flush([&flushed]() {
            flushed = true;
        });
        QSignalSpy results(library.searchIndex(), &SearchIndex::resultsReady);
        if (!QTest::qWaitFor([&flushed]() {
                return flushed;
            }))
            return {u"no flush"_s};
        const auto generation = library.searchIndex()->search(term, 10, SearchIndex::Workspace);
        QStringList ids;
        const bool found = QTest::qWaitFor([&]() {
            return !results.isEmpty() && results.last().first().toInt() == generation;
        });
        if (!found)
            return {u"no results"_s};
        for (const auto &hit : results.last().at(2).toList())
            ids.append(hit.toMap().value(u"id"_s).toString());
        ids.sort();
        return ids;
    }
};
}

class LibraryTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void browseSearchAndEdit();
    void removesManyRows();
    void syncsTheShownRows();
    void syncAppliesFolderChanges();
    void syncKeepsFaristolWrites();
    void syncKeepsUnreadableFiles();
    void syncFailsWithoutTheFolder();
    void syncFailsWhenTheFolderGoesDuringTheScan();
    void syncKeepsTheFirstBodyRead();
    void syncFollowsEncryption();
    void anotherFolderDropsASync();
    void initializeEmptyFolder();
    void initializeRefusesFolderWithEntries_data();
    void initializeRefusesFolderWithEntries();
    void initializeRefusesReadOnlyFolder();
    void initializeRefusesUnlistableFolder();
    void initializeFailureLeavesFolderEmpty();
    void initializeRefusesInvalidPaths();
    void initializeRefusesInitializedFolder();
};

// Neighbours leave together, and a view that reads the model between two steps gets the right rows.
void LibraryTest::removesManyRows()
{
    LibraryModel model(LibraryModel::Kind::Notes);
    QVariantList rows;
    for (int i = 0; i < 8; ++i)
        rows.append(QVariantMap{{u"id"_s, QString::number(i)}, {u"parent_id"_s, i < 4 ? u"a"_s : u"b"_s}});
    model.reset(rows);
    QList<std::pair<int, int>> steps;
    connect(&model, &QAbstractItemModel::rowsRemoved, this, [&](const QModelIndex &, int first, int last) {
        steps.append({first, last});
        QCOMPARE(model.at(model.rowOf(u"7"_s)).value(u"id"_s).toString(), u"7"_s);
    });

    model.remove({u"1"_s, u"5"_s, u"2"_s, u"5"_s, u"missing"_s});

    QCOMPARE(steps, (QList<std::pair<int, int>>{{5, 5}, {1, 2}}));
    QStringList left;
    for (int row = 0; row < model.count(); ++row) {
        left.append(model.id(row));
        QCOMPARE(model.rowOf(model.id(row)), row);
    }
    QCOMPARE(left, QStringList({u"0"_s, u"3"_s, u"4"_s, u"6"_s, u"7"_s}));
    QVERIFY(!model.has(u"5"_s));
    QCOMPARE(model.childCount(u"a"_s), 2);
    QCOMPARE(model.childCount(u"b"_s), 3);
}

void LibraryTest::browseSearchAndEdit()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    QVERIFY(root.mkdir(u"sync"_s));
    const QDir sync(root.filePath(u"sync"_s));
    const auto folderId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    const auto noteId = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
    const auto notePath = sync.filePath(noteId + u".md"_s);
    const auto infoPath = sync.filePath(u"info.json"_s);
    QVERIFY(writeFile(infoPath, R"({"version":3})"));
    QVERIFY(writeFile(sync.filePath(folderId + u".md"_s), "Fixture notebook\n\nid: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nparent_id: \ntype_: 2"));
    const auto original = JoplinItemCodec::newNoteContent(noteId, folderId, u"Fixture note"_s, u"Searchable alder text"_s, 1700000000000, {});
    QVERIFY(writeFile(notePath, original));

    LoopbackListener listener;
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        const FaristolServerPaths paths{root.filePath(u"clients.json"_s), root.filePath(u"certificate.pem"_s), root.filePath(u"key.pem"_s)};
        FaristolServer server(library, listener, {QHostAddress::LocalHost, 0}, paths);
        QVERIFY(!listener.socket.isListening());
        QCOMPARE(server.start(), QString());
        QVERIFY(server.isRunning());
        QCOMPARE(listener.socket.serverAddress(), QHostAddress(QHostAddress::LocalHost));
        QCOMPARE(listener.operations, &library);
        QCOMPARE(listener.statePaths.credentials, paths.credentials);
        QCOMPARE(listener.statePaths.certificate, paths.certificate);
        QCOMPARE(listener.statePaths.privateKey, paths.privateKey);

        QTcpSocket client;
        client.connectToHost(QHostAddress::LocalHost, listener.socket.serverPort());
        QVERIFY(client.waitForConnected());
        QTRY_VERIFY(listener.socket.hasPendingConnections());
        delete listener.socket.nextPendingConnection();

        QSignalSpy indexed(&library, &LibraryOperations::searchLoadFinished);
        QSignalSpy opened(&library, &LibraryOperations::noteReady);
        QSignalSpy saved(&library, &LibraryOperations::saved);
        QSignalSpy failed(&library, &LibraryOperations::failed);
        auto &operations = *listener.operations;
        source.open(sync.path(), true);
        QTRY_COMPARE(indexed.count(), 1);
        QVERIFY(indexed.first().first().toBool());
        QCOMPARE(operations.activeSource(), &source);
        QCOMPARE(operations.notebooks()->count(), 1);
        QCOMPARE(operations.notebooks()->get(folderId).toMap().value(u"title"_s).toString(), u"Fixture notebook"_s);
        QCOMPARE(operations.notes()->count(), 1);
        QCOMPARE(operations.notes()->get(noteId).toMap().value(u"parent_id"_s).toString(), folderId);

        auto *index = operations.searchIndex();
        QSignalSpy results(index, &SearchIndex::resultsReady);
        const auto generation = index->search(u"alder"_s, 10, 0);
        QTRY_COMPARE(results.count(), 1);
        QCOMPARE(results.first().at(0).toInt(), generation);
        const auto hits = results.first().at(2).toList();
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.first().toMap().value(u"id"_s).toString(), noteId);

        operations.loadNote(noteId, 17);
        QTRY_COMPARE(opened.count(), 1);
        QCOMPARE(opened.first().first().toInt(), 17);
        const auto note = opened.takeFirst().at(1).toMap();
        QVERIFY(operations.editable(note));
        operations.saveNote(folderId, note, {{u"title"_s, u"Edited fixture"_s}, {u"body"_s, u"New cedar text"_s}});
        QTRY_COMPARE(saved.count(), 1);
        QVERIFY(failed.isEmpty());
        QCOMPARE(operations.notes()->get(noteId).toMap().value(u"title"_s).toString(), u"Edited fixture"_s);

        bool flushed = false;
        index->flush([&flushed]() {
            flushed = true;
        });
        QTRY_VERIFY(flushed);
        results.clear();
        const auto editedGeneration = index->search(u"cedar"_s, 10, 0);
        QTRY_COMPARE(results.count(), 1);
        QCOMPARE(results.first().at(0).toInt(), editedGeneration);
        QCOMPARE(results.first().at(2).toList().size(), 1);

        operations.loadNote(noteId, 18);
        QTRY_COMPARE(opened.count(), 1);
        QCOMPARE(opened.first().at(1).toMap().value(u"body"_s).toString(), u"New cedar text"_s);
        QVERIFY(writeFile(infoPath, R"({"version":3,"e2ee":{"value":true}})"));
        operations.saveNote(folderId, opened.first().at(1).toMap(), {{u"body"_s, u"Refused change"_s}});
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.first().first().toString(), SyncTarget::writeProblem(sync.path()));
        QCOMPARE(saved.count(), 1);

        source.close();
    }
    QVERIFY(!listener.socket.isListening());
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
    QVERIFY(fixture.remove());
}

// A source can answer at once and read the shown rows as they are at that moment. The answer still
// comes after sync returns.
void LibraryTest::syncsTheShownRows()
{
    QTemporaryDir index;
    QVERIFY(index.isValid());
    SyncingSource source;
    LibraryOperations library(source, index.path(), u"fixture"_s);
    QSignalSpy finished(&library, &LibraryOperations::syncFinished);
    const QVariantMap folder{{u"id"_s, u"folder"_s}, {u"title"_s, u"Notebook"_s}};
    const QVariantMap note{{u"id"_s, u"note"_s}, {u"title"_s, u"Note"_s}};
    Q_EMIT source.libraryStarted({folder}, {note});
    QVERIFY(!library.canSync());
    library.sync();
    QTest::qWait(0);
    QCOMPARE(source.syncs, 0);

    Q_EMIT source.libraryListed();
    QVERIFY(library.canSync());
    library.sync();
    QVERIFY(finished.isEmpty());
    QVERIFY(library.syncing());
    QTRY_COMPARE(finished.count(), 1);
    QCOMPARE(finished.first().first().toString(), u"Fixture reason"_s);
    QCOMPARE(source.syncs, 1);
    QCOMPARE(source.rows.folders, library.notebooks()->rows());
    QCOMPARE(source.rows.notes, library.notes()->rows());
    QCOMPARE(source.rows.notes.size(), 2);
}

// One sync shows what another program did to the folder, reads only those bodies, and writes nothing.
void LibraryTest::syncAppliesFolderChanges()
{
    SyncFolderLibrary fixture;
    QVERIFY(fixture.open());
    QVERIFY(fixture.library.canSync());

    auto before = folderSnapshot(fixture.folder.path());
    QCOMPARE(fixture.sync(), QString());
    QVERIFY(fixture.changed.isEmpty());
    QVERIFY(fixture.bodies.isEmpty());
    QVERIFY(fixture.quiet());
    QCOMPARE(folderSnapshot(fixture.folder.path()), before);

    const auto plans = itemIdOf('c');
    const auto drafts = itemIdOf('d');
    const auto museum = itemIdOf('5');
    const auto oldTrash = itemIdOf('6');
    QVERIFY(fixture.writeNotebook(plans, {}, u"Plans"_s));
    QVERIFY(fixture.writeNotebook(archive, {}, u"Old trips"_s));
    QVERIFY(fixture.writeNote(museum, plans, u"Museum"_s, u"tickets"_s));
    QVERIFY(fixture.writeNote(packing, plans, u"Packing list"_s, u"charger"_s));
    QVERIFY(fixture.setProperty(route, u"deleted_time"_s, u"1700000000000"_s));
    QVERIFY(QFile::remove(fixture.path(ferry)));
    // Items that have no row: a resource, and a note that was made and trashed since the last read.
    QVERIFY(fixture.write(itemIdOf('e'), JoplinItemCodec::newResourceContent(itemIdOf('e'), u"photo"_s, u"image/png"_s, u"png"_s, 1, fixture.time, {})));
    QVERIFY(fixture.writeNote(oldTrash, travel, u"Trashed"_s, u"tickets"_s));
    QVERIFY(fixture.setProperty(oldTrash, u"deleted_time"_s, u"1700000000000"_s));
    before = folderSnapshot(fixture.folder.path());

    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(fixture.changedIds(0), QStringList({archive, plans}));
    QCOMPARE(fixture.changedIds(1), QStringList({packing, museum}));
    QCOMPARE(fixture.changedIds(2), QStringList({route, ferry}));
    QCOMPARE(fixture.library.notebooks()->count(), 3);
    QCOMPARE(fixture.library.notes()->count(), 3);
    QCOMPARE(fixture.value(archive, u"title"_s).toString(), u"Old trips"_s);
    QCOMPARE(fixture.value(archive, u"parent_id"_s).toString(), QString());
    QCOMPARE(fixture.value(packing, u"title"_s).toString(), u"Packing list"_s);
    QCOMPARE(fixture.value(packing, u"parent_id"_s).toString(), plans);
    QCOMPARE(fixture.bodyIds(), QStringList({packing, museum}));
    QCOMPARE(fixture.find(u"charger"_s), QStringList({packing}));
    QCOMPARE(fixture.find(u"tickets"_s), QStringList({museum}));
    for (const auto &term : {u"passport"_s, u"coastal"_s, u"harbour"_s})
        QCOMPARE(fixture.find(term), QStringList());
    QCOMPARE(fixture.find(u"balcony"_s), QStringList({hotel}));
    QVERIFY(fixture.quiet());
    QCOMPARE(folderSnapshot(fixture.folder.path()), before);

    // A trashed notebook goes, and a restored note comes back.
    QVERIFY(fixture.writeNotebook(drafts, {}, u"Drafts"_s));
    QVERIFY(fixture.setProperty(plans, u"deleted_time"_s, u"1700000000000"_s));
    QVERIFY(fixture.setProperty(route, u"deleted_time"_s, u"0"_s));
    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(fixture.changedIds(0), QStringList({drafts}));
    QCOMPARE(fixture.changedIds(1), QStringList({route}));
    QCOMPARE(fixture.changedIds(2), QStringList({plans}));
    QCOMPARE(fixture.find(u"coastal"_s), QStringList({route}));

    QCOMPARE(fixture.sync(), QString());
    QVERIFY(fixture.changed.isEmpty());
}

// A scan that read the files before Faristol wrote them must not undo the writes. The next sync
// knows them, so it reports only what happened after them.
void LibraryTest::syncKeepsFaristolWrites()
{
    using Status = LibrarySource::WriteStatus;
    SyncFolderLibrary fixture;
    QVERIFY(fixture.open());
    const auto always = []() {
        return true;
    };
    auto status = Status::BackendUnavailable;
    QVariantMap item;
    const auto done = [&status, &item](const LibrarySource::WriteResult &result) {
        status = result.status;
        item = result.note;
    };

    // Joplin changes every item that Faristol then writes, so the scan has an older version of each.
    QVERIFY(fixture.writeNotebook(archive, travel, u"Archive, outside"_s));
    QVERIFY(fixture.writeNote(packing, travel, u"Packing, outside"_s, u"outside"_s));
    QVERIFY(fixture.writeNote(route, travel, u"Route, outside"_s, u"outside"_s));
    QVERIFY(fixture.writeNote(ferry, archive, u"Ferry, outside"_s, u"outside"_s));
    WorkerHold hold;
    fixture.clear();
    fixture.library.sync();
    QCoreApplication::processEvents();
    QVERIFY(fixture.library.syncing());
    // The scan ends here, but its result waits for the event loop.
    hold.release();
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
    QVERIFY(fixture.synced.isEmpty());

    QSignalSpy saved(&fixture.library, &LibraryOperations::saved);
    fixture.source.readNoteForWrite(packing, always, done);
    QCOMPARE(item.value(u"title"_s).toString(), u"Packing, outside"_s);
    fixture.library.saveNote(travel, item, {{u"title"_s, u"Packing, saved"_s}, {u"body"_s, u"lantern"_s}});
    fixture.library.saveNote(travel, {}, {{u"title"_s, u"Created"_s}, {u"body"_s, u"compass"_s}});
    QCOMPARE(saved.count(), 2);
    const auto created = saved.at(1).first().toMap().value(u"id"_s).toString();
    fixture.source.readNoteForWrite(route, always, done);
    fixture.source.writeNote({{}, route, {}, {{u"parent_id"_s, archive}}, LibrarySource::noteETag(item), true}, always, done);
    QCOMPARE(status, Status::Confirmed);
    fixture.source.readNotebookForWrite(archive, always, done);
    fixture.source.writeNotebook(archive, {{u"title"_s, u"Archive, renamed"_s}}, LibrarySource::noteETag(item), always, done);
    QCOMPARE(status, Status::Confirmed);
    fixture.source.readNoteForWrite(ferry, always, done);
    LibrarySource::TrashStep trash{false, ferry, archive, archive, fixture.time + 1, fixture.time + 1, fixture.time, LibrarySource::noteETag(item), {}, {}};
    trash.after = fixture.source.plannedTrashProof(item, trash);
    fixture.source.writeTrashItem(trash, always, done);
    QCOMPARE(status, Status::Confirmed);

    QCOMPARE(fixture.answer(), QString());
    QVERIFY(fixture.changed.isEmpty());
    QVERIFY(fixture.bodies.isEmpty());
    QCOMPARE(fixture.value(packing, u"title"_s).toString(), u"Packing, saved"_s);
    QCOMPARE(fixture.find(u"lantern"_s), QStringList({packing}));
    QCOMPARE(fixture.find(u"compass"_s), QStringList({created}));

    // Only the library's own trash operation updates the rows of a trash or a restore, and here none
    // ran, as when that operation stops half way. The next sync shows what the folder has.
    QVERIFY(QFile::remove(fixture.path(created)));
    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(fixture.changedIds(0), QStringList());
    QCOMPARE(fixture.changedIds(1), QStringList());
    auto gone = QStringList({ferry, created});
    gone.sort();
    QCOMPARE(fixture.changedIds(2), gone);
    QVERIFY(!fixture.library.notes()->has(created));
    QCOMPARE(fixture.find(u"compass"_s), QStringList());

    fixture.source.readTrashItem(false, ferry, always, done);
    trash.before = LibrarySource::noteETag(item);
    trash.deletedTime = 0;
    ++trash.updatedTime;
    trash.after = fixture.source.plannedTrashProof(item, trash);
    fixture.source.writeTrashItem(trash, always, done);
    QCOMPARE(status, Status::Confirmed);
    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(fixture.changedIds(1), QStringList({ferry}));
    QCOMPARE(fixture.find(u"outside"_s), QStringList({ferry}));
}

// Joplin can be writing a file while Faristol reads it, so the row stays and the next sync reads
// the file again. Such a file does not make the sync fail.
void LibraryTest::syncKeepsUnreadableFiles()
{
    SyncFolderLibrary fixture;
#ifdef Q_OS_UNIX
    // A file that the first read skips, and that later opens with the same size and time.
    const auto permissions = QFile::permissions(fixture.path(hotel));
    QVERIFY(QFile::setPermissions(fixture.path(hotel), {}));
    const bool skipped = ::geteuid() != 0;
#else
    const bool skipped = false;
#endif
    QVERIFY(fixture.open());
    QCOMPARE(fixture.library.notes()->has(hotel), !skipped);

    const auto whole = readFile(fixture.path(packing));
    fixture.time += 5000;
    QVERIFY(fixture.write(packing, whole.left(whole.size() / 2)));
    QVERIFY(fixture.write(archive, "Archive"));
    for (int i = 0; i < 2; ++i) {
        QCOMPARE(fixture.sync(), QString());
        QVERIFY(fixture.changed.isEmpty());
        QVERIFY(fixture.quiet());
        QCOMPARE(fixture.value(packing, u"title"_s).toString(), u"Packing"_s);
        QCOMPARE(fixture.value(archive, u"title"_s).toString(), u"Archive"_s);
        QCOMPARE(fixture.find(u"passport"_s), QStringList({packing}));
    }

#ifdef Q_OS_UNIX
    QVERIFY(QFile::setPermissions(fixture.path(hotel), permissions));
#endif
    QVERIFY(fixture.writeNote(packing, archive, u"Packing list"_s, u"charger"_s));
    QVERIFY(fixture.writeNotebook(archive, {}, u"Old trips"_s));
    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(fixture.changedIds(0), QStringList({archive}));
    QCOMPARE(fixture.changedIds(1), skipped ? QStringList({packing, hotel}) : QStringList({packing}));
    QCOMPARE(fixture.find(u"charger"_s), QStringList({packing}));
    QCOMPARE(fixture.find(u"balcony"_s), QStringList({hotel}));
}

// An unmounted folder can look like an empty one. The sync says why it failed, and no row goes.
void LibraryTest::syncFailsWithoutTheFolder()
{
    SyncFolderLibrary fixture;
    QVERIFY(fixture.open());
    const auto away = fixture.directory.filePath(u"away"_s);
    const auto rows = fixture.library.notes()->rows();

    QVERIFY(QDir().rename(fixture.folder.path(), away));
    const auto missing = SyncTarget::inspect(fixture.folder.path()).problem;
    QVERIFY(!missing.isEmpty());
    QCOMPARE(fixture.sync(), missing);
    QVERIFY(fixture.changed.isEmpty());

    QVERIFY(QDir().mkpath(fixture.folder.path()));
    const auto empty = SyncTarget::inspect(fixture.folder.path()).problem;
    QVERIFY(!empty.isEmpty() && empty != missing);
    QCOMPARE(fixture.sync(), empty);
    QVERIFY(fixture.changed.isEmpty());
    QVERIFY(fixture.quiet());
    QCOMPARE(fixture.library.notes()->rows(), rows);
    QCOMPARE(fixture.library.notebooks()->count(), 2);

    QVERIFY(QDir().rmdir(fixture.folder.path()));
    QVERIFY(QDir().rename(away, fixture.folder.path()));
    QVERIFY(QFile::remove(fixture.path(ferry)));
    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(fixture.changedIds(2), QStringList({ferry}));
}

// The folder goes after the scan listed it. The scan has a note to remove, but it cannot trust it.
void LibraryTest::syncFailsWhenTheFolderGoesDuringTheScan()
{
#ifdef Q_OS_LINUX
    SyncFolderLibrary fixture;
    QVERIFY(fixture.open());
    QVERIFY(QFile::remove(fixture.path(ferry)));
    QVERIFY(fixture.writeNote(packing, travel, u"Packing list"_s, u"charger"_s));

    // A lease holds the scan where it opens this changed file, until the test gives the lease up.
    const auto previousHandler = std::signal(SIGIO, SIG_IGN);
    const int lease = ::open(QFile::encodeName(fixture.path(packing)).constData(), O_RDONLY | O_CLOEXEC);
    const auto cleanup = qScopeGuard([&]() {
        ::close(lease);
        QThreadPool::globalInstance()->waitForDone(5000);
        std::signal(SIGIO, previousHandler);
    });
    QVERIFY(lease >= 0);
    if (::fcntl(lease, F_SETLEASE, F_WRLCK) != 0)
        QSKIP("The file system has no leases.");
    fixture.clear();
    fixture.library.sync();
    QTRY_VERIFY(::fcntl(lease, F_GETLEASE) != F_WRLCK);
    QVERIFY(QDir().rename(fixture.folder.path(), fixture.directory.filePath(u"away"_s)));
    QCOMPARE(::fcntl(lease, F_SETLEASE, F_UNLCK), 0);

    QCOMPARE(fixture.answer(), SyncTarget::inspect(fixture.folder.path()).problem);
    QVERIFY(fixture.changed.isEmpty());
    QVERIFY(fixture.library.notes()->has(ferry));
    QCOMPARE(fixture.value(packing, u"title"_s).toString(), u"Packing"_s);
#else
    QSKIP("Needs Linux file leases.");
#endif
}

// A sync while the first body read runs adds its own bodies, and the notes that still wait get
// theirs.
void LibraryTest::syncKeepsTheFirstBodyRead()
{
    SyncFolderLibrary fixture;
    std::optional<WorkerHold> hold;
    connect(&fixture.library, &LibraryOperations::libraryListed, this, [&hold]() {
        hold.emplace();
    });
    fixture.source.open(fixture.folder.path(), true);
    QTRY_COMPARE(fixture.listed.count(), 1);
    fixture.clear();
    QVERIFY(fixture.writeNote(packing, travel, u"Packing list"_s, u"charger"_s));
    QVERIFY(QFile::remove(fixture.path(ferry)));
    QVERIFY(fixture.write(hotel, "Hotel"));
    fixture.library.sync();
    QCoreApplication::processEvents();
    QVERIFY(fixture.library.syncing());
    hold->release();

    QCOMPARE(fixture.answer(), QString());
    QTRY_COMPARE(fixture.indexed.count(), 1);
    QVERIFY(!fixture.indexed.first().first().toBool());

    // The sync that can read the last body completes the search load.
    QVERIFY(fixture.writeNote(hotel, archive, u"Hotel"_s, u"balcony"_s));
    QCOMPARE(fixture.sync(), QString());
    QTRY_COMPARE(fixture.indexed.count(), 1);
    QVERIFY(fixture.indexed.first().first().toBool());
    QCOMPARE(fixture.find(u"charger"_s), QStringList({packing}));
    QCOMPARE(fixture.find(u"coastal"_s), QStringList({route}));
    QCOMPARE(fixture.find(u"balcony"_s), QStringList({hotel}));
    for (const auto &term : {u"passport"_s, u"harbour"_s})
        QCOMPARE(fixture.find(term), QStringList());
    QCOMPARE(fixture.library.notes()->count(), 3);
}

// Joplin turns end-to-end encryption on, then encrypts the items one by one.
void LibraryTest::syncFollowsEncryption()
{
    SyncFolderLibrary fixture;
    QVERIFY(fixture.open());
    QSignalSpy encryption(&fixture.source, &SyncFolderSource::encryptionChanged);

    QVERIFY(fixture.setEncryption(true));
    QVERIFY(fixture.setProperty(packing, u"encryption_applied"_s, u"1"_s));
    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(encryption.count(), 1);
    QCOMPARE(encryption.first().first().toBool(), true);
    QVERIFY(!fixture.source.capabilities().saveNotes);
    QVERIFY(fixture.library.canSync());
    QCOMPARE(fixture.changedIds(1), QStringList({packing, route, ferry, hotel}));
    QCOMPARE(fixture.value(route, u"read_only_reason"_s).toString(), u"library"_s);
    QCOMPARE(fixture.value(packing, u"read_only_reason"_s).toString(), u"encrypted"_s);
    // The encrypted note leaves the index, and no unchanged body is read.
    QCOMPARE(fixture.bodyIds(), QStringList({packing}));
    QCOMPARE(fixture.find(u"passport"_s), QStringList());
    QCOMPARE(fixture.find(u"coastal"_s), QStringList({route}));

    QVERIFY(fixture.setEncryption(false));
    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(encryption.count(), 2);
    QVERIFY(fixture.source.capabilities().saveNotes);
    QCOMPARE(fixture.value(route, u"editable"_s).toBool(), true);
    QCOMPARE(fixture.value(packing, u"editable"_s).toBool(), false);
    QVERIFY(fixture.bodies.isEmpty());
}

// A sync of a folder that closed has no effect on the folder that opened after it.
void LibraryTest::anotherFolderDropsASync()
{
    SyncFolderLibrary fixture;
    SyncFolderLibrary other;
    QVERIFY(fixture.open());
    QVERIFY(fixture.writeNote(packing, travel, u"Packing list"_s, u"charger"_s));
    WorkerHold hold;
    fixture.library.sync();
    QCoreApplication::processEvents();
    QVERIFY(fixture.library.syncing());
    // As Library::openSyncFolder does.
    fixture.library.close();
    fixture.source.open(other.folder.path(), true);
    hold.release();
    QTRY_COMPARE(fixture.indexed.count(), 1);
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
    QCoreApplication::processEvents();
    QVERIFY(fixture.synced.isEmpty());
    QVERIFY(!fixture.library.syncing());
    QCOMPARE(fixture.value(packing, u"title"_s).toString(), u"Packing"_s);
    QCOMPARE(fixture.sync(), QString());
    QVERIFY(fixture.changed.isEmpty());
}

void LibraryTest::initializeEmptyFolder()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());

    QCOMPARE(SyncTarget::initialize(fixture.path()), QString());

    const auto status = SyncTarget::inspect(fixture.path());
    QCOMPARE(status.problem, QString());
    QVERIFY(!status.encrypted);
    QJsonParseError error;
    const auto info = QJsonDocument::fromJson(readFile(QDir(fixture.path()).filePath(u"info.json"_s)), &error).object();
    QCOMPARE(error.error, QJsonParseError::NoError);
    QCOMPARE(info.keys(), QStringList({u"activeMasterKeyId"_s, u"appMinVersion"_s, u"e2ee"_s, u"masterKeys"_s, u"ppk"_s, u"version"_s}));
    QCOMPARE(info[u"version"_s].toInt(), SyncTarget::supportedVersion);
    QCOMPARE(info[u"appMinVersion"_s].toString(), u"3.7.0"_s);
    QCOMPARE(info[u"e2ee"_s].toObject()[u"value"_s].toBool(true), false);
    // Only info.json and Joplin's temp/ folder, which holds no leftover temporary file.
    QCOMPARE(QDir(fixture.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot), QStringList({u"info.json"_s, u"temp"_s}));
    QVERIFY(QDir(QDir(fixture.path()).filePath(u"temp"_s)).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot));
}

void LibraryTest::initializeRefusesFolderWithEntries_data()
{
    QTest::addColumn<QString>("name");
    QTest::newRow("visible file") << u"notes.txt"_s;
    QTest::newRow("hidden file") << u".directory"_s;
}

void LibraryTest::initializeRefusesFolderWithEntries()
{
    QFETCH(QString, name);
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    QVERIFY(writeFile(QDir(fixture.path()).filePath(name), "[Desktop Entry]\nprivate text"));
    const auto before = folderSnapshot(fixture.path());

    const auto problem = SyncTarget::initialize(fixture.path());

    QVERIFY(problem.contains(QDir::toNativeSeparators(fixture.path())));
    QVERIFY(!problem.contains(u"private text"_s));
    QCOMPARE(folderSnapshot(fixture.path()), before);
}

void LibraryTest::initializeRefusesReadOnlyFolder()
{
#ifdef Q_OS_UNIX
    if (::geteuid() == 0)
        QSKIP("Permissions do not stop root.");
#endif
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const auto permissions = QFile::permissions(fixture.path());
    QVERIFY(QFile::setPermissions(fixture.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));

    const auto problem = SyncTarget::initialize(fixture.path());

    QVERIFY(QFile::setPermissions(fixture.path(), permissions));
    QVERIFY(problem.contains(QDir::toNativeSeparators(fixture.path())));
    QVERIFY(!QFileInfo::exists(QDir(fixture.path()).filePath(u"info.json"_s)));
}

void LibraryTest::initializeRefusesUnlistableFolder()
{
#ifdef Q_OS_UNIX
    if (::geteuid() == 0)
        QSKIP("Permissions do not stop root.");
#endif
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    QVERIFY(writeFile(QDir(fixture.path()).filePath(u"notes.txt"_s), "text"));
    const auto before = folderSnapshot(fixture.path());
    const auto permissions = QFile::permissions(fixture.path());
    // Writable and searchable, but its entries cannot be listed, so it would look empty.
    QVERIFY(QFile::setPermissions(fixture.path(), QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    const auto problem = SyncTarget::initialize(fixture.path());

    QVERIFY(QFile::setPermissions(fixture.path(), permissions));
    QVERIFY(problem.contains(QDir::toNativeSeparators(fixture.path())));
    QCOMPARE(folderSnapshot(fixture.path()), before);
}

void LibraryTest::initializeFailureLeavesFolderEmpty()
{
#ifdef Q_OS_UNIX
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    // A zero file size limit makes every write fail with EFBIG instead of raising SIGXFSZ.
    rlimit limit{};
    QCOMPARE(::getrlimit(RLIMIT_FSIZE, &limit), 0);
    const auto previousHandler = std::signal(SIGXFSZ, SIG_IGN);
    rlimit zero = limit;
    zero.rlim_cur = 0;
    QCOMPARE(::setrlimit(RLIMIT_FSIZE, &zero), 0);

    const auto problem = SyncTarget::initialize(fixture.path());

    QCOMPARE(::setrlimit(RLIMIT_FSIZE, &limit), 0);
    std::signal(SIGXFSZ, previousHandler);
    QVERIFY(problem.contains(QDir::toNativeSeparators(fixture.path())));
    QVERIFY(QDir(fixture.path()).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot));
    // The user can try again in the same folder.
    QCOMPARE(SyncTarget::initialize(fixture.path()), QString());
#else
    QSKIP("Needs a POSIX file size limit.");
#endif
}

void LibraryTest::initializeRefusesInvalidPaths()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto file = root.filePath(u"file.txt"_s);
    QVERIFY(writeFile(file, "text"));

    QVERIFY(!SyncTarget::initialize(QString()).isEmpty());
    QVERIFY(SyncTarget::initialize(u"relative/library"_s).contains(QDir::toNativeSeparators(u"relative/library"_s)));
    QVERIFY(!SyncTarget::initialize(root.filePath(u"missing"_s)).isEmpty());
    QVERIFY(!QFileInfo::exists(root.filePath(u"missing"_s)));
    QVERIFY(!SyncTarget::initialize(file).isEmpty());
    QCOMPARE(readFile(file), "text");
    QCOMPARE(root.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot), QStringList({u"file.txt"_s}));
}

void LibraryTest::initializeRefusesInitializedFolder()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    QCOMPARE(SyncTarget::initialize(fixture.path()), QString());
    const auto before = folderSnapshot(fixture.path());

    QVERIFY(!SyncTarget::initialize(fixture.path()).isEmpty());

    QCOMPARE(folderSnapshot(fixture.path()), before);
}

QTEST_GUILESS_MAIN(LibraryTest)
#include "librarytest.moc"
