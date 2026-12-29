#include "Api.h"
#include "FaristolClientCredentials.h"
#include "Library.h"
#include "LibraryModel.h"
#include "SearchIndex.h"
#include "clipperfixture.h"
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

using namespace Qt::StringLiterals;

namespace
{
using FaristolTest::ClipperFixture;

const auto &rootId = ClipperFixture::folderId;
const auto foldersKey = u"folders"_s;
const auto notesKey = u"notes"_s;
const auto titleKey = u"title"_s;
const auto parentKey = u"parent_id"_s;
constexpr int signalTimeout = 15000;
constexpr qint64 trashedAt = 1700000030000;

QString itemId(char digit)
{
    return QString(32, QLatin1Char(digit));
}

QStringList sortedIds(const QVariant &rows)
{
    QStringList ids;
    for (const auto &row : rows.toList())
        ids.append(row.toMap().value(u"id"_s).toString());
    ids.sort();
    return ids;
}

// A library connected to a Web Clipper fixture with small list pages, and what its syncs report.
struct Service {
    QTemporaryDir directory;
    FaristolClientCredentials credentials{directory.filePath(u"clients.json"_s)};
    std::unique_ptr<ClipperFixture> clipper = std::make_unique<ClipperFixture>();
    Api api;
    Library library{&api, nullptr, directory.filePath(u"index"_s)};
    QSignalSpy changed{&api, &LibrarySource::libraryChanged};
    QSignalSpy finished{&library, &LibraryOperations::syncFinished};
    QSignalSpy failed{&library, &LibraryOperations::failed};
    QSignalSpy searchChanged{library.searchIndex(), &SearchIndex::changed};

    bool start()
    {
        if (!directory.isValid() || !clipper->start(credentials))
            return false;
        clipper->pageSize = 2;
        return true;
    }

    void addNotebook(char digit, const QString &title, const QString &parent = {})
    {
        clipper->seedItem(foldersKey, itemId(digit), {{parentKey, parent}, {titleKey, title}});
    }

    void addNote(char digit, const QString &title, const QString &parent = rootId)
    {
        clipper->seedItem(notesKey, itemId(digit), {{parentKey, parent}, {titleKey, title}, {u"body"_s, u"The note body."_s}});
    }

    bool open()
    {
        library.connectService(u"loopback-clipper-fixture"_s, clipper->port());
        if (!QTest::qWaitFor(
                [this]() {
                    return library.canSync();
                },
                signalTimeout))
            return false;
        forget();
        return true;
    }

    void forget()
    {
        changed.clear();
        finished.clear();
        searchChanged.clear();
    }

    // Runs one sync to its end and returns its reason.
    QString sync()
    {
        forget();
        library.sync();
        return waitForSync();
    }

    QString waitForSync()
    {
        if (!QTest::qWaitFor(
                [this]() {
                    return !finished.isEmpty();
                },
                signalTimeout))
            return u"The sync did not finish"_s;
        return finished.first().first().toString();
    }

    // Starts a sync and waits until the service holds the reply to the first page of notes.
    bool holdNoteList()
    {
        forget();
        clipper->heldPaths = {u"/notes"_s};
        library.sync();
        const bool held = QTest::qWaitFor(
            [this]() {
                return clipper->heldCount() == 1;
            },
            signalTimeout);
        clipper->heldPaths.clear();
        return held;
    }

    QVariantMap note(char digit)
    {
        return library.notes()->get(itemId(digit)).toMap();
    }

    QVariantMap notebook(char digit)
    {
        return library.notebooks()->get(itemId(digit)).toMap();
    }

    QVariantMap read(char digit)
    {
        QSignalSpy ready(&library, &LibraryOperations::noteReady);
        library.loadNote(itemId(digit), 1);
        return ready.wait(signalTimeout) ? ready.first().at(1).toMap() : QVariantMap();
    }
};

// The outside changes that one sync must show, or a failed one must not.
void changeOutside(ClipperFixture &clipper)
{
    clipper.editItem(notesKey, itemId('1'), {{titleKey, u"Renamed note"_s}});
    clipper.seedItem(notesKey, itemId('8'), {{parentKey, rootId}, {titleKey, u"New note"_s}});
    clipper.notes.remove(itemId('5'));
    clipper.notes.remove(itemId('9'));
}
}

