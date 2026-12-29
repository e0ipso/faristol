#pragma once
#include "LibrarySource.h"
#include "RemoteSearch.h"
#include "RequestQueue.h"
#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSet>
#include <array>
#include <memory>

class QNetworkReply;

// The library source for Joplin's Web Clipper service on the loopback address.
//
// A large library arrives in parts (JOPL-0213): libraryStarted shows the notebooks, then each page
// of notes reaches the views as it arrives, with loadProgress. Faristol never reads every note body:
// a note's body is read when it opens, and search runs on the service through /search, which
// returns the bodies of one page of results for the excerpts. At most maxRequests requests for
// notebooks, notes and search run at once; the others wait their turn, and a stale search leaves
// the queue or stops.
class Api : public LibrarySource, public RemoteSearch
{
    Q_OBJECT
public:
    Api();
    Q_INVOKABLE void connectLibrary(QString secret, int port, QString draftFolder = QString(), QString draftNote = QString());
    // Forgets the token and the connected library; replies to earlier requests are ignored.
    Q_INVOKABLE void disconnectLibrary();
    // The port of the last connection that succeeded. It is set before libraryReady.
    int connectedPort() const;
    void loadNote(QString id, int requestId) override;
    void previewNote(QString id, int requestId) override;
    void loadNotebook(QString id, int requestId) override;
    void retrySearchLoad() override;
    void saveNote(QString folder, QVariantMap original, QVariantMap edits) override;
    void writeNote(NoteWrite write, StillCurrent current, WriteDone done) override;
    void readNotebookForWrite(const QString &id, StillCurrent current, WriteDone done) override;
    void readNotebookTree(StillCurrent current, NotebookTreeDone done) override;
    void readTrashTree(StillCurrent current, NotebookTreeDone done) override;
    // Lists every notebook and note again, reads by ID the shown rows that the lists lack, and then
    // applies the differences in one step.
    void syncLibrary(ShownRows shown, StillCurrent current, SyncDone done) override;
    void readTrashItem(bool notebook, const QString &id, StillCurrent current, WriteDone done) override;
    void readTrashMember(bool notebook, const QString &id, StillCurrent current, WriteDone done) override;
    void writeTrashItem(const TrashStep &step, StillCurrent current, WriteDone done) override;
    QByteArray trashProof(QVariantMap item, bool notebook) const override;
    void writeNotebook(const QString &id, const QVariantMap &edits, const QByteArray &ifMatch, StillCurrent current, WriteDone done) override;
    bool supportsApiWrites() const override;
    Kind kind() const override;
    // The service cannot list every note of a notebook, so notebooks never move to the Trash.
    Capabilities capabilities() const override;
    QByteArray mutationIdentity() const override;
    void writePlannedCreate(PlannedCreate plan, bool confirmOnly, StillCurrent current, WriteDone done) override;
    void readNoteForWrite(const QString &id, StillCurrent current, WriteDone done) override;
    void verifyApiNotebookPath(NotebookPath path, StillCurrent current, PathVerified done) override;
    void discardCreateDraft() override;
    QString unconfirmedNote() const override;
    // Joplin's REST rows carry the `editable` flag that noteForReader sets.
    bool editable(const QVariantMap &note) const override;
    // Reads GET /resources/:id for the title and MIME type, then GET /resources/:id/file.
    void loadResource(QString id) override;
    void readApiAttachment(const QString &id, bool download, StillCurrent current, AttachmentDone done) override;
    // Sends POST /resources with the file and its title as multipart form data, as the Data API
    // expects, and checks that the reply describes a new resource.
    void createResource(QByteArray data, QVariantMap file, int requestId) override;
    // Checks the note whose save was not confirmed and the resource's notes, then sends
    // DELETE /resources/:id.
    void deleteUnlinkedResource(QString id, QString earlierNote) override;

    // Searches the connected library through GET /search (JOPL-0213).
    void searchRemote(int channel, const QString &term, int offset, int count, PageReady done) override;
    void cancelRemoteSearch(int channel) override;
    // The /search query for a term that Faristol's search field holds: "#tag" finds a tag, one word
    // finds words that start with it, and other text finds it as a phrase.
    Q_INVOKABLE QString serviceQuery(const QString &term) const;

    // The most requests that run at once.
    static constexpr int maxRequests = 4;

protected:
    void searchBodies(QVariantList notes) override;

private:
    struct Credentials {
        QString token;
        int port = 41184;
    };
    struct LibraryLoad {
        Credentials credentials;
        QString draftFolder;
        QString draftNote;
    };
    // The notes of the library that is loading, page by page.
    struct NotesLoad {
        Credentials credentials;
        int nextPage = 1;
        // The last page, once a reply says that no page follows; 0 until then.
        int lastPage = 0;
        int inFlight = 0;
        int loaded = 0;
        // The notebooks, until the first page of notes shows them with its notes.
        QVariantList folders;
        bool started = false;
    };
    // One sync: what it found so far, and what it must leave alone.
    struct LibrarySync {
        ShownRows shown;
        StillCurrent current;
        SyncDone done;
        // The rows that showed when the sync started, by ID.
        QHash<QString, QVariantMap> start{};
        // The IDs of the items that the service holds, and the rows that differ from `start`. A sync
        // of a large library keeps no second copy of the rows that did not change.
        QSet<QString> found{};
        QHash<QString, QVariantMap> folders{};
        QHash<QString, QVariantMap> notes{};
        // The shown items that Joplin deleted or moved to the Trash.
        QSet<QString> gone{};
        // The items that Faristol wrote during the sync. What the service sent can be older than the
        // write, and the write updates the rows itself, so the sync leaves these items alone.
        QSet<QString> written{};
        struct Missing {
            bool notebook;
            QString id;
        };
        // The shown items that still need a read by ID, and how many reads run.
        QList<Missing> missing{};
        int inFlight = 0;

