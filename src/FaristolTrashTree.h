#pragma once

#include "LibrarySource.h"
#include <QHash>
#include <QMap>

// A current backend snapshot, including explicitly trashed rows. Identity prefixes
// keep note and notebook IDs distinct when evaluating mixed subtrees.
class FaristolTrashTree
{
public:
    using Status = LibrarySource::WriteStatus;
    using Step = LibrarySource::TrashStep;
    explicit FaristolTrashTree(const LibrarySource::NotebookTree &tree);

    static QString key(bool notebook, const QString &id);
    static bool notebook(const QString &key);
    static QString id(const QString &key);
    static bool trashed(const QVariantMap &row);
    // Faristol may write the row. A row in a share (a non-empty share_id) is writable only when
    // `sharesEnforced` (LibrarySource::Capabilities::sourceEnforcesShares).
    static bool writable(const QVariantMap &row, bool sharesEnforced);
    bool valid() const;
    QVariantMap item(const QString &key) const;
    QStringList path(QString folder) const;
    QStringList itemPath(const QString &key) const;
    bool visible(const QString &root, const QString &key) const;
    bool livePath(const QString &folder) const;
    QVariantMap projectParent(const QString &root, const QString &parent) const;
    QStringList trashItems(const QString &root) const;
    QStringList liveSubtree(const QString &start, const QSet<QString> &inProgress = {}) const;
    QStringList restoreSubtree(const QString &start, const QVariantMap &batch, QMap<QString, qint64> &missing) const;
    Status restoreDestination(const QString &root, const QString &item, const QString &destination, bool explicitParent, bool sharesEnforced) const;
    bool validRestore(const QList<Step> &steps) const;

    static QVariantMap encode(const Step &step);
    static Step decode(const QVariantMap &step);

private:
    QHash<QString, QVariantMap> rows;
    QMultiHash<QString, QString> children;
    bool unique = true;
};
