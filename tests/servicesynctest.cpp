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
        return finished.isEmpty() && !finished.wait(signalTimeout) ? u"no answer"_s : finished.first().first().toString();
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
    void writesDuringASyncWin();
};

// One sync shows every kind of outside change in one step, and reads by ID only the items that the
// lists lack. The next sync finds nothing to change.
void ServiceSyncTest::showsOutsideChanges()
{
    Service service;
    QVERIFY(service.start());
    for (const char digit : {'b', 'd', 'e'})
        service.addNotebook(digit, u"Notebook"_s);
    for (const char digit : {'1', '2', '3', '4', '5', '7'})
        service.addNote(digit, u"Note"_s);
    QVERIFY(service.open());

    auto &clipper = *service.clipper;
    changeOutside(clipper);
    clipper.editItem(foldersKey, itemId('b'), {{titleKey, u"Renamed notebook"_s}, {parentKey, rootId}});
    clipper.folders.remove(itemId('d'));
    clipper.editItem(foldersKey, itemId('e'), {{u"deleted_time"_s, trashedAt}});
    clipper.seedItem(foldersKey, itemId('f'), {{parentKey, rootId}, {titleKey, u"New notebook"_s}});
    clipper.editItem(notesKey, itemId('2'), {{parentKey, itemId('b')}});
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

    QCOMPARE(service.sync(), QString());
    QCOMPARE(service.changed.count(), 1);
    const auto change = service.changed.first();
    QCOMPARE(sortedIds(change.at(0)), QStringList({itemId('b'), itemId('f')}));
    QCOMPARE(sortedIds(change.at(1)), QStringList({itemId('1'), itemId('2'), itemId('7'), itemId('8')}));
    auto removed = change.at(2).toStringList();
    removed.sort();
    QCOMPARE(removed, QStringList({itemId('4'), itemId('5'), itemId('d'), itemId('e')}));
    reads.sort();
    QCOMPARE(reads, QStringList({u"4"_s, u"5"_s, u"7"_s, u"d"_s, u"e"_s}));
    QCOMPARE(service.notebook('b').value(titleKey).toString(), u"Renamed notebook"_s);
    QCOMPARE(service.note('2').value(parentKey).toString(), itemId('b'));
    QCOMPARE(service.note('7').value(titleKey).toString(), u"Changed page"_s);
    QCOMPARE(service.searchChanged.count(), 1);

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

// A sync that cannot read a page, or an item that the lists lack, changes no row.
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
    QCOMPARE(service.changed.count(), 0);
    QCOMPARE(service.library.notes()->rows(), notes);
    QCOMPARE(service.failed.count(), 0);

    // The sync can run again, here without the service.
    service.clipper.reset();
    QCOMPARE(service.sync(), u"Cannot reach Joplin. Check the Web Clipper service and port."_s);
    QCOMPARE(service.changed.count(), 0);
}

// The lists can be older than what Faristol wrote or read while they loaded.
void ServiceSyncTest::writesDuringASyncWin()
{
    Service service;
    QVERIFY(service.start());
    service.clipper->pageSize = 100;
    for (const char digit : {'1', '2', '3', '4', '5'})
        service.addNote(digit, u"Note "_s + QLatin1Char(digit));
    QVERIFY(service.open());
    changeOutside(*service.clipper);
    const auto original = service.read('1');
    QVERIFY(!original.isEmpty());
    // The lists have a new version of these notes too, which is older than what follows below.
    service.clipper->editItem(notesKey, itemId('3'), {{titleKey, u"Changed, then trashed"_s}});
    service.clipper->editItem(notesKey, itemId('4'), {{titleKey, u"Changed twice"_s}});
    auto &library = service.library;
    QString created;
    service.clipper->whileListing = [&]() {
        QSignalSpy saved(&library, &LibraryOperations::saved);
        library.saveNote(rootId, original, {{titleKey, u"Saved in the sync"_s}, {u"body"_s, u"Saved body"_s}});
        library.saveNote(rootId, {}, {{titleKey, u"Created in the sync"_s}, {u"body"_s, QString()}});
        QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 2, signalTimeout);
        created = saved.at(1).first().toMap().value(u"id"_s).toString();
        QSignalSpy trashed(&library, &Library::trashFinished);
        library.moveToTrash(false, itemId('3'), u"trash"_s);
        QTRY_COMPARE_WITH_TIMEOUT(trashed.count(), 1, signalTimeout);
        QVERIFY(!library.notes()->has(itemId('3')));
        // The window opens a version that is newer than the listed one.
        service.clipper->editItem(notesKey, itemId('4'), {{titleKey, u"Opened in the sync"_s}});
        library.updateNoteSummary(service.read('4'));
        QVERIFY(library.syncing());
    };
    QCOMPARE(service.sync(), QString());
    QVERIFY(!created.isEmpty());
    QCOMPARE(service.note('1').value(titleKey).toString(), u"Saved in the sync"_s);
    QVERIFY(library.notes()->has(created));
    QVERIFY(!library.notes()->has(itemId('3')));
    QCOMPARE(service.note('4').value(titleKey).toString(), u"Opened in the sync"_s);
    // Only the outside changes come from the sync.
    QCOMPARE(service.changed.count(), 1);
    QCOMPARE(sortedIds(service.changed.first().at(0)), QStringList());
    QCOMPARE(sortedIds(service.changed.first().at(1)), QStringList({itemId('8')}));
    QCOMPARE(service.changed.first().at(2).toStringList(), QStringList({itemId('5')}));

    QCOMPARE(service.sync(), QString());
    QCOMPARE(service.changed.count(), 0);
}

QTEST_GUILESS_MAIN(ServiceSyncTest)
#include "servicesynctest.moc"
