#include "LibrarySource.h"

using namespace Qt::StringLiterals;

QVariantMap LibrarySource::searchBodyEntry(const QVariantMap &note)
{
    return {{u"body"_s, note.value(u"body"_s)}, {u"markup_language"_s, note.value(u"markup_language"_s, 1)}};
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
