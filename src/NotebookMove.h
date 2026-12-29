#pragma once

#include "LibrarySource.h"
#include <QHash>
#include <optional>

// The rules for a notebook move that depend only on the library. The API and the desktop both use
// them on a fresh LibrarySource::NotebookTree. FaristolApiAccess adds the checks of a client's grant.
namespace NotebookMove
{
enum class Refusal {
    None,
    UnwritableDestination,
    DestinationInsideNotebook,
    CrossShare,
    UnwritableSubtree,
};

bool live(const QVariantMap &row);
// Faristol may write the live row. A row in a share (a non-empty share_id) is writable only when
// `sharesEnforced` (LibrarySource::Capabilities::sourceEnforcesShares). Unlike
// FaristolTrashTree::writable, this accepts HTML notes and conflict copies. The two checks below
// also refuse a row with is_shared.
bool writable(const QVariantMap &row, bool sharesEnforced);

// The notebooks of a tree that are not in the trash.
struct LiveNotebooks {
    QHash<QString, QVariantMap> rows;
    QMultiHash<QString, QString> children;
};
// nullopt when two live notebooks have the same ID.
std::optional<LiveNotebooks> liveNotebooks(const LibrarySource::NotebookTree &tree);

// Whether the notebook `id` can move into `destination`. An empty destination is the top level. The
// caller checks that the notebook and the path of the destination are live.
Refusal checkDestination(const LiveNotebooks &notebooks, const QString &id, const QString &destination, bool sharesEnforced);
// Whether Faristol may write the notebook `id` and every live notebook and note inside it. `notes`
// is NotebookTree::notes of the same tree.
Refusal checkSubtree(const LiveNotebooks &notebooks, const QVariantList &notes, const QString &id, bool sharesEnforced);
}
