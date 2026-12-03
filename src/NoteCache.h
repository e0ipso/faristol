#pragma once
#include <QHash>
#include <QString>
#include <QVariantMap>
#include <list>
#include <optional>

// The notes that a source read most recently, with their bodies (JOPL-0208). The library keeps
// only note metadata in memory, so an opened note is read again from its file; this cache lets
// the next open of the same note skip the read. It holds at most `maxNotes` notes and `maxBytes`
// bytes of item files, and drops the least recently used note first.
//
// Each note has a stamp of its file: the size and the modification time. A lookup with another
// stamp is a miss and drops the note, so a file that changed on disk is read again.
class NoteCache
{
public:
    struct Stamp {
        qint64 size = -1;
        qint64 modified = 0;
        bool operator==(const Stamp &other) const = default;
    };

    NoteCache(qsizetype maxNotes, qsizetype maxBytes);

    // The note `id` when its stamp is `stamp`. A hit makes it the most recently used note.
    std::optional<QVariantMap> find(const QString &id, const Stamp &stamp);
    // Adds or replaces the note `id`. A file larger than maxBytes is not kept.
    void insert(const QString &id, const Stamp &stamp, const QVariantMap &note);
    void remove(const QString &id);
    void clear();
    qsizetype count() const;
    qsizetype bytes() const;

private:
    struct Entry {
        QString id;
        Stamp stamp;
        QVariantMap note;
    };
    using Entries = std::list<Entry>;

    qsizetype maxNotes;
    qsizetype maxBytes;
    qsizetype used = 0;
    // The most recently used note first.
    Entries entries;
    QHash<QString, Entries::iterator> index;

    void erase(Entries::iterator entry);
};
