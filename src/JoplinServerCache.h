#pragma once
#include "JoplinItemCodec.h"
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QVariantMap>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class IndexStamps;

// The offline copy of one Joplin Server account for JoplinServerSource: the item metadata and the
// delta cursor of the library, the raw items of its notes, and the resources that the reader
// loaded. The source shows the library from it at once and reads from it while the server cannot
// be reached. The cache is disposable: a missing, damaged or foreign file reads as nothing.
//
// Layout under the root folder. Every folder is 0700 and every file 0600 (OwnerOnlyFile):
//   <root>/<account>/library.cache   the metadata and the cursor
//   <root>/<account>/items/<id>.md   the raw Joplin item of a note or of a loaded resource
//   <root>/<account>/resources/<id>  the file of a loaded resource
// <account> is the account digest that JoplinServerSource::mutationIdentity also uses: SHA-256 of
// the normalized server URL and the email. Two accounts never share a folder, and no name holds
// the email. Nothing in the cache holds the session or the password.
//
// Every read and write runs on one worker thread of the cache, in the order of the calls. The
// results return to the owner thread through queued calls on this object, so none runs after the
// cache is gone. Each call captures the account folder when it is made, so a job of an earlier
// account never touches the next one.
class JoplinServerCache : public QObject
{
    Q_OBJECT
public:
    using Item = JoplinItemCodec::Item;

    // The library as the source holds it, without bodies.
    struct Library {
        // The cursor after the last delta page that these rows include.
        QString cursor;
        bool encrypted = false;
        QHash<QString, QVariantMap> folders;
        QHash<QString, QVariantMap> notes;
        // The update time of every other item, such as a resource.
        QHash<QString, qint64> otherItems;
        // The items that the walks found but could not read. The cursor can be past them, so they
        // stay unreadable after a restart until a walk reads them.
        QSet<QString> unreadable;
    };
    // The changes of one delta page or one downloaded item, written by one job.
    struct Batch {
        // Raw items to store, by ID.
        QHash<QString, QByteArray> items;
        // IDs whose raw item and resource file leave the cache.
        QStringList removed;
        // The library to store, or nothing to keep the stored one.
        std::optional<Library> library;
    };
    // A note to read for the search index, and the stamp that its library row gives.
    struct BodyRequest {
        QString id;
        QString stamp;
    };
    // A loaded resource: its item, then its bytes for an image or its cached file otherwise.
    // Both are empty when the cache has no file for it.
    struct Resource {
        std::optional<Item> item;
        QByteArray data;
        QString file;
    };
    // These run on the worker thread, so they may read only their arguments and their own copies.
    // Rows makes the shown notebook and note rows of a library. EntryFor makes the search entry of
    // a note item, or an empty map when it has no body to index.
    using Rows = std::function<void(const Library &library, QVariantList &folders, QVariantList &notes)>;
    using EntryFor = std::function<QVariantMap(const Item &item)>;
    using LibraryRead = std::function<void(std::optional<Library> library, QVariantList folders, QVariantList notes)>;
    using BodiesRead = std::function<void(QVariantMap entries, QStringList missing, bool finished)>;

    explicit JoplinServerCache(QObject *parent = nullptr);
    // Stops a running body read and waits for the job that runs.
    ~JoplinServerCache() override;

    // The folder that holds the folder of each account. An empty root turns the cache off.
    void setRoot(const QString &root);
    // Uses the folder of the account `digest` (see JoplinServerSource::mutationIdentity), or no
    // folder when it is empty. Stops a running body read.
    void setAccount(const QByteArray &digest);
    // An account folder is set.
    bool enabled() const;
    // The folder of the current account, or an empty string.
    QString directory() const;

    // Reads the library that write stored and makes its rows with `rows`. `done` gets nothing when
    // the file is missing, damaged, of another format, for another account, or readable by another
    // user.
    void readLibrary(Rows rows, LibraryRead done);
    // Stores the batch: the removals, then the items, then the library. A raw item that the cache
    // cannot replace, or an item or resource file that it cannot remove, keeps the stored library
    // and its cursor as they are until a later batch stores or removes that ID. So the cursor never
    // passes an item that is out of date in the cache, and the next walk from the cursor downloads
    // the item again. `done`, when set, gets whether every step of the batch worked.
    void write(Batch batch, std::function<void(bool stored)> done = {});
    // Reads and parses the raw item `id`. `done` gets nothing when it is missing or not valid.
    void readItem(const QString &id, std::function<void(std::optional<Item>)> done);
    // Makes the search entries of the notes `notes` from their raw items. A note that `known`
    // holds at its stamp is skipped. `ready` gets the entries a batch at a time, with the IDs
    // that have no valid raw item, and `finished` true with the last batch.
    void readBodies(QList<BodyRequest> notes, std::shared_ptr<const IndexStamps> known, EntryFor entryFor, BodiesRead ready);
    // Stores the item and the bytes of the resource `id`.
    void storeResource(const QString &id, const QByteArray &item, const QByteArray &data);
    // Stores the item of the resource `id` and a copy of the local file `file`, then calls
    // `stored`, whether the copy worked or not. The worker only reads `file`.
    void storeResourceFile(const QString &id, const QByteArray &item, const QString &file, std::function<void()> stored);
    // Reads the resource `id` that storeResource or storeResourceFile stored. An image's bytes are
    // read into memory; another file stays in the cache and `file` names it.
    void readResource(const QString &id, std::function<void(Resource)> done);
    // Deletes the folder of the account `digest`, as when the person signs out of it. It runs on
    // the worker thread after every earlier job, so no job of the account writes after it. When it
    // is the current account, the cache first stops using it, as setAccount({}) does. Refuses a
    // digest that is not 64 lowercase hex characters, and a root that is a symbolic link. A link
    // in the account's place, or inside its folder, is removed and never followed.
    void removeAccount(const QByteArray &digest);

private:
    // Runs `job` on the worker thread after every earlier job.
    void run(std::function<void()> job);
    // Runs `call` on the owner thread, unless the cache is gone first.
    void post(std::function<void()> call);

    QString root;
    // The digest of the current account, stored in library.cache, and its folder.
    QByteArray accountDigest;
    QString account;
    // Set when the account changes or the cache goes, so a running body read stops.
    std::shared_ptr<std::atomic_bool> cancelled = std::make_shared<std::atomic_bool>(false);
    // The IDs that a batch could not store or remove, by account folder (see write). Only the
    // jobs on the worker thread use it.
    QHash<QString, QSet<QString>> unstored;
    QThreadPool worker;
};