        void add(bool notebook, const QVariantMap &row);
    };
    // A request in the queue or running. RequestQueue::cancel drops it and its answer.
    using CallHandle = RequestQueue::Handle;

    using Callback = std::function<void(QJsonObject)>;
    using RequestFailure = std::function<void(int)>;
    QNetworkAccessManager network;
    Credentials credentials;
    quint64 libraryRevision = 0;
    std::shared_ptr<LibraryLoad> connectingLibrary;
    std::shared_ptr<NotesLoad> notesLoad;
    std::shared_ptr<LibrarySync> librarySync;
    // The IDs of the notes and notebooks whose write waits for its reply.
    QSet<QString> writing;
    // The requests that wait for a free place, and the ones running.
    RequestQueue requests{network, maxRequests};
    // The running /search requests of each search channel.
    std::array<QList<CallHandle>, 2> searches;
    QJsonObject submittedCreate;
    void createNote(const QString &folder, QJsonObject draft, StillCurrent current, WriteDone done);
    void storePlannedResource(PlannedCreate plan, bool confirmOnly, StillCurrent current, WriteDone done);
    void verifyResourceBytes(const Credentials &connection, const PlannedCreate &plan, QVariantMap metadata, StillCurrent current, WriteDone done);
    // Gives `add` every notebook or note that is not in the Trash, page by page, and then calls
    // `listed`. Nothing answers once `current` is false.
    using RowFound = std::function<void(const QVariantMap &)>;
    void listRows(const Credentials &connection, bool notebooks, int page, StillCurrent current, RowFound add, std::function<void()> listed, Failure failure);
    void listForSync(const std::shared_ptr<LibrarySync> &sync, bool notebooks, std::function<void()> listed);
    // Looks for shown rows that the service did not list. An item can change page while the list loads
    // and then be on no page, so its absence proves nothing: readMissing asks for each one by ID.
    void confirmMissing(const std::shared_ptr<LibrarySync> &sync);
    void readMissing(const std::shared_ptr<LibrarySync> &sync);
    // Compares the rows that differ with the shown `rows`, which can be newer than the start of the
    // sync, sends the differences and ends the sync.
    void applySync(const std::shared_ptr<LibrarySync> &sync, const NotebookTree &rows);
    bool syncRuns(const std::shared_ptr<LibrarySync> &sync) const;
    void finishSync(const std::shared_ptr<LibrarySync> &sync, const QString &reason);
    void readTreePage(bool includeTrash, bool folders, int page, std::shared_ptr<NotebookTree> tree, StillCurrent current, NotebookTreeDone done);
    void readApiTree(bool includeTrash, StillCurrent current, NotebookTreeDone done);
    void readApiNotebook(const QString &id, bool includeTrash, StillCurrent current, WriteDone done);
    void verifyNotebook(const Credentials &connection,
                        const QString &folder,
                        StillCurrent current,
                        std::function<void()> proceed,
                        WriteDone done,
                        bool notebookWrite = false);
    // Checks that the draft's note is still in the draft's notebook, then activates the library.
    void verifyDraft(const std::shared_ptr<LibraryLoad> &library, const QVariantList &folders);
    void activateLibrary(const LibraryLoad &library, const QVariantList &folders);
    // Asks for the next pages of notes, as many as may run at once.
    void loadNotePages(const std::shared_ptr<NotesLoad> &load);
    void finishNotes(const std::shared_ptr<NotesLoad> &load);
    // One search on the service: Faristol drops trashed rows and the locked rows whose title does not
    // match, so the service's position of a result can be after its place in the window's list.
    struct SearchRun {
        int channel = 0;
        QString term;
        QString query;
        // A note without a readable body stays only when its title holds this text.
        QString titleText;
        int offset = 0;
        int wanted = 0;
        QVariantList rows;
        PageReady done;
    };
    // Where the last page of each channel's search ended: the window's offset after it and the
    // service's position of the next row.
    struct SearchCursor {
        QString term;
        int shown = 0;
        int position = 0;
    };
    std::array<SearchCursor, 2> cursors;
    // Fetches the /search page that holds the service's position `position`, and the pages after
    // it, until the run has its rows; then calls its `done`.
    void searchPages(const std::shared_ptr<SearchRun> &run, int position);
    void fetchNote(QString id, std::function<void(QVariantMap)> loaded, std::function<void(QString)> failed);
    CallHandle request(const Credentials &connection,
                       QString path,
                       QString fields,
                       int page,
                       QByteArray method,
                       QJsonObject data,
                       Callback done,
                       RequestFailure onFailure = {},
                       QList<std::pair<QString, QString>> query = {});
    // A request to the service at `path` with the token and, when set, `fields`, `page` and the
    // other query items `query`.
    static QNetworkRequest
    serviceRequest(const Credentials &connection, const QString &path, const QString &fields, int page, const QList<std::pair<QString, QString>> &query = {});
    static QString requestFailureMessage(int status);
    void requestFailed(int status);
};
