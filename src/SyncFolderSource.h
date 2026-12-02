#pragma once
#include "LibrarySource.h"
#include <QHash>
#include <optional>

// A Joplin File system sync target, read as a library. docs/research/joplin-filesystem-sync.md
// is the format contract. The source only reads: it never writes, renames or deletes a file.
class SyncFolderSource : public LibrarySource
{
    Q_OBJECT
public:
    using LibrarySource::LibrarySource;

    // A parsed item file. `fields` holds the item's properties as the reader gets them.
    struct Item {
        int type = 0;
        QVariantMap fields;
    };

    // Reads the folder at `path`, which SyncTarget::inspect has accepted, after control returns
    // to the event loop. Then emits libraryReady, the search bodies and, when it skipped files,
    // failed with their count.
    void open(const QString &path);
    // Forgets the folder and drops a read that has not run yet.
    void close();

    void loadNote(QString id, int requestId) override;
    void previewNote(QString id, int requestId) override;
    void loadNotebook(QString id, int requestId) override;
    void retrySearchLoad() override;
    void saveNote(QString folder, QVariantMap original, QVariantMap edits) override;
    void discardCreateDraft() override;
    bool editable(const QVariantMap &note) const override;

    // Parses one item file. Returns nothing when the content is not a valid Joplin item or its
    // ID differs from `id`, the ID in the file name.
    static std::optional<Item> parseItem(const QByteArray &content, const QString &id);

protected:
    void listFolders(RowsReady ready, Failure failure) override;
    void listNotes(RowsReady ready, Failure failure) override;
    void searchBodies(QVariantList notes) override;
    void savePreflight(const QString &folder, const QString &id, qint64 version, std::function<void()> proceed) override;

private:
    QString path;
    quint64 generation = 0;
    QHash<QString, QVariantMap> folders;
    QHash<QString, QVariantMap> notes;
    int skipped = 0;

    void load(const QString &folder);
    // Reads the item file `id` again, so an opened note shows its current content.
    std::optional<QVariantMap> readNote(const QString &id) const;
    QVariantMap forReader(QVariantMap note) const;
};