// Sync of a Joplin service library against a Web Clipper fixture.
class ServiceSyncTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void showsOutsideChanges();
    void failureChangesNoRow_data();
    void failureChangesNoRow();
    void stoppedServiceChangesNoRow();
    void writesDuringASyncWin();
    void waitingRepliesFinish();
    void droppedSyncAnswersNothing();
};

// One sync shows every kind of outside change in one step, and reads by ID only the items that the
// lists lack. The next sync finds nothing to change.
void ServiceSyncTest::showsOutsideChanges()
{
    Service service;
    QVERIFY(service.start());
    service.addNotebook('b', u"Renamed later"_s);
    service.addNotebook('c', u"Moved later"_s);
    service.addNotebook('d', u"Deleted later"_s);
    service.addNotebook('e', u"Trashed later"_s);
    for (const char digit : {'1', '2', '3', '4', '5', '6', '7'})
        service.addNote(digit, u"Note "_s + QLatin1Char(digit));
    QVERIFY(service.open());
    // The rows can have more fields than the lists, as after a save.
    const auto opened = service.read('6');
    QVERIFY(!opened.isEmpty());
    QSignalSpy saved(&service.library, &LibraryOperations::saved);
    service.library.saveNote(rootId, opened, {{titleKey, u"Saved"_s}, {u"body"_s, u"Saved body"_s}});
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, signalTimeout);
    QVERIFY(service.note('6').contains(u"body"_s));

    auto &clipper = *service.clipper;
    changeOutside(clipper);
    clipper.editItem(foldersKey, itemId('b'), {{titleKey, u"Renamed notebook"_s}});
    clipper.editItem(foldersKey, itemId('c'), {{parentKey, rootId}});
    clipper.folders.remove(itemId('d'));
    clipper.editItem(foldersKey, itemId('e'), {{u"deleted_time"_s, trashedAt}});
    clipper.seedItem(foldersKey, itemId('f'), {{parentKey, rootId}, {titleKey, u"New notebook"_s}});
    clipper.editItem(notesKey, itemId('2'), {{parentKey, itemId('b')}});
    clipper.editItem(notesKey, itemId('3'), {{u"body"_s, u"New body"_s}});
    clipper.editItem(notesKey, itemId('4'), {{u"deleted_time"_s, trashedAt}});
    // A note that changes page while the list loads can be missing from every page.
    clipper.editItem(notesKey, itemId('7'), {{titleKey, u"Changed page"_s}});
    clipper.unlisted = {itemId('7')};
    QStringList reads;
    clipper.onGet = [&reads](const QUrl &url) {
        if (url.path().count(u'/') == 2)
            reads.append(url.path().right(1));
        return 0;
    };

    QSignalSpy ready(&service.library, &LibraryOperations::libraryReady);
    QCOMPARE(service.sync(), QString());
    QCOMPARE(service.changed.count(), 1);
    const auto change = service.changed.first();
    QCOMPARE(sortedIds(change.at(0)), QStringList({itemId('b'), itemId('c'), itemId('f')}));
    QCOMPARE(sortedIds(change.at(1)), QStringList({itemId('1'), itemId('2'), itemId('3'), itemId('7'), itemId('8')}));
    auto removed = change.at(2).toStringList();
    removed.sort();
    QCOMPARE(removed, QStringList({itemId('4'), itemId('5'), itemId('d'), itemId('e')}));
    reads.sort();
    QCOMPARE(reads, QStringList({u"4"_s, u"5"_s, u"7"_s, u"d"_s, u"e"_s}));
    QCOMPARE(service.library.notebooks()->count(), 4);
    QCOMPARE(service.library.notes()->count(), 6);
    QCOMPARE(service.notebook('b').value(titleKey).toString(), u"Renamed notebook"_s);
    QCOMPARE(service.notebook('c').value(parentKey).toString(), rootId);
    QCOMPARE(service.note('1').value(titleKey).toString(), u"Renamed note"_s);
    QCOMPARE(service.library.notes()->childCount(itemId('b')), 1);
    QCOMPARE(service.note('7').value(titleKey).toString(), u"Changed page"_s);
    QCOMPARE(service.searchChanged.count(), 1);
    QCOMPARE(ready.count(), 0);
    QCOMPARE(service.failed.count(), 0);

    QCOMPARE(service.sync(), QString());
    QCOMPARE(service.changed.count(), 0);
    QCOMPARE(service.searchChanged.count(), 0);
}

