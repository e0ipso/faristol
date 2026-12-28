#pragma once

#include "FaristolClientCredentials.h"
#include "LibraryOperations.h"
#include <QHttpHeaders>
#include <QPointer>

class FaristolServer;
class FaristolHttpsListener;
class FaristolTransferTickets;

// One authenticated request, bound to the source that was active on admission.
// Route handlers use this guard before dispatch and again when delivering results.
class FaristolApiAccess
{
public:
    using Status = LibrarySource::WriteStatus;
    using ReadDone = LibrarySource::WriteDone;
    using ResourceReader = std::function<void(LibrarySource &, const QString &resourceId, ReadDone)>;
    using Checked = std::function<void(Status)>;

    Status status() const;
    std::optional<FaristolClientCredentials::Client> authenticatedClient() const;
    QVariantMap noteSummary(const QString &id) const;
    // Scoped candidates from the mounted catalog. Build search matches only
    // from visible candidates and pass details through the guarded reads.
    QVariantList notebooks() const;
    QVariantList noteSummaries() const;
    // Whether a notebook row, or the parent of a note row, is notebookId or a descendant of it in the mounted
    // catalog, with every notebook on its path live. It does not check the grant, so use it only on visible rows.
    bool withinNotebook(const QString &notebookId, const QVariantMap &item, bool notebook) const;
    void readNotebook(const QString &id, ReadDone done, bool withRevision = false) const;
    void readNote(const QString &id, ReadDone done) const;
    // The injected reader is called only after the current note proves the reference.
    void readAttachment(const QString &noteId, const QString &resourceId, ResourceReader read, ReadDone done) const;
    void readAttachment(const QString &noteId, const QString &resourceId, bool download, LibrarySource::AttachmentDone done) const;

    using TrashIntersection = LibraryOperations::TrashIntersection;
    Status checkPendingTrash(const QString &id, TrashIntersection route) const;
    using TrashListDone = std::function<void(Status, QVariantList)>;
    void trashList(TrashListDone done) const;
    void readTrashEntry(bool notebook, const QString &id, const QString &expectedRoot, ReadDone done) const;
    void changeTrash(const QByteArray &key, LibraryOperations::TrashRequest request, LibraryOperations::ApiWriteDone done) const;

    // An empty destination selects the library root. A missing destination leaves
    // the parent unchanged. Use for notebook updates and other subtree mutations.
    void manageNotebook(const QString &id, std::optional<QString> destination, Checked done) const;
    void
    patchNotebook(const QString &id, const QByteArray &key, const QByteArray &ifMatch, const QVariantMap &edits, LibraryOperations::ApiWriteDone done) const;
    void updateNote(const QString &id, const QByteArray &ifMatch, const QVariantMap &edits, LibraryOperations::ApiWriteDone done) const;
    void patchNote(const QString &id,
                   const QByteArray &key,
                   const QByteArray &ifMatch,
                   const QVariantMap &edits,
                   LibraryOperations::ApiWriteDone done,
                   LibraryOperations::SnapshotNotePath snapshotPath,
                   const QString &unlinkResource = {}) const;
    void create(const QByteArray &key,
                LibraryOperations::ApiCreateRequest request,
                LibraryOperations::ApiCreateDone done,
                LibraryOperations::SnapshotNotePath snapshotPath = {}) const;

private:
    friend class FaristolServer;
    friend class FaristolHttpsListener;
    friend class FaristolTransferTickets;
    FaristolApiAccess(LibraryOperations &library, FaristolClientCredentials &credentials, const QHttpHeaders &headers);

    using ClientResolver = std::function<std::optional<FaristolClientCredentials::Client>()>;
    FaristolApiAccess(LibraryOperations &library, ClientResolver resolveClient);

    struct Scope {
        Status status;
        FaristolClientCredentials::Grant grant = {};
        // The bound source enforces share permissions (LibrarySource::Capabilities::sourceEnforcesShares).
        bool sharesEnforced = false;
    };
    Scope scope() const;
    QVariantMap projectNotebook(const FaristolClientCredentials::Grant &grant, QVariantMap row) const;
    bool visibleNotebook(const FaristolClientCredentials::Grant &grant, QString id) const;
    bool visibleNote(const FaristolClientCredentials::Grant &grant, const QVariantMap &row) const;
    void verifyPaths(const QStringList &notebookIds, Checked done) const;
    static Status notebookMutationScope(const Scope &scope,
                                        const QString &id,
                                        const std::optional<QString> &destination,
                                        const LibrarySource::NotebookTree &tree,
                                        const QStringList &paths = {});
    void
    verifyNotebookMutation(const QString &id, const std::optional<QString> &destination, const QStringList &paths, LibrarySource::NotebookTreeDone done) const;
    Status writableParent(const Scope &scope, const QString &id, bool rootAllowed) const;
    Status noteWrite(const Scope &scope, const QVariantMap &row, std::optional<QString> destination) const;
    Status createPermission(const LibraryOperations::ApiCreateRequest &request, const QString &resultId) const;

    QPointer<LibraryOperations> library;
    ClientResolver resolveClient;
    quint64 generation;
    QByteArray identity;
    QString clientId;
};
