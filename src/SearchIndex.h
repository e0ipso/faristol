#pragma once
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QWaitCondition>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class LibraryModel;
class RemoteSearch;
class IndexReader;
class IndexWriter;
class SearchScripts;

// The stamps of the notes that the open search index holds (JOPL-0209). A source compares them
// with its notes on a worker thread and reads only the notes that changed.
class IndexStamps
{
public:
    // Whether the index holds the note `id` at `stamp`. Waits until the index has read its stamps
    // or failed to open; an index that failed holds none.
    bool unchanged(const QString &id, const QString &stamp) const;
    // Sets the stamps and wakes the waiting readers. Only the first call counts.
    void finish(QHash<QString, QString> loaded);

private:
    mutable QMutex mutex;
    mutable QWaitCondition ready;
    bool done = false;
    QHash<QString, QString> stamps;
};

// A persistent full-text index of the open library's notes, and the search over it (JOPL-0209).
//
// The index is one SQLite database per library under `directory`, with an FTS5 table that uses
// the trigram tokenizer: a phrase finds the folded, lower-case term anywhere in a title, the prose
// or the code, as the window's search always has. A #tag search matches whole tags only. One
// worker thread writes the index and another runs the searches, so the GUI thread only sends
// requests and receives result pages.
//
// Inside each group, title matches first and then body matches, results go by bm25() with the
// title weighted above the prose and the prose above the code, then by the note order. The worker
// makes the excerpts and the match ranges with src/SearchText.js, the same code that marks the
// search preview.
class SearchIndex : public QObject
{
    Q_OBJECT
    // The index is open, so a search also looks in the note bodies. Until then, and when the index
    // cannot open, a search finds note titles only.
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    // The searches run on the open library's service (JOPL-0213). Its results arrive a page at a
    // time without a total: `total` in resultsReady counts one more note while more follow.
    Q_PROPERTY(bool remote READ remote NOTIFY remoteChanged)
public:
    // `notes` gives the notes to search, in order. An empty `directory` means the "search" folder
    // in QStandardPaths::CacheLocation.
    SearchIndex(LibraryModel *notes, const QString &directory, QObject *parent = nullptr);
    ~SearchIndex() override;

    bool ready() const;
    bool remote() const;
    // Sends the searches to `search`, or to the index when it is null. Stops the running searches.
    void setRemote(RemoteSearch *search);
    // A desktop view can order equal-ranked hits. It maps each displayed row to its
    // source row and calls noteRowsChanged when the display order or contents change.
    void setNoteOrder(std::function<int(int)> sourceRow);
    void noteRowsChanged();

    // Opens the index `name` for a library whose notes are `ids`, and drops every other note from
    // it. A source reads the returned stamps to skip the notes that have not changed.
    std::shared_ptr<const IndexStamps> open(const QString &name, const QStringList &ids);
    void close();
    // Deletes the database of the index `name` and its SQLite side files (-wal, -shm, -journal),
    // as when the person signs out of its library. Closes the index first when `name` is open.
    // The writer thread deletes the files once the reader thread has closed them too, and before
    // any later open, so an index opened after this call starts empty. Refuses a name with a path
    // separator.
    void removeIndex(const QString &name);
    // Adds or replaces notes: each entry is {id, stamp, title, body, markup_language}, where
    // `stamp` may be missing. The worker reads only a body that differs from the indexed one; an
    // unchanged body updates the stamp and the title only. A note without a body leaves the index.
    void write(const QVariantList &entries);
    void remove(const QStringList &ids);
    void retitle(const QString &id, const QString &title);
    // Calls `done` on the GUI thread once every earlier write is in the index, unless the index
    // closes or opens another library first.
    void flush(std::function<void()> done);
    // Merges the index's segments, when a load has finished.
    void optimize();
    // The library's notes changed where the rows do not show it, as after a save through the
    // service (JOPL-0213), so a shown search runs again.
    void notesEdited();

    // The searches run on separate channels, so one never stops the other.
    enum Channel {
        // The search workspace.
        Workspace,
        // The editor's link picker.
        LinkPicker,
        ChannelCount,
    };
    Q_ENUM(Channel)

    // Starts a search for `term` on `channel` and returns its generation. A newer search on the
    // same channel makes the older ones stop. resultsReady brings the first `count` results.
    // A non-empty `scope` keeps only the notes in those notebooks, before the results are ranked,
    // counted and paged. A remote search ignores it: the service searches the whole library.
    Q_INVOKABLE int search(const QString &term, int count, int channel = Workspace, const QStringList &scope = {});
    // Formats an excerpt for an already-authorized literal body match.
    QString bodyMatchExcerpt(const QString &term, const QString &body, int markup);
    // Asks for `count` more results of the search `generation`, from `offset`.
    Q_INVOKABLE void more(int generation, int offset, int count);
    // Stops the searches of `channel` and returns a generation that no results carry.
    Q_INVOKABLE int cancel(int channel = Workspace);

Q_SIGNALS:
    void readyChanged();
    void remoteChanged();
    // A page of results: `notes` holds {kind, id, notebookId, title, titleMatch, excerpt,
    // matchRanges: {title, excerpt}} from `offset`; `total` is the number of note results.
    // `titlesOnly` is true when the index was not ready, so only titles were searched.
    void resultsReady(int generation, const QString &term, const QVariantList &notes, int offset, int total, bool titlesOnly);
    // The index or the notes changed, so the results of a search may be different now.
    void changed();

private:
    LibraryModel *rows;
    std::function<int(int)> noteOrder;
    QString folder;
    QThread writerThread;
    QThread readerThread;
    IndexWriter *writer;
    IndexReader *reader;
    std::unique_ptr<SearchScripts> excerptScripts;
    // Counts the opened libraries, so answers about an earlier one are dropped.
    int session = 0;
    // The database file of the open library, or empty when it has none.
    QString writerFile;
    // The flush callbacks by token.
    QHash<int, std::function<void()>> flushes;
    int flushCount = 0;
    bool isReady = false;
    RemoteSearch *service = nullptr;
    // The term of the newest search of each channel, for its later pages from the service.
    std::array<QString, ChannelCount> terms;
    std::shared_ptr<IndexStamps> stamps;
    // The newest search of each channel; the reader drops the searches before it.
    std::shared_ptr<std::array<std::atomic<int>, ChannelCount>> latest;
    int generations = 0;
    // The notes changed since the reader last had them.
    bool notesChanged = true;
    struct Search {
        int channel;
        int generation;
        QString term;
        int count;
        QStringList scope;
    };
    // While an index opens, a search waits for it up to openWaitLimit ms; after that, or when it
    // cannot open, the search finds titles only. Only the newest waiting search runs.
    static constexpr int openWaitLimit = 300;
    bool deferring = false;
    std::array<std::optional<Search>, ChannelCount> pending;
    QTimer openWait;

    void setReady(bool value);
    void sendNotes();
    void send(const Search &request);
    void stopDeferring();
    // Asks the service for a page of the search `generation` and has the reader describe it.
    void searchService(int channel, int generation, const QString &term, int offset, int count);
};