void ServiceSyncTest::failureChangesNoRow_data()
{
    QTest::addColumn<QString>("path");
    QTest::addColumn<int>("page");
    QTest::addColumn<int>("status");
    QTest::newRow("notebook list") << u"/folders"_s << 1 << 500;
    QTest::newRow("refused token on a later page") << u"/notes"_s << 2 << 403;
    // An answer that is not a page of a list.
    QTest::newRow("empty answer") << u"/notes"_s << 2 << 204;
    QTest::newRow("reads by ID") << u"/notes/"_s << 0 << 503;
}

// A sync that cannot read a page, or an item that the lists lack, changes no row. The next one can.
void ServiceSyncTest::failureChangesNoRow()
{
    QFETCH(QString, path);
    QFETCH(int, page);
    QFETCH(int, status);
    Service service;
    QVERIFY(service.start());
    service.addNotebook('b', u"Notebook"_s);
    for (const char digit : {'1', '2', '3', '5', '9'})
        service.addNote(digit, u"Note "_s + QLatin1Char(digit));
    QVERIFY(service.open());
    const auto notes = service.library.notes()->rows();
    changeOutside(*service.clipper);
    service.clipper->onGet = [path, page, status](const QUrl &url) {
        return url.path().startsWith(path) && QUrlQuery(url).queryItemValue(u"page"_s).toInt() == page ? status : 0;
    };

    const auto reason = service.sync();
    QVERIFY2(!reason.isEmpty(), qPrintable(path));
    QCOMPARE(service.finished.count(), 1);
    QCOMPARE(service.changed.count(), 0);
    QCOMPARE(service.library.notes()->rows(), notes);
    QCOMPARE(service.failed.count(), 0);

    service.clipper->onGet = {};
    QCOMPARE(service.sync(), QString());
    QCOMPARE(service.finished.count(), 1);
    QCOMPARE(service.library.notes()->count(), 4);
    QCOMPARE(service.note('1').value(titleKey).toString(), u"Renamed note"_s);
}

void ServiceSyncTest::stoppedServiceChangesNoRow()
{
    Service service;
    QVERIFY(service.start());
    service.addNote('1', u"Note"_s);
    QVERIFY(service.open());
    const auto notes = service.library.notes()->rows();
    service.clipper.reset();
    QCOMPARE(service.sync(), u"Cannot reach Joplin. Check the Web Clipper service and port."_s);
    QCOMPARE(service.changed.count(), 0);
    QCOMPARE(service.library.notes()->rows(), notes);
    QCOMPARE(service.failed.count(), 0);
    QVERIFY(service.library.canSync());
}

// The lists can be older than what Faristol wrote or read while they loaded.
void ServiceSyncTest::writesDuringASyncWin()
{
    Service service;
    QVERIFY(service.start());
    service.clipper->pageSize = 100;
    service.addNotebook('b', u"Renamed in Faristol"_s);
    for (const char digit : {'1', '2', '3', '4', '5'})
        service.addNote(digit, u"Note "_s + QLatin1Char(digit));
    QVERIFY(service.open());
    changeOutside(*service.clipper);
    const auto original = service.read('1');
    QVERIFY(!original.isEmpty());
    // The lists have a new version of these notes too, which is older than what follows below.
    service.clipper->editItem(notesKey, itemId('3'), {{titleKey, u"Changed, then trashed"_s}});
    service.clipper->editItem(notesKey, itemId('4'), {{titleKey, u"Changed twice"_s}});
    QVERIFY(service.holdNoteList());

    auto &library = service.library;
    QSignalSpy saved(&library, &LibraryOperations::saved);
    library.saveNote(rootId, original, {{titleKey, u"Saved in the sync"_s}, {u"body"_s, u"Saved body"_s}});
    library.saveNote(rootId, {}, {{titleKey, u"Created in the sync"_s}, {u"body"_s, QString()}});
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 2, signalTimeout);
    const auto created = saved.at(1).first().toMap().value(u"id"_s).toString();
    QSignalSpy moved(&library, &Library::noteMoveFinished);
    library.moveNote(itemId('2'), itemId('b'), u"move"_s);
    QTRY_COMPARE_WITH_TIMEOUT(moved.count(), 1, signalTimeout);
    QVERIFY(moved.first().at(1).toMap().value(u"ok"_s).toBool());
    QSignalSpy trashed(&library, &Library::trashFinished);
    library.moveToTrash(false, itemId('3'), u"trash"_s);
    QTRY_COMPARE_WITH_TIMEOUT(trashed.count(), 1, signalTimeout);
    QVERIFY(!library.notes()->has(itemId('3')));
    QSignalSpy renamed(&library, &Library::notebookRenameFinished);
    library.renameNotebook(itemId('b'), u"Renamed in the sync"_s, u"rename"_s);
    QTRY_COMPARE_WITH_TIMEOUT(renamed.count(), 1, signalTimeout);
    // The window opens a version that is newer than the listed one.
    service.clipper->editItem(notesKey, itemId('4'), {{titleKey, u"Opened in the sync"_s}});
    library.updateNoteSummary(service.read('4'));
    QVERIFY(library.syncing());

    service.clipper->releaseReplies();
    QCOMPARE(service.waitForSync(), QString());
    QCOMPARE(service.note('1').value(titleKey).toString(), u"Saved in the sync"_s);
    QVERIFY(library.notes()->has(created));
    QCOMPARE(service.note('2').value(parentKey).toString(), itemId('b'));
    QVERIFY(!library.notes()->has(itemId('3')));
    QCOMPARE(service.note('4').value(titleKey).toString(), u"Opened in the sync"_s);
    QCOMPARE(service.notebook('b').value(titleKey).toString(), u"Renamed in the sync"_s);
    // Only the outside changes come from the sync.
    QCOMPARE(service.changed.count(), 1);
    QCOMPARE(sortedIds(service.changed.first().at(0)), QStringList());
    QCOMPARE(sortedIds(service.changed.first().at(1)), QStringList({itemId('8')}));
    QCOMPARE(service.changed.first().at(2).toStringList(), QStringList({itemId('5')}));

    QCOMPARE(service.sync(), QString());
    QCOMPARE(service.changed.count(), 0);
}

