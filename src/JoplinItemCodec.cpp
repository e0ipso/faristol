#include "JoplinItemCodec.h"

#include <QDateTime>
#include <QTimeZone>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace JoplinItemCodec
{
namespace
{
// Joplin writes these properties as `YYYY-MM-DDTHH:mm:ss.SSSZ`, and 0 as an empty value.
const QStringList timeFields{u"created_time"_s, u"updated_time"_s, u"sync_time"_s, u"user_created_time"_s, u"user_updated_time"_s};
// Whole-number properties that Faristol reads. Joplin writes null as an empty value.
const QStringList integerFields{u"type_"_s,
                                u"deleted_time"_s,
                                u"is_conflict"_s,
                                u"encryption_applied"_s,
                                u"is_locked"_s,
                                u"markup_language"_s,
                                u"is_todo"_s,
                                u"todo_completed"_s,
                                u"todo_due"_s,
                                u"is_shared"_s};

// Reverses Joplin's escaping of a property value, in the order BaseItem.unserialize_format uses.
QString unescapeValue(QString value)
{
    value.replace(u"\\n"_s, u"\n"_s);
    value.replace(u"\\r"_s, u"\r"_s);
    value.replace(u"\\\n"_s, u"\\n"_s);
    value.replace(u"\\\r"_s, u"\\r"_s);
    return value;
}

std::optional<qint64> integerValue(const QString &value)
{
    if (value.isEmpty())
        return 0;
    bool number = false;
    const auto result = value.toLongLong(&number);
    return number ? std::optional(result) : std::nullopt;
}

std::optional<qint64> timeValue(const QString &value)
{
    if (value.isEmpty())
        return 0;
    const auto time = QDateTime::fromString(value, Qt::ISODateWithMs);
    return time.isValid() ? std::optional(time.toMSecsSinceEpoch()) : std::nullopt;
}
}

const QRegularExpression &itemId()
{
    static const QRegularExpression pattern(u"^[0-9a-fA-F]{32}$"_s);
    return pattern;
}

// Joplin's time format: `YYYY-MM-DDTHH:mm:ss.SSSZ` in UTC.
QString joplinTime(qint64 time)
{
    return QDateTime::fromMSecsSinceEpoch(time, QTimeZone::UTC).toString(Qt::ISODateWithMs);
}

std::optional<ItemText> splitItem(const QByteArray &content)
{
    const auto lines = QString::fromUtf8(content).split(u'\n');
    qsizetype start = lines.size();
    while (start > 0 && !lines.at(start - 1).trimmed().isEmpty())
        --start;
    // `start - 1` is the blank line above the properties. A note without a title line above it
    // is not one that Faristol writes.
    const auto blank = start - 1;
    if (blank < 1 || start == lines.size())
        return std::nullopt;
    return ItemText{lines.at(0), blank > 2 ? lines.mid(2, blank - 2).join(u'\n') : QString(), lines.mid(start)};
}

// BaseItem.serialize: the title, the body when it is not empty, then the properties, with a
// blank line between them and no newline at the end.
QByteArray serializeItem(const ItemText &item)
{
    QStringList parts{item.title};
    if (!item.body.isEmpty())
        parts.append(item.body);
    parts.append(item.properties.join(u'\n'));
    return parts.join(u"\n\n"_s).toUtf8();
}

// Replaces the value of the property `key`, or adds it above the last property, `type_`.
void setItemProperty(QStringList &properties, const QString &key, const QString &value)
{
    const auto line = key + u": "_s + value;
    for (auto &property : properties) {
        if (property.left(property.indexOf(u':')).trimmed() == key) {
            property = line;
            return;
        }
    }
    properties.insert(std::max<qsizetype>(properties.size() - 1, 0), line);
}

// A title is one line in the item file.
bool validTitle(const QString &title)
{
    return !title.contains(u'\n') && !title.contains(u'\r');
}

// BaseItem.unserialize: properties are read upward from the last line up to the first blank
// line. Returns the properties and sets `end` to the index of that blank line, or 0 when every
// line is a property. `complete` is false when the lines ran out before a blank line, so the
// lines may be only the end of a file. Returns nothing when a property line is not valid.
std::optional<QVariantMap> parseProperties(const QStringList &lines, qsizetype &end, bool &complete)
{
    QVariantMap fields;
    end = lines.size();
    complete = false;
    while (end > 0) {
        const auto line = lines.at(end - 1).trimmed();
        --end;
        if (line.isEmpty()) {
            complete = true;
            break;
        }
        const auto colon = line.indexOf(u':');
        if (colon < 0)
            return std::nullopt;
        const auto key = line.left(colon).trimmed();
        const auto raw = line.mid(colon + 1).trimmed();
        if (timeFields.contains(key)) {
            const auto time = timeValue(raw);
            if (!time)
                return std::nullopt;
            fields.insert(key, *time);
        } else if (integerFields.contains(key)) {
            const auto number = integerValue(raw);
            if (!number)
                return std::nullopt;
            fields.insert(key, *number);
        } else {
            fields.insert(key, unescapeValue(raw));
        }
    }
    return fields;
}

bool validFields(const QVariantMap &fields, const QString &id)
{
    return fields.contains(u"type_"_s) && fields.value(u"id"_s).toString() == id && itemId().match(id).hasMatch();
}

std::optional<Item> parseItem(const QByteArray &content, const QString &id)
{
    // The first line above the properties is the title, the next line is skipped, and the rest
    // is the body of a note.
    const auto lines = QString::fromUtf8(content).split(u'\n');
    qsizetype end = 0;
    bool complete = false;
    auto fields = parseProperties(lines, end, complete);
    if (!fields || !validFields(*fields, id))
        return std::nullopt;

    Item item;
    item.type = fields->value(u"type_"_s).toInt();
    if (end > 0)
        fields->insert(u"title"_s, lines.at(0));
    else
        fields->insert(u"title"_s, QString());
    if (item.type == noteType)
        fields->insert(u"body"_s, end > 2 ? lines.mid(2, end - 2).join(u'\n') : QString());
    item.fields = std::move(*fields);
    return item;
}

QByteArray newNoteContent(const QString &id, const QString &folder, const QString &title, const QString &body, qint64 time, const QString &shareId)
{
    // The properties of a note that Joplin Desktop 3.7.24 wrote, in its order. Joplin writes an
    // empty value as `key: `.
    const auto stamp = joplinTime(time);
    const QList<std::pair<QString, QString>> values{
        {u"id"_s, id},
        {u"parent_id"_s, folder},
        {u"created_time"_s, stamp},
        {u"updated_time"_s, stamp},
        {u"is_conflict"_s, u"0"_s},
        {u"latitude"_s, u"0.00000000"_s},
        {u"longitude"_s, u"0.00000000"_s},
        {u"altitude"_s, u"0.0000"_s},
        {u"author"_s, {}},
        {u"source_url"_s, {}},
        {u"is_todo"_s, u"0"_s},
        {u"todo_due"_s, u"0"_s},
        {u"todo_completed"_s, u"0"_s},
        {u"source"_s, u"faristol"_s},
        {u"source_application"_s, u"com.canpicasoft.faristol"_s},
        {u"application_data"_s, {}},
        {u"order"_s, QString::number(time)},
        {u"user_created_time"_s, stamp},
        {u"user_updated_time"_s, stamp},
        {u"encryption_cipher_text"_s, {}},
        {u"encryption_applied"_s, u"0"_s},
        {u"markup_language"_s, u"1"_s},
        {u"is_shared"_s, u"0"_s},
        {u"share_id"_s, shareId},
        {u"conflict_original_id"_s, {}},
        {u"master_key_id"_s, {}},
        {u"user_data"_s, {}},
        {u"deleted_time"_s, u"0"_s},
        {u"is_locked"_s, u"0"_s},
        {u"extracted_resource_ids"_s, {}},
        {u"type_"_s, QString::number(noteType)},
    };
    ItemText item{title, body, {}};
    for (const auto &[key, value] : values)
        item.properties.append(key + u": "_s + value);
    return serializeItem(item);
}

QByteArray newFolderContent(const QString &id, const QString &parent, const QString &title, qint64 time, const QString &shareId)
{
    const auto stamp = joplinTime(time);
    return serializeItem({title,
                          {},
                          {u"id: "_s + id,
                           u"created_time: "_s + stamp,
                           u"updated_time: "_s + stamp,
                           u"user_created_time: "_s + stamp,
                           u"user_updated_time: "_s + stamp,
                           u"encryption_cipher_text: "_s,
                           u"encryption_applied: 0"_s,
                           u"parent_id: "_s + parent,
                           u"is_shared: 0"_s,
                           u"share_id: "_s + shareId,
                           u"master_key_id: "_s,
                           u"icon: "_s,
                           u"user_data: "_s,
                           u"deleted_time: 0"_s,
                           u"type_: 2"_s}});
}

qint64 nextTime(const QVariantMap &fields)
{
    const auto previous = std::max(fields.value(u"updated_time"_s).toLongLong(), fields.value(u"user_updated_time"_s).toLongLong());
    return std::max(QDateTime::currentMSecsSinceEpoch(), previous + 1);
}

QByteArray
newResourceContent(const QString &id, const QString &title, const QString &mime, const QString &extension, qint64 size, qint64 time, const QString &shareId)
{
    // The properties of a resource that Joplin Desktop 3.7.24 wrote, in its order
    // (docs/research/joplin-filesystem-sync.md). Values are those of a new resource.
    const auto stamp = joplinTime(time);
    const QList<std::pair<QString, QString>> values{
        {u"id"_s, id},
        {u"mime"_s, mime},
        {u"filename"_s, {}},
        {u"created_time"_s, stamp},
        {u"updated_time"_s, stamp},
        {u"user_created_time"_s, stamp},
        {u"user_updated_time"_s, stamp},
        {u"file_extension"_s, extension},
        {u"encryption_cipher_text"_s, {}},
        {u"encryption_applied"_s, u"0"_s},
        {u"encryption_blob_encrypted"_s, u"0"_s},
        {u"size"_s, QString::number(size)},
        {u"is_shared"_s, u"0"_s},
        {u"share_id"_s, shareId},
        {u"master_key_id"_s, {}},
        {u"user_data"_s, {}},
        {u"blob_updated_time"_s, QString::number(time)},
        {u"ocr_text"_s, {}},
        {u"ocr_details"_s, {}},
        {u"ocr_status"_s, u"0"_s},
        {u"ocr_error"_s, {}},
        {u"ocr_driver_id"_s, u"1"_s},
        {u"is_locked"_s, u"0"_s},
        {u"type_"_s, QString::number(resourceType)},
    };
    // The title is one line of the file.
    auto line = title;
    line.replace(u'\r', u' ').replace(u'\n', u' ');
    ItemText item{line, {}, {}};
    for (const auto &[key, value] : values)
        item.properties.append(key + u": "_s + value);
    return serializeItem(item);
}

std::optional<QByteArray> editedNoteContent(const QByteArray &content, const QString &title, const QString &body, qint64 time, const QString &parent)
{
    auto item = splitItem(content);
    if (!item || !validTitle(title))
        return std::nullopt;
    item->title = title;
    item->body = body;
    if (!parent.isEmpty())
        setItemProperty(item->properties, u"parent_id"_s, parent);
    setItemProperty(item->properties, u"updated_time"_s, joplinTime(time));
    setItemProperty(item->properties, u"user_updated_time"_s, joplinTime(time));
    return serializeItem(*item);
}
}
