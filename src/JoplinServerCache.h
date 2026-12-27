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

// The offline copy of one Joplin Server account for JoplinServerSource. The cache is disposable:
// a missing, damaged or foreign file reads as nothing.
//
// Layout under the root folder. Every folder is 0700 and every file 0600 (OwnerOnlyFile):
//   <root>/<account>/library.cache   the metadata and the cursor
//   <root>/<account>/items/<id>.md   the raw Joplin item of a note or of a loaded resource
//   <root>/<account>/resources/<id>  the file of a loaded resource
// <account> is JoplinServerSource::accountDigest, so no name holds the email. Nothing in the cache
// holds the session or the password.
//
// Every job runs on one worker thread, in the order of the calls, and captures the account folder
// when it is made. Results return through queued calls on this object, so none runs after the
// cache is gone.
class JoplinServerCache : public QObject
{
    Q_OBJECT
public:
    using Item = JoplinItemCodec::Item;

    // The library as the source holds it, without bodies (see the JoplinServerSource members).
    struct Library {
        QString cursor;
        bool encrypted = false;
        QHash<QString, QVariantMap> folders;
        QHash<QString, QVariantMap> notes;
        QHash<QString, qint64> otherItems;
    };
    struct Batch {
        // Raw items to store, by ID.
        QHash<QString, QByteArray> items;
        // IDs whose raw item and resource file leave the cache.
        QStringList removed;
        // Nothing keeps the stored library.
        std::optional<Library> library;
    };
    struct BodyRequest {
        QString id;
        QString stamp;
    };
    // The bytes of an image, or the cached file of another resource. Both are empty when the cache
    // has no file for it.
    struct Resource {
        std::optional<Item> item;
        QByteArray data;
        QString file;
    };
    // Rows and EntryFor run on the worker thread, so they may read only their arguments and their
    // own copies. EntryFor returns an empty map for a note with no body to index.
    using Rows = std::function<void(const Library &library, QVariantList &folders, QVariantList &notes)>;
    using EntryFor = std::function<QVariantMap(const Item &item)>;
    using LibraryRead = std::function<void(std::optional<Library> library, QVariantList folders, QVariantList notes)>;
    using BodiesRead = std::function<void(QVariantMap entries, QStringList missing, bool finished)>;

    explicit JoplinServerCache(QObject *parent = nullptr);
    // Stops a running body read and waits for the job that runs.
    ~JoplinServerCache() override;

    // An empty root turns the cache off.
    void setRoot(const QString &root);
    // An empty digest means no folder. Stops a running body read.
    void setAccount(const QByteArray &digest);
    bool enabled() const;
    QString directory() const;

    // `done` gets nothing when the file is missing, damaged, of another format, for another
    // account, or readable by another user.
    void readLibrary(Rows rows, LibraryRead done);
    // Stores the removals, then the items, then the library.
    void write(Batch batch);
    // `done` gets nothing when the item is missing or not valid.
    void readItem(const QString &id, std::function<void(std::optional<Item>)> done);
    // Skips a note that `known` holds at its stamp. `ready` gets the entries a batch at a time, with
    // the IDs that have no valid raw item, and `finished` true with the last batch.
    void readBodies(QList<BodyRequest> notes, std::shared_ptr<const IndexStamps> known, EntryFor entryFor, BodiesRead ready);
    void storeResource(const QString &id, const QByteArray &item, const QByteArray &data);
    // Copies `file`, which the worker only reads, then calls `stored` whether the copy worked or not.
    void storeResourceFile(const QString &id, const QByteArray &item, const QString &file, std::function<void()> stored);
    void readResource(const QString &id, std::function<void(Resource)> done);
    // Runs after every earlier job, so no job of the account writes after it; the current account
    // is dropped first. Refuses a digest that is not 64 lowercase hex characters, and a root that
    // is a symbolic link. A link in the account's place, or inside its folder, is removed and
    // never followed.
    void removeAccount(const QByteArray &digest);

private:
    void run(std::function<void()> job);
    // Runs `call` on the owner thread, unless the cache is gone first.
    void post(std::function<void()> call);

    QString root;
    // Stored in library.cache, so a file of another account reads as nothing.
    QByteArray accountDigest;
    QString account;
    // Set when the account changes or the cache goes, so a running body read stops.
    std::shared_ptr<std::atomic_bool> cancelled = std::make_shared<std::atomic_bool>(false);
    QThreadPool worker;
};