// A sync is no new connection, so the replies to a note open and a save still count after it. The
// saved note is no outside change, although the service already lists its new version.
void ServiceSyncTest::waitingRepliesFinish()
{
    Service service;
    QVERIFY(service.start());
    for (const char digit : {'1', '2', '5'})
        service.addNote(digit, u"Note "_s + QLatin1Char(digit));
    QVERIFY(service.open());
    const auto original = service.read('2');
    QVERIFY(!original.isEmpty());
    changeOutside(*service.clipper);

    service.clipper->heldPaths = {u"/notes/"_s + itemId('1')};
    service.clipper->heldWrites = {u"/notes/"_s + itemId('2')};
    QSignalSpy ready(&service.library, &LibraryOperations::noteReady);
    QSignalSpy saved(&service.library, &LibraryOperations::saved);
    service.library.loadNote(itemId('1'), 7);
    service.library.saveNote(rootId, original, {{titleKey, u"Saved after the sync"_s}, {u"body"_s, u"Saved body"_s}});
    QTRY_COMPARE_WITH_TIMEOUT(service.clipper->heldCount(), 2, signalTimeout);
    QCOMPARE(service.sync(), QString());
    QCOMPARE(service.changed.count(), 1);
    QCOMPARE(sortedIds(service.changed.first().at(1)), QStringList({itemId('1'), itemId('8')}));
    QCOMPARE(ready.count(), 0);
    QCOMPARE(saved.count(), 0);

    service.clipper->releaseReplies();
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, signalTimeout);
    QCOMPARE(ready.first().first().toInt(), 7);
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, signalTimeout);
    QCOMPARE(service.note('2').value(titleKey).toString(), u"Saved after the sync"_s);
    QCOMPARE(service.failed.count(), 0);
}

// The late replies of a sync that lost its library do not reach the library that opens next.
void ServiceSyncTest::droppedSyncAnswersNothing()
{
    Service service;
    QVERIFY(service.start());
    service.addNote('1', u"Note"_s);
    service.addNote('5', u"Deleted later"_s);
    QVERIFY(service.open());
    QVERIFY(service.holdNoteList());
    service.library.disconnectService();
    QVERIFY(!service.library.syncing());
    changeOutside(*service.clipper);
    QVERIFY(service.open());
    const auto notes = service.library.notes()->rows();

    service.library.sync();
    service.clipper->releaseReplies();
    QCOMPARE(service.waitForSync(), QString());
    QCOMPARE(service.finished.count(), 1);
    QCOMPARE(service.changed.count(), 0);
    QCOMPARE(service.library.notes()->rows(), notes);
}

QTEST_GUILESS_MAIN(ServiceSyncTest)
#include "servicesynctest.moc"
