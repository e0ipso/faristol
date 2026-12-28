#include "FaristolTrashTree.h"
#include <QSet>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
const auto parentKey = u"parent_id"_s;
const auto idKey = u"id"_s;
const auto deletedKey = u"deleted_time"_s;
}

FaristolTrashTree::FaristolTrashTree(const LibrarySource::NotebookTree &tree)
{
    const auto add = [this](const QVariantList &items, bool folder) {
        for (const auto &value : items) {
            const auto row = value.toMap();
            const auto itemId = row.value(idKey).toString();
            const auto itemKey = key(folder, itemId);
            if (!LibrarySource::validResourceId(itemId) || !row.contains(parentKey) || rows.contains(itemKey)) {
                unique = false;
                continue;
            }
            rows.insert(itemKey, row);
            children.insert(row.value(parentKey).toString(), itemKey);
        }
    };
    add(tree.folders, true);
    add(tree.notes, false);
}

QString FaristolTrashTree::key(bool notebook, const QString &id)
{
    return (notebook ? u'f' : u'n') + id;
}

bool FaristolTrashTree::notebook(const QString &key)
{
    return key.startsWith(u'f');
}

QString FaristolTrashTree::id(const QString &key)
{
    return key.sliced(1);
}

bool FaristolTrashTree::trashed(const QVariantMap &row)
{
    return row.value(deletedKey).toLongLong() != 0;
}

bool FaristolTrashTree::writable(const QVariantMap &row, bool sharesEnforced)
{
    return !row.isEmpty() && !row.value(u"encryption_applied"_s).toBool() && !row.value(u"is_locked"_s).toBool() && !row.value(u"is_shared"_s).toBool()
        && (sharesEnforced || row.value(u"share_id"_s).toString().isEmpty()) && !row.value(u"is_conflict"_s).toBool()
        && row.value(u"markup_language"_s, 1).toInt() == 1;
}

bool FaristolTrashTree::valid() const
{
    return unique;
}

QVariantMap FaristolTrashTree::item(const QString &key) const
{
    return rows.value(key);
}

QStringList FaristolTrashTree::path(QString folder) const
{
    QStringList path;
    QSet<QString> seen;
    while (!folder.isEmpty() && rows.contains(key(true, folder))) {
        if (seen.contains(folder))
            return {};
        seen.insert(folder);
        path.prepend(folder);
        folder = item(key(true, folder)).value(parentKey).toString();
    }
    return path;
}

QStringList FaristolTrashTree::itemPath(const QString &itemKey) const
{
    return path(notebook(itemKey) ? id(itemKey) : item(itemKey).value(parentKey).toString());
}

bool FaristolTrashTree::visible(const QString &root, const QString &itemKey) const
{
    return rows.contains(itemKey) && (root.isEmpty() || itemPath(itemKey).contains(root));
}

bool FaristolTrashTree::livePath(const QString &folder) const
{
    const auto parents = path(folder);
    if (parents.isEmpty() || !item(key(true, parents.constFirst())).value(parentKey).toString().isEmpty())
        return false;
    return std::none_of(parents.begin(), parents.end(), [this](const QString &parent) {
        return trashed(item(key(true, parent)));
    });
}

QVariantMap FaristolTrashTree::projectParent(const QString &root, const QString &parent) const
{
    auto parents = path(parent);
    if (!root.isEmpty()) {
        const auto first = parents.indexOf(root);
        parents = first < 0 ? QStringList() : parents.sliced(first);
    }
    QVariantList entries;
    for (const auto &id : parents)
        entries.append(QVariantMap{{idKey, id}, {u"title"_s, item(key(true, id)).value(u"title"_s)}});
    const bool complete = parent.isEmpty() || (!parents.isEmpty() && item(key(true, parents.constFirst())).value(parentKey).toString().isEmpty());
    return {{u"parent"_s, entries.isEmpty() ? QString() : parent}, {u"path"_s, QVariantMap{{u"entries"_s, entries}, {u"complete"_s, complete}}}};
}

QStringList FaristolTrashTree::trashItems(const QString &root) const
{
    QStringList items;
    for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
        if (trashed(it.value()) && visible(root, it.key()))
            items.append(it.key());
    }
    return items;
}

QStringList FaristolTrashTree::liveSubtree(const QString &start, const QSet<QString> &inProgress) const
{
    QStringList items{start};
    QSet<QString> seen{start};
    for (qsizetype i = 0; i < items.size(); ++i) {
        const auto parent = items.at(i);
        if (!notebook(parent))
            continue;
        for (const auto &child : children.values(id(parent))) {
            if (seen.contains(child) || (trashed(item(child)) && !inProgress.contains(child)))
                continue;
            seen.insert(child);
            items.append(child);
        }
    }
    return items;
}

