#include "NotebookMove.h"

#include <QSet>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
const auto parentKey = u"parent_id"_s;

bool canWrite(const QVariantMap &row, bool sharesEnforced)
{
    return NotebookMove::writable(row, sharesEnforced) && !row.value(u"is_shared"_s).toBool();
}
}

bool NotebookMove::live(const QVariantMap &row)
{
    return !row.isEmpty() && row.value(u"deleted_time"_s).toLongLong() == 0;
}

bool NotebookMove::writable(const QVariantMap &row, bool sharesEnforced)
{
    return live(row) && !row.value(u"encryption_applied"_s).toBool() && !row.value(u"is_locked"_s).toBool()
        && (sharesEnforced || row.value(u"share_id"_s).toString().isEmpty());
}

std::optional<NotebookMove::LiveNotebooks> NotebookMove::liveNotebooks(const LibrarySource::NotebookTree &tree)
{
    LiveNotebooks notebooks;
    for (const auto &value : tree.folders) {
        auto row = value.toMap();
        const auto id = row.value(u"id"_s).toString();
        if (!live(row))
            continue;
        if (notebooks.rows.contains(id))
            return std::nullopt;
        notebooks.children.insert(row.value(parentKey).toString(), id);
        notebooks.rows.insert(id, std::move(row));
    }
    return notebooks;
}

NotebookMove::Refusal NotebookMove::checkDestination(const LiveNotebooks &notebooks, const QString &id, const QString &destination, bool sharesEnforced)
{
    const auto target = notebooks.rows.value(destination);
    if (!destination.isEmpty() && !canWrite(target, sharesEnforced))
        return Refusal::UnwritableDestination;
    QSet<QString> ancestors;
    for (auto parent = destination; !parent.isEmpty(); parent = notebooks.rows.value(parent).value(parentKey).toString()) {
        if (parent == id)
            return Refusal::DestinationInsideNotebook;
        // The path of the destination is already a loop, so it does not reach the top level.
        if (ancestors.contains(parent))
            return Refusal::UnwritableDestination;
        ancestors.insert(parent);
    }
    if (sharesEnforced && LibrarySource::movesAcrossShares(notebooks.rows.value(id), destination, target))
        return Refusal::CrossShare;
    return Refusal::None;
}

NotebookMove::Refusal NotebookMove::checkSubtree(const LiveNotebooks &notebooks, const QVariantList &notes, const QString &id, bool sharesEnforced)
{
    QStringList pending{id};
    QSet<QString> seen;
    while (!pending.isEmpty()) {
        const auto notebook = pending.takeLast();
        if (seen.contains(notebook) || !canWrite(notebooks.rows.value(notebook), sharesEnforced))
            return Refusal::UnwritableSubtree;
        seen.insert(notebook);
        pending.append(notebooks.children.values(notebook));
    }
    for (const auto &value : notes) {
        const auto note = value.toMap();
        if (live(note) && seen.contains(note.value(parentKey).toString()) && !canWrite(note, sharesEnforced))
            return Refusal::UnwritableSubtree;
    }
    return Refusal::None;
}
