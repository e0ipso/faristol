#include "Library.h"
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
const auto title = u"Scratchpad restart"_s;
const auto body = u"Draft saved in the first process."_s;

int probeScratchpad(const QString &noteId)
{
    Library library(nullptr);
    auto *scratchpad = library.scratchpad();
    if (const auto error = scratchpad->openScratchpad(); !error.isEmpty()) {
        qCritical().noquote() << error;
        return 1;
    }
    QObject::connect(scratchpad, &Library::failed, scratchpad, [](const QString &error) {
        qCritical().noquote() << error;
    });
    if (noteId.isEmpty()) {
        QSignalSpy saved(scratchpad, &Library::saved);
        scratchpad->saveNote(u"scratchpad"_s, {}, {{u"title"_s, title}, {u"body"_s, body}});
        if (saved.isEmpty())
            return 1;
        QTextStream(stdout) << saved.first().first().toMap().value(u"id"_s).toString();
        return 0;
    }

    QSignalSpy opened(scratchpad, &Library::noteReady);
    scratchpad->loadNote(noteId, 1);
    const auto note = opened.isEmpty() ? QVariantMap() : opened.first().at(1).toMap();
    if (note.value(u"id"_s) != noteId || note.value(u"title"_s) != title || note.value(u"body"_s) != body) {
        qCritical() << "Could not reopen the saved Scratchpad note" << noteId;
        return 1;
    }
    return 0;
}
}

class ScratchpadStorageTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void survivesRestart_data();
    void survivesRestart();
};

void ScratchpadStorageTest::survivesRestart_data()
{
    QTest::addColumn<bool>("flatpak");
    QTest::newRow("native") << false;
    QTest::newRow("flatpak") << true;
}

void ScratchpadStorageTest::survivesRestart()
{
    QFETCH(bool, flatpak);
#ifndef Q_OS_LINUX
    // The data folder of a Flatpak follows XDG_DATA_HOME, which only Linux uses.
    if (flatpak)
        QSKIP("Flatpak exists only on Linux.");
#endif
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    QVERIFY(root.mkdir(u"tmp"_s));
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(u"TMPDIR"_s, root.filePath(u"tmp"_s));
    environment.insert(u"XDG_DATA_HOME"_s, root.filePath(u"data"_s));
    environment.insert(u"XDG_CACHE_HOME"_s, root.filePath(u"cache"_s));
    environment.remove(u"FLATPAK_ID"_s);
    if (flatpak)
        environment.insert(u"FLATPAK_ID"_s, u"com.canpicasoft.faristol"_s);

    QProcess process;
    process.setProgram(QCoreApplication::applicationFilePath());
    process.setProcessEnvironment(environment);
    process.setArguments({u"--probe-scratchpad"_s});
    process.start();
    QVERIFY2(process.waitForFinished(10000), qPrintable(process.errorString()));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QVERIFY2(process.exitCode() == 0, process.readAllStandardError().constData());
    const auto noteId = QString::fromUtf8(process.readAllStandardOutput());
    QVERIFY(LibrarySource::validResourceId(noteId));

    const auto path = flatpak ? root.filePath(u"data/"_s + QCoreApplication::applicationName() + u"/scratchpad"_s)
                              : root.filePath(u"tmp/faristol-scratchpad-"_s + QString::number(geteuid()));
    const auto notePath = QDir(path).filePath(u"note-"_s + noteId + u".json"_s);
    QVERIFY2(QFileInfo::exists(notePath), qPrintable(notePath));

    if (flatpak) {
        // Simulate the sandbox's temporary directory being discarded after the first process exits.
        QVERIFY(QDir(root.filePath(u"tmp"_s)).removeRecursively());
        QVERIFY(root.mkdir(u"tmp"_s));
    }

    process.setArguments({u"--probe-scratchpad"_s, noteId});
    process.start();
    QVERIFY2(process.waitForFinished(10000), qPrintable(process.errorString()));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QVERIFY2(process.exitCode() == 0, process.readAllStandardError().constData());
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto arguments = app.arguments();
    if (arguments.value(1) == u"--probe-scratchpad"_s)
        return probeScratchpad(arguments.value(2));
    ScratchpadStorageTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "scratchpadstoragetest.moc"
