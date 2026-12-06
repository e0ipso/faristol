#include "FaristolServer.h"
#include "LibraryOperations.h"
#include "SyncFolderSource.h"
#include "SyncTarget.h"
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>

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
}

class LibraryTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void browseSearchAndEdit();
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
    const auto original = SyncFolderSource::newNoteContent(noteId, folderId, u"Fixture note"_s, u"Searchable alder text"_s, 1700000000000);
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

QTEST_GUILESS_MAIN(LibraryTest)
#include "librarytest.moc"
