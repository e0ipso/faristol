#pragma once
#include <QString>
#include <QVariantList>
#include <functional>

// A search that a library source runs on its own service instead of in Faristol's index (JOPL-0213).
// SearchIndex routes the window's searches to it while that source's library is open, and makes
// the excerpts from the rows it returns.
class RemoteSearch
{
public:
    virtual ~RemoteSearch() = default;

    // The rows of one result page and whether more results follow.
    using PageReady = std::function<void(QVariantList rows, bool more)>;

    // Finds the results from `offset` to `offset + count` of `term` for the search channel
    // `channel`, and calls `done` with them, as rows {id, parent_id, title, body,
    // markup_language}. A note without a readable body has no `body`. A new search or a cancel on
    // the same channel drops the older ones: their `done` is never called. A failed search calls
    // `done` with no rows, and the source reports the failure as an incomplete search load.
    virtual void searchRemote(int channel, const QString &term, int offset, int count, PageReady done) = 0;
    // Drops the searches of `channel` that have not answered.
    virtual void cancelRemoteSearch(int channel) = 0;
};
