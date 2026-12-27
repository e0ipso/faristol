#pragma once
#include <QHash>
#include <QString>
#include <QVariantMap>
#include <optional>

// The metadata of a sync folder's item files, kept between runs in Faristol's cache folder
// (JOPL-0211), so a large folder opens from it at once. The cache is disposable: a file that is
// missing, corrupt, of another format or for another folder reads as nothing, and the source reads
// the folder in full. The cache never goes into the sync folder.
//
// Each entry is the stamp of one item file, its size and modification time, with the metadata
// that the scan parsed from it. A file that changes gets a new stamp, so the source parses it again.
class SyncFolderCache
{
public:
    struct Entry {
        qint64 size = 0;
        qint64 modified = 0;
        // The Joplin item type, or 0 for a file that is not a valid item.
        int type = 0;
        // The item's properties without a body or encrypted data; empty for an invalid file.
        QVariantMap fields;
        bool operator==(const Entry &) const = default;
    };
    // The entries by item ID.
    using Entries = QHash<QString, Entry>;

    // The cache file of the sync folder `folder` in `directory`, or an empty string when
    // `directory` is empty.
    static QString fileFor(const QString &directory, const QString &folder);
    // Reads the entries that `write` stored for `folder`. Returns nothing when the file is missing,
    // damaged, of another format or for another folder.
    static std::optional<Entries> read(const QString &file, const QString &folder);
    // Replaces the cache file atomically, readable by the owner only (OwnerOnlyFile). Makes its
    // directory, owner-only, when needed, and refuses a directory that another user can read.
    // Returns false when a step fails; the previous file then stays.
    static bool write(const QString &file, const QString &folder, const Entries &entries);
};
