#pragma once

#include <QByteArray>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <optional>

// The Joplin item format: the text of one item, as a sync target stores it.
// docs/research/joplin-filesystem-sync.md is the format contract. Nothing here reads or writes
// files, so every library source that stores Joplin items can use it.
namespace JoplinItemCodec
{
// Joplin item types (BaseModel.ts).
constexpr int noteType = 1;
constexpr int folderType = 2;
constexpr int resourceType = 4;

// A parsed item. `fields` holds the item's properties as the reader gets them.
struct Item {
    int type = 0;
    QVariantMap fields;
};

// The parts of an item, split as BaseItem.unserialize reads them. `properties` keeps each
// property line exactly as it is in the item.
struct ItemText {
    QString title;
    QString body;
    QStringList properties;
};

// A Joplin item ID: 32 hexadecimal digits.
const QRegularExpression &itemId();

// Parses one item. Returns nothing when the content is not a valid Joplin item or its ID
// differs from `id`.
std::optional<Item> parseItem(const QByteArray &content, const QString &id);
// The item content of a new note, as Joplin's BaseItem.serialize writes it: every property a
// Joplin note has, in Joplin's order, and no final newline. `shareId` is the note's share_id: its
// notebook's on a source that writes to shares, empty otherwise.
QByteArray newNoteContent(const QString &id, const QString &folder, const QString &title, const QString &body, qint64 time, const QString &shareId);
// The item content after an edit: `content` with a new title and body, and `updated_time` and
// `user_updated_time` set to `time`. Every other byte of the property block stays the same.
// Returns nothing when `content` is not a note item.
std::optional<QByteArray> editedNoteContent(const QByteArray &content, const QString &title, const QString &body, qint64 time, const QString &parent = {});
// The item content of a new notebook, as Joplin's BaseItem.serialize writes it, with no final
// newline. An empty `parent` puts it at the top level. `shareId` is as for newNoteContent.
QByteArray newFolderContent(const QString &id, const QString &parent, const QString &title, qint64 time, const QString &shareId);
// The next `updated_time` of an item with these fields: now, but always later than the item's
// `updated_time` and `user_updated_time`, so Joplin reads the item as changed.
qint64 nextTime(const QVariantMap &fields);
// The item content of a new resource, as Joplin writes one: the title line, then every property
// a Joplin resource has, in Joplin's order, and no final newline. `shareId` is the share_id of the
// note that links the resource on a source that writes to shares, empty otherwise.
QByteArray
newResourceContent(const QString &id, const QString &title, const QString &mime, const QString &extension, qint64 size, qint64 time, const QString &shareId);

// BaseItem.unserialize: properties are read upward from the last line up to the first blank
// line. Returns the properties and sets `end` to the index of that blank line, or 0 when every
// line is a property. `complete` is false when the lines ran out before a blank line, so the
// lines may be only the end of an item. Returns nothing when a property line is not valid.
std::optional<QVariantMap> parseProperties(const QStringList &lines, qsizetype &end, bool &complete);
// Whether parsed properties are those of an item with the ID `id`.
bool validFields(const QVariantMap &fields, const QString &id);
// Joplin's time format: `YYYY-MM-DDTHH:mm:ss.SSSZ` in UTC.
QString joplinTime(qint64 time);
std::optional<ItemText> splitItem(const QByteArray &content);
// BaseItem.serialize: the title, the body when it is not empty, then the properties, with a
// blank line between them and no newline at the end.
QByteArray serializeItem(const ItemText &item);
// Replaces the value of the property `key`, or adds it above the last property, `type_`.
void setItemProperty(QStringList &properties, const QString &key, const QString &value);
// A title is one line in the item.
bool validTitle(const QString &title);
}
