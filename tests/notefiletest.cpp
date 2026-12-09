#include "Library.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

namespace
{
const auto folderId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
const auto noteId = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
const auto missingId = u"cccccccccccccccccccccccccccccccc"_s;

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
}

// The local file of a note (Show in File Manager) and the Markdown export of a note body.
class NoteFileTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void syncFolderNoteFile();
    void scratchpadNoteFile();
    void exportWritesBody();
    void exportRefusesBadDestinations();
    void markdownFileName_data();
    void markdownFileName();
};

void NoteFileTest::syncFolderNoteFile()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QDir dir(root.path());
    QVERIFY(dir.mkdir(u"sync"_s));
    const QDir sync(dir.filePath(u"sync"_s));
    QVERIFY(writeFile(sync.filePath(u"info.json"_s), R"({"version":3})"));
    QVERIFY(writeFile(sync.filePath(folderId + u".md"_s), "Fixture notebook\n\nid: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nparent_id: \ntype_: 2"));
    const auto notePath = sync.filePath(noteId + u".md"_s);
    QVERIFY(writeFile(notePath, SyncFolderSource::newNoteContent(noteId, folderId, u"Fixture note"_s, u"Body"_s, 1700000000000)));

    SyncFolderSource source;
    QVERIFY(source.noteFilePath(noteId).isEmpty());
    source.open(sync.path(), true);
    QCOMPARE(source.noteFilePath(noteId), notePath);
    QVERIFY(source.noteFilePath(missingId).isEmpty());
    QVERIFY(source.noteFilePath(u"../bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s).isEmpty());
    QVERIFY(source.noteFilePath(QString()).isEmpty());

    // A source with no files, and Library asking the active source.
    FixtureSource fixture;
    QVERIFY(fixture.noteFilePath(noteId).isEmpty());

    Library library(nullptr, nullptr, dir.filePath(u"index"_s));
    QVERIFY(!library.noteHasFile(noteId));
    QSignalSpy finished(&library, &LibraryOperations::searchLoadFinished);
    QCOMPARE(library.openSyncFolder(sync.path()), QString());
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY(library.noteHasFile(noteId));
    QVERIFY(!library.noteHasFile(missingId));
    QVERIFY(QFile::remove(notePath));
    QVERIFY(!library.noteHasFile(noteId));
}

void NoteFileTest::scratchpadNoteFile()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto directory = QDir(root.path()).filePath(u"scratchpad"_s);
    ScratchpadSource source(directory);
    QCOMPARE(source.open(), QString());
    QSignalSpy saved(&source, &LibrarySource::saved);
    source.saveNote(u"scratchpad"_s, {}, {{u"title"_s, u"Draft"_s}, {u"body"_s, u"Text"_s}});
    QCOMPARE(saved.count(), 1);
    const auto note = saved.first().first().toMap();
    const auto id = note.value(u"id"_s).toString();

    const QFileInfo file(source.noteFilePath(id));
    QVERIFY(file.exists());
    QCOMPARE(file.absolutePath(), QFileInfo(directory).absoluteFilePath());
    QVERIFY(file.fileName().contains(id));
    QVERIFY(source.noteFilePath(missingId).isEmpty());
    QVERIFY(source.noteFilePath(u"../"_s + id).isEmpty());

    QCOMPARE(source.deleteNote(note), QString());
    QVERIFY(source.noteFilePath(id).isEmpty());

    // QML asks the Scratchpad library about its own notes.
    Library library(nullptr, nullptr, root.path());
    auto *scratchpad = library.scratchpad();
    QCOMPARE(scratchpad->openScratchpad(), QString());
    QSignalSpy scratchSaved(scratchpad, &Library::saved);
    scratchpad->saveNote(u"scratchpad"_s, {}, {{u"title"_s, u"Draft"_s}, {u"body"_s, u"Text"_s}});
    QCOMPARE(scratchSaved.count(), 1);
    const auto scratchId = scratchSaved.first().first().toMap().value(u"id"_s).toString();
    QVERIFY(scratchpad->noteHasFile(scratchId));
    QVERIFY(!library.noteHasFile(scratchId));
}

void NoteFileTest::exportWritesBody()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    Library library(nullptr, nullptr, root.path());
    const auto destination = QDir(root.path()).filePath(u"note.md"_s);
    const auto body = u"# Títol\r\n\nLine with ünïcode and 🎵\n"_s;
    QVERIFY(writeFile(destination, "Old and much longer content that the export replaces completely."));

    QCOMPARE(library.exportNoteMarkdown(body, QUrl::fromLocalFile(destination)), QString());
    QCOMPARE(readFile(destination), body.toUtf8());
}

void NoteFileTest::exportRefusesBadDestinations()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    Library library(nullptr, nullptr, root.path());

    QVERIFY(!library.exportNoteMarkdown(u"Body"_s, QUrl(u"https://example.com/note.md"_s)).isEmpty());
    QVERIFY(!library.exportNoteMarkdown(u"Body"_s, QUrl()).isEmpty());

    const auto missing = QDir(root.path()).filePath(u"missing/note.md"_s);
    const auto error = library.exportNoteMarkdown(u"Body"_s, QUrl::fromLocalFile(missing));
    QVERIFY(!error.isEmpty());
    QVERIFY2(error.contains(missing), qPrintable(error));
    QVERIFY(!QFileInfo::exists(missing));
}

void NoteFileTest::markdownFileName_data()
{
    QTest::addColumn<QString>("title");
    QTest::addColumn<QString>("expected");
    QTest::newRow("plain") << u"Shopping list"_s << u"Shopping list.md"_s;
    QTest::newRow("invalid characters") << u"a/b\\c:d*e?f\"g<h>i|j"_s << u"a_b_c_d_e_f_g_h_i_j.md"_s;
    QTest::newRow("control characters") << u"Tab\there\nnext"_s << u"Tab_here_next.md"_s;
    QTest::newRow("trims spaces and dots") << u"  .Notes. . "_s << u"Notes.md"_s;
    QTest::newRow("unicode") << u"Cançó 🎵"_s << u"Cançó 🎵.md"_s;
    QTest::newRow("empty") << QString() << u"Note.md"_s;
    QTest::newRow("only dots and spaces") << u" . .. "_s << u"Note.md"_s;
}

void NoteFileTest::markdownFileName()
{
    QFETCH(QString, title);
    QFETCH(QString, expected);
    QCOMPARE(Library::markdownFileName(title), expected);
}

QTEST_GUILESS_MAIN(NoteFileTest)
#include "notefiletest.moc"