QStringList FaristolTrashTree::restoreSubtree(const QString &start, const QVariantMap &batch, QMap<QString, qint64> &missing) const
{
    QMultiHash<QString, QString> originalChildren;
    for (auto it = batch.cbegin(); it != batch.cend(); ++it)
        originalChildren.insert(it->toMap().value(u"parent"_s).toString(), it.key());
    QStringList pending{start};
    QStringList items{start};
    QSet<QString> seen{start};
    for (qsizetype i = 0; i < pending.size(); ++i) {
        const auto parent = pending.at(i);
        if (!notebook(parent))
            continue;
        for (const auto &child : originalChildren.values(id(parent))) {
            if (seen.contains(child))
                continue;
            seen.insert(child);
            pending.append(child);
            const auto stamp = batch.value(child).toMap().value(u"stamp"_s).toLongLong();
            const auto row = item(child);
            if (row.isEmpty())
                missing.insert(child, stamp);
            else if (stamp > 0 && row.value(deletedKey).toLongLong() == stamp)
                items.append(child);
        }
    }
    return items;
}

FaristolTrashTree::Status
FaristolTrashTree::restoreDestination(const QString &root, const QString &itemKey, const QString &destination, bool explicitParent, bool sharesEnforced) const
{
    // A restore to the original parent keeps the item's share. Another parent must be in the same
    // share. A source without `sharesEnforced` refuses every shared item already.
    const auto otherShare = explicitParent ? Status::ReadOnly : Status::RestoreParentUnavailable;
    if (destination.isEmpty()) {
        if (!notebook(itemKey))
            return Status::RestoreParentUnavailable;
        if (!root.isEmpty())
            return explicitParent ? Status::PermissionDenied : Status::RestoreParentUnavailable;
        return sharesEnforced && LibrarySource::movesAcrossShares(item(itemKey), destination, {}) ? otherShare : Status::Confirmed;
    }
    const auto target = key(true, destination);
    if (!visible(root, target))
        return Status::RestoreParentUnavailable;
    if (notebook(itemKey) && path(destination).contains(id(itemKey)))
        return Status::InvalidParent;
    if (!livePath(destination))
        return Status::RestoreParentUnavailable;
    if (!writable(item(target), sharesEnforced) || (notebook(itemKey) && id(itemKey) == root && destination != item(itemKey).value(parentKey).toString()))
        return explicitParent ? Status::PermissionDenied : Status::RestoreParentUnavailable;
    if (sharesEnforced && LibrarySource::movesAcrossShares(item(itemKey), destination, item(target)))
        return otherShare;
    return Status::Confirmed;
}

bool FaristolTrashTree::validRestore(const QList<Step> &steps) const
{
    auto projected = *this;
    for (const auto &step : steps) {
        auto &row = projected.rows[key(step.notebook, step.id)];
        row.insert(parentKey, step.parent);
        row.insert(deletedKey, 0);
    }
    for (const auto &step : steps) {
        if (step.parent.isEmpty() ? !step.notebook : !projected.livePath(step.parent))
            return false;
        if (&step != &steps.constFirst() && !projected.itemPath(key(step.notebook, step.id)).contains(steps.constFirst().id))
            return false;
    }
    return true;
}

QVariantMap FaristolTrashTree::encode(const Step &step)
{
    return {{u"notebook"_s, step.notebook},
            {idKey, step.id},
            {u"originalParent"_s, step.originalParent},
            {u"parent"_s, step.parent},
            {u"deletedTime"_s, step.deletedTime},
            {u"updatedTime"_s, step.updatedTime},
            {u"previousTime"_s, step.previousTime},
            {u"before"_s, step.before},
            {u"after"_s, step.after}};
}

FaristolTrashTree::Step FaristolTrashTree::decode(const QVariantMap &step)
{
    return {step.value(u"notebook"_s).toBool(),
            step.value(idKey).toString(),
            step.value(u"originalParent"_s).toString(),
            step.value(u"parent"_s).toString(),
            step.value(u"deletedTime"_s).toLongLong(),
            step.value(u"updatedTime"_s).toLongLong(),
            step.value(u"previousTime"_s).toLongLong(),
            step.value(u"before"_s).toByteArray(),
            step.value(u"after"_s).toByteArray(),
            {}};
}
