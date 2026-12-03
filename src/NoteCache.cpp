#include "NoteCache.h"

NoteCache::NoteCache(qsizetype maxNotes, qsizetype maxBytes)
    : maxNotes(maxNotes)
    , maxBytes(maxBytes)
{
}

std::optional<QVariantMap> NoteCache::find(const QString &id, const Stamp &stamp)
{
    const auto found = index.constFind(id);
    if (found == index.cend())
        return std::nullopt;
    const auto entry = *found;
    if (entry->stamp != stamp) {
        erase(entry);
        return std::nullopt;
    }
    entries.splice(entries.begin(), entries, entry);
    return entry->note;
}

void NoteCache::insert(const QString &id, const Stamp &stamp, const QVariantMap &note)
{
    remove(id);
    if (stamp.size < 0 || stamp.size > maxBytes || maxNotes < 1)
        return;
    entries.push_front({id, stamp, note});
    index.insert(id, entries.begin());
    used += stamp.size;
    while (entries.size() > size_t(maxNotes) || used > maxBytes)
        erase(std::prev(entries.end()));
}

void NoteCache::remove(const QString &id)
{
    const auto found = index.constFind(id);
    if (found != index.cend())
        erase(*found);
}

void NoteCache::clear()
{
    entries.clear();
    index.clear();
    used = 0;
}

qsizetype NoteCache::count() const
{
    return index.size();
}

qsizetype NoteCache::bytes() const
{
    return used;
}

void NoteCache::erase(Entries::iterator entry)
{
    used -= entry->stamp.size;
    index.remove(entry->id);
    entries.erase(entry);
}
