#include "FaristolServer.h"
#include "JoplinItemCodec.h"
#include "LibraryOperations.h"
#include "SyncFolderSource.h"
#include "SyncTarget.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#ifdef Q_OS_UNIX
#include <csignal>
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
    QSignalSpy listed{&source, &LibrarySource::libraryListed};
    QSignalSpy failed{&source, &LibrarySource::failed};
    qint64 time = 1700000000000;

    SyncFolderLibrary()
    {
        QDir().mkpath(folder.path());
        writeFile(folder.filePath(u"info.json"_s), R"({"version":3,"e2ee":{"value":false}})");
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

    void clear()
    {
        for (auto *spy : {&indexed, &synced, &changed, &bodies, &listed, &failed})
            spy->clear();
    }

    // Opens the folder and waits for the index.
    bool open()
    {
        source.open(folder.path(), true);
        const bool ready = indexed.wait();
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
        return synced.isEmpty() && !synced.wait() ? u"no answer"_s : synced.first().first().toString();
    }

    // A sync neither lists the library again nor reports its failure through failed.
    bool quiet() const
    {
        return listed.isEmpty() && failed.isEmpty();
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
    void syncAppliesFolderChanges();
    void syncKeepsFaristolWrites();
    void syncKeepsUnreadableFiles();
    void syncFailsWithoutTheFolder();
    void syncKeepsTheFirstBodyRead();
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
        rows.append(QVariantMap{{u"id"_s, QString::number(i)}, {u"parent_id"_s, u"a"_s}});
    model.reset(rows);
    QList<std::pair<int, int>> steps;
    connect(&model, &QAbstractItemModel::rowsRemoved, this, [&](const QModelIndex &, int first, int last) {
        steps.append({first, last});
        QCOMPARE(model.at(model.rowOf(u"7"_s)).value(u"id"_s).toString(), u"7"_s);
    });
    model.remove({u"1"_s, u"5"_s, u"2"_s, u"5"_s, u"missing"_s});
    QCOMPARE(steps, (QList<std::pair<int, int>>{{5, 5}, {1, 2}}));
    QCOMPARE(model.rowOf(u"3"_s), 1);
    QVERIFY(!model.has(u"5"_s));
    QCOMPARE(model.childCount(u"a"_s), 5);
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

// One sync shows what another program did to the folder, reads only those bodies, and writes nothing.
void LibraryTest::syncAppliesFolderChanges()
{
    SyncFolderLibrary fixture;
    QVERIFY(fixture.open());
    const auto plans = itemIdOf('c');
    const auto museum = itemIdOf('5');
    const auto oldTrash = itemIdOf('6');
    QVERIFY(fixture.writeNotebook(plans, {}, u"Plans"_s));
    QVERIFY(fixture.writeNotebook(archive, {}, u"Old trips"_s));
    QVERIFY(fixture.writeNote(museum, plans, u"Museum"_s, u"tickets"_s));
    QVERIFY(fixture.writeNote(packing, plans, u"Packing list"_s, u"charger"_s));
    QVERIFY(fixture.setProperty(route, u"deleted_time"_s, u"1700000000000"_s));
    QVERIFY(QFile::remove(fixture.path(ferry)));
    QVERIFY(fixture.setProperty(hotel, u"encryption_applied"_s, u"1"_s));
    // A note that was made and trashed since the last read has no row.
    QVERIFY(fixture.writeNote(oldTrash, travel, u"Trashed"_s, u"tickets"_s));
    QVERIFY(fixture.setProperty(oldTrash, u"deleted_time"_s, u"1700000000000"_s));
    const auto before = folderSnapshot(fixture.folder.path());

    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(fixture.changedIds(0), QStringList({archive, plans}));
    QCOMPARE(fixture.changedIds(1), QStringList({packing, hotel, museum}));
    QCOMPARE(fixture.changedIds(2), QStringList({route, ferry}));
    QCOMPARE(fixture.value(archive, u"title"_s).toString(), u"Old trips"_s);
    QCOMPARE(fixture.value(archive, u"parent_id"_s).toString(), QString());
    QCOMPARE(fixture.value(packing, u"title"_s).toString(), u"Packing list"_s);
    QCOMPARE(fixture.value(packing, u"parent_id"_s).toString(), plans);
    QCOMPARE(fixture.bodyIds(), QStringList({packing, hotel, museum}));
    QCOMPARE(fixture.find(u"tickets"_s), QStringList({museum}));
    for (const auto &term : {u"passport"_s, u"coastal"_s, u"harbour"_s, u"balcony"_s})
        QCOMPARE(fixture.find(term), QStringList());
    QVERIFY(fixture.quiet());
    QCOMPARE(folderSnapshot(fixture.folder.path()), before);

    // A trashed notebook goes, and a restored note comes back.
    QVERIFY(fixture.setProperty(plans, u"deleted_time"_s, u"1700000000000"_s));
    QVERIFY(fixture.setProperty(route, u"deleted_time"_s, u"0"_s));
    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(fixture.changedIds(1), QStringList({route}));
    QCOMPARE(fixture.changedIds(2), QStringList({plans}));

    QCOMPARE(fixture.sync(), QString());
    QVERIFY(fixture.changed.isEmpty());
}

// A scan that read the files before Faristol wrote them must not undo the writes.
void LibraryTest::syncKeepsFaristolWrites()
{
    SyncFolderLibrary fixture;
    QVERIFY(fixture.open());
    QVERIFY(fixture.writeNote(packing, travel, u"Packing, outside"_s, u"outside"_s));
    WorkerHold hold;
    fixture.clear();
    fixture.library.sync();
    QCoreApplication::processEvents();
    // The scan ends here, but its result waits for the event loop.
    hold.release();
    QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
    QVariantMap item;
    fixture.source.readNoteForWrite(
        packing,
        []() {
            return true;
        },
        [&item](const LibrarySource::WriteResult &result) {
            item = result.note;
        });
    QSignalSpy saved(&fixture.library, &LibraryOperations::saved);
    fixture.library.saveNote(travel, item, {{u"title"_s, u"Packing, saved"_s}, {u"body"_s, u"lantern"_s}});
    fixture.library.saveNote(travel, {}, {{u"title"_s, u"Created"_s}, {u"body"_s, u"compass"_s}});
    QCOMPARE(saved.count(), 2);
    const auto created = saved.at(1).first().toMap().value(u"id"_s).toString();
    QCOMPARE(fixture.answer(), QString());
    QVERIFY(fixture.changed.isEmpty() && fixture.bodies.isEmpty());
    QCOMPARE(fixture.value(packing, u"title"_s).toString(), u"Packing, saved"_s);
    QCOMPARE(fixture.find(u"lantern"_s), QStringList({packing}));

    // The next sync knows Faristol's own files, so it sees that one of them went.
    QVERIFY(QFile::remove(fixture.path(created)));
    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(fixture.changedIds(2), QStringList({created}));
}

// Joplin can be writing a file while Faristol reads it, so the row stays and the next sync reads
// the file again. Such a file does not make the sync fail.
void LibraryTest::syncKeepsUnreadableFiles()
{
    SyncFolderLibrary fixture;
    // A file that the first read skips.
    QVERIFY(fixture.write(hotel, "Hotel"));
    QVERIFY(fixture.open());
    QVERIFY(!fixture.library.notes()->has(hotel));

    QVERIFY(fixture.write(packing, "Packing"));
    QVERIFY(fixture.write(archive, "Archive"));
    QCOMPARE(fixture.sync(), QString());
    QVERIFY(fixture.changed.isEmpty());
    QVERIFY(fixture.quiet());
    QCOMPARE(fixture.find(u"passport"_s), QStringList({packing}));

    QVERIFY(fixture.writeNote(hotel, travel, u"Hotel"_s, u"balcony"_s));
    QVERIFY(fixture.writeNote(packing, archive, u"Packing list"_s, u"charger"_s));
    QVERIFY(fixture.writeNotebook(archive, {}, u"Old trips"_s));
    QCOMPARE(fixture.sync(), QString());
    QCOMPARE(fixture.changedIds(0), QStringList({archive}));
    QCOMPARE(fixture.changedIds(1), QStringList({packing, hotel}));
    QCOMPARE(fixture.find(u"charger"_s), QStringList({packing}));
}

// An unmounted folder can look like an empty one. The sync says why it failed, and no row goes.
void LibraryTest::syncFailsWithoutTheFolder()
{
    SyncFolderLibrary fixture;
    QVERIFY(fixture.open());
    const auto rows = fixture.library.notes()->rows();
    QVERIFY(QDir().rename(fixture.folder.path(), fixture.directory.filePath(u"away"_s)));
    for (const bool empty : {false, true}) {
        if (empty)
            QVERIFY(QDir().mkpath(fixture.folder.path()));
        const auto problem = SyncTarget::inspect(fixture.folder.path()).problem;
        QVERIFY(!problem.isEmpty());
        QCOMPARE(fixture.sync(), problem);
        QVERIFY(fixture.changed.isEmpty() && fixture.quiet());
        QCOMPARE(fixture.library.notes()->rows(), rows);
    }
}

// A sync while the first body read runs adds its own bodies, and the notes that still wait get theirs.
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
    fixture.library.sync();
    QCoreApplication::processEvents();
    hold->release();
    QCOMPARE(fixture.answer(), QString());
    QTRY_COMPARE(fixture.indexed.count(), 1);
    QCOMPARE(fixture.find(u"charger"_s), QStringList({packing}));
    QCOMPARE(fixture.find(u"coastal"_s), QStringList({route}));
    QCOMPARE(fixture.find(u"passport"_s), QStringList());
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
