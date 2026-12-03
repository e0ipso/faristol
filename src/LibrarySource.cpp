#include "LibrarySource.h"
#include "SearchIndex.h"
#include <QRegularExpression>

using namespace Qt::StringLiterals;

QString LibrarySource::readOnlyReason(bool locked, qint64 markup, bool trashed, bool shared)
{
    if (locked)
        return u"encrypted"_s;
    if (markup != 1 && markup != 2)
        return u"format"_s;
    if (trashed)
        return u"trash"_s;
    if (shared)
        return u"shared"_s;
    if (markup == 2)
        return u"html"_s;
    return {};
}

QVariantMap LibrarySource::searchBodyEntry(const QVariantMap &note)
{
    return {{u"body"_s, note.value(u"body"_s)}, {u"markup_language"_s, note.value(u"markup_language"_s, 1)}};
}

void LibrarySource::setIndexedStamps(std::shared_ptr<const IndexStamps> stamps)
{
    indexedStamps = std::move(stamps);
}

void LibrarySource::listLibrary(LibraryListed listed, Failure failure)
{
    listFolders(
        [this, listed, failure](QVariantList folders) {
            listNotes(
                [listed, folders](QVariantList notes) {
                    listed(folders, notes);
                },
                failure);
        },
        failure);
}

bool LibrarySource::validResourceId(const QString &id)
{
    static const QRegularExpression pattern(u"^[0-9a-fA-F]{32}$"_s);
    return pattern.match(id).hasMatch();
}

QVariantMap LibrarySource::resourceEntry(const QString &id, const QVariantMap &metadata, const QByteArray &data)
{
    auto title = metadata.value(u"title"_s).toString();
    if (title.isEmpty())
        title = metadata.value(u"filename"_s).toString();
    return {{u"id"_s, id}, {u"title"_s, title}, {u"mime"_s, metadata.value(u"mime"_s).toString()}, {u"data"_s, data}};
}

QVariantMap LibrarySource::resourceFileEntry(const QString &id, const QVariantMap &metadata, const QString &file, bool temporary)
{
    auto entry = resourceEntry(id, metadata, {});
    entry.remove(u"data"_s);
    entry.insert(u"file"_s, file);
    entry.insert(u"temporary"_s, temporary);
    return entry;
}

bool LibrarySource::readsIntoMemory(const QString &mime)
{
    return mime.startsWith(u"image/"_s);
}
