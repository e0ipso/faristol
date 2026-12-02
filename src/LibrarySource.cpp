#include "LibrarySource.h"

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
