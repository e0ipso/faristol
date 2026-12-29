#include "FaristolServer.h"
#include "JoplinItemCodec.h"
#include "LibraryOperations.h"
#include "SyncFolderSource.h"
#include "SyncTarget.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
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
}

class LibraryTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void browseSearchAndEdit();
    void syncsTheShownRows();
    void initializeEmptyFolder();
    void initializeRefusesFolderWithEntries_data();
    void initializeRefusesFolderWithEntries();
    void initializeRefusesReadOnlyFolder();
    void initializeRefusesUnlistableFolder();
    void initializeFailureLeavesFolderEmpty();
    void initializeRefusesInvalidPaths();
    void initializeRefusesInitializedFolder();
};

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
