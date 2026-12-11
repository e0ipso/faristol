#include "FaristolMcpTools.h"
#include "LibrarySource.h"
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>
#include <array>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
using Operation = FaristolMcpOperation;
using Grant = FaristolMcpGrant;

constexpr int maxPageSize = 100;
constexpr int maxQueryLength = 256;
constexpr int cursorLength = 87;
constexpr FaristolMcpTool tools[] = {
    {Operation::Notebooks, "list_notebooks", "List the top-level notebooks visible within the library grant.", nullptr, Grant::None, false, true},
    {Operation::Contents, "list_notebook_contents", "List the immediate child notebooks and notes in a notebook.", "notebookId", Grant::None, false, true},
    {Operation::Note, "read_note", "Read a note's body, revision and scoped notebook path by stable ID.", "noteId", Grant::None, false, true},
    {Operation::Notebook, "read_notebook", "Read a notebook, its revision and its scoped path by stable ID.", "notebookId", Grant::None, false, true},
    {Operation::Search, "search_library", "Search visible titles and readable note bodies for a literal phrase.", nullptr, Grant::None, false, true},
    {Operation::ListAttachments, "list_attachments", "List the attachments that a note links.", "noteId", Grant::None, false, true},
    {Operation::ReadAttachment,
     "read_attachment",
     "Read an attachment that a note links. A PNG, JPEG, GIF or WebP image of 1 MiB or less comes back as image content. For other files, the "
     "result has a single-use download URL and ticket.",
     "noteId",
     Grant::None,
     false,
     true},
    {Operation::CreateNote, "create_note", "Create a note in a notebook within the library grant.", nullptr, Grant::Notes, false, false},
    {Operation::UpdateNote,
     "update_note",
     "Change the title, the body or both of a note. Send at least one of title and body. Get the revision from read_note.",
     "noteId",
     Grant::Notes,
     false,
     true},
    {Operation::MoveNote,
     "move_note",
     "Move a note to a different notebook within the library grant. Get the revision from read_note.",
     "noteId",
     Grant::Notes,
     false,
     true},
    {Operation::TrashNote, "trash_note", "Move a note to the trash. Get the revision from read_note.", "noteId", Grant::Notes, true, true},
    {Operation::CreateAttachmentUpload,
     "create_attachment_upload",
     "Get a single-use URL and ticket to upload one file and link it from a note. Send the file bytes with PUT to the URL, with the ticket in "
     "the ticket header. Get the revision from read_note.",
     "noteId",
     Grant::Notes,
     false,
     false},
    {Operation::UnlinkAttachment,
     "unlink_attachment",
     "Remove the links to an attachment from a note. Other notes keep their links, and the file stays in the library. Get the revision from "
     "read_note.",
     "noteId",
     Grant::Notes,
     true,
     true},
    {Operation::CreateNotebook,
     "create_notebook",
     "Create a notebook in a parent notebook within the library grant. A null parentId creates a top-level notebook.",
     nullptr,
     Grant::Notebooks,
     false,
     false},
    {Operation::RenameNotebook,
     "rename_notebook",
     "Change the title of a notebook. Get the revision from read_notebook.",
     "notebookId",
     Grant::Notebooks,
     false,
     true},
    {Operation::MoveNotebook,
     "move_notebook",
     "Move a notebook into a different parent notebook within the library grant. A null parentId moves it to the top level. Get the revision from "
     "read_notebook.",
     "notebookId",
     Grant::Notebooks,
     false,
     true},
    {Operation::TrashNotebook,
     "trash_notebook",
     "Move a notebook and all of its contents to the trash. Get the revision from read_notebook.",
     "notebookId",
     Grant::Notebooks,
     true,
     true},
};

const auto idKey = u"id"_s;
const auto itemKey = u"item"_s;
const auto typeKey = u"type"_s;
const auto limitKey = u"limit"_s;
const auto queryKey = u"query"_s;
const auto fieldKey = u"field"_s;
const auto cursorKey = u"cursor"_s;
const auto titleKey = u"title"_s;
const auto itemsKey = u"items"_s;
const auto bodyKey = u"body"_s;
const auto kindKey = u"kind"_s;
const auto pathKey = u"path"_s;
const auto parentIdKey = u"parentId"_s;
const auto notebookIdKey = u"notebookId"_s;
const auto notebookPathKey = u"notebookPath"_s;
const auto updatedKey = u"updatedAt"_s;
const auto matchedFieldsKey = u"matchedFields"_s;
const auto excerptKey = u"excerpt"_s;
const auto revisionKey = u"revision"_s;
const auto idempotencyKeyKey = u"idempotencyKey"_s;
const auto descriptionKey = u"description"_s;
const auto patternKey = u"pattern"_s;
const auto resourceIdKey = u"resourceId"_s;
const auto filenameKey = u"filename"_s;
const auto mediaTypeKey = u"mediaType"_s;
const auto sizeKey = u"size"_s;

const auto idPattern = u"^[a-f0-9]{32}$"_s;
const auto revisionPattern = uR"(^"[A-Za-z0-9_-]+"$)"_s;
const auto keyPattern = u"^[A-Za-z0-9._~-]{1,128}$"_s;
// No control characters, so the name fits on one line of the note.
const auto filenamePattern = u"^[^\\u0000-\\u001f\\u007f]+$"_s;
// The media types that a REST upload accepts, with printable ASCII parameters only.
const auto mediaTypePattern = uR"(^[!#$%&'*+.^_`|~0-9A-Za-z-]+/[!#$%&'*+.^_`|~0-9A-Za-z-]+( *;[ -~]*)?$)"_s;
const QRegularExpression stableId(u"\\A[a-f0-9]{32}\\z"_s);
const QRegularExpression revisionValue(uR"(\A"[A-Za-z0-9_-]+"\z)"_s);
const QRegularExpression keyValue(u"\\A[A-Za-z0-9._~-]{1,128}\\z"_s);
const QRegularExpression mediaTypeValue(uR"(\A[!#$%&'*+.^_`|~0-9A-Za-z-]+/[!#$%&'*+.^_`|~0-9A-Za-z-]+(?: *;[ -~]*)?\z)"_s);
const QJsonArray searchFields{u"all"_s, u"notebookTitle"_s, u"noteTitle"_s, u"noteBody"_s};

// A write argument that goes into the REST request body under the same name.
enum class FieldKind {
    NoteTitle,
    NotebookTitle,
    Body,
    Destination, // A notebook ID.
    Parent, // A notebook ID, or null for the top level.
};

struct FieldArgument {
    QString key;
    FieldKind kind;
    bool required;
};

QList<FieldArgument> fieldArguments(Operation operation)
{
    switch (operation) {
    case Operation::CreateNote:
        return {{titleKey, FieldKind::NoteTitle, true}, {notebookIdKey, FieldKind::Destination, true}, {bodyKey, FieldKind::Body, true}};
    case Operation::UpdateNote:
        return {{titleKey, FieldKind::NoteTitle, false}, {bodyKey, FieldKind::Body, false}};
    case Operation::MoveNote:
        return {{notebookIdKey, FieldKind::Destination, true}};
    case Operation::CreateNotebook:
        return {{titleKey, FieldKind::NotebookTitle, true}, {parentIdKey, FieldKind::Parent, true}};
    case Operation::RenameNotebook:
        return {{titleKey, FieldKind::NotebookTitle, true}};
    case Operation::MoveNotebook:
        return {{parentIdKey, FieldKind::Parent, true}};
    default:
        return {};
    }
}

bool conditional(const FaristolMcpTool &tool)
{
    return tool.writes() && tool.idArgument;
}

QJsonObject objectSchema(const QJsonObject &properties, const QJsonArray &required = {})
{
    return {{typeKey, u"object"_s}, {u"properties"_s, properties}, {u"required"_s, required}, {u"additionalProperties"_s, false}};
}

QJsonObject arraySchema(const QJsonObject &items)
{
    return {{typeKey, u"array"_s}, {itemsKey, items}};
}

QJsonObject idSchema()
{
    return {{typeKey, u"string"_s}, {patternKey, idPattern}};
}

QJsonObject nullableIdSchema()
{
    return {{u"anyOf"_s, QJsonArray{idSchema(), QJsonObject{{typeKey, u"null"_s}}}}};
}

QJsonObject cursorSchema()
{
    return {{typeKey, u"string"_s}, {u"minLength"_s, cursorLength}, {u"maxLength"_s, cursorLength}};
}

QJsonObject fieldSchema(FieldKind kind)
{
    const QJsonObject title{{typeKey, u"string"_s}, {patternKey, u"^[^\\r\\n]*$"_s}};
    switch (kind) {
    case FieldKind::NoteTitle:
        return title;
    case FieldKind::NotebookTitle: {
        auto notebookTitle = title;
        notebookTitle.insert(u"minLength"_s, 1);
        return notebookTitle;
    }
    case FieldKind::Body:
        return {{typeKey, u"string"_s}};
    case FieldKind::Destination:
        return idSchema();
    case FieldKind::Parent:
        return nullableIdSchema();
    }
    Q_UNREACHABLE();
}

bool validField(FieldKind kind, const QJsonValue &value)
{
    switch (kind) {
    case FieldKind::NoteTitle:
    case FieldKind::NotebookTitle:
    case FieldKind::Body:
        return value.isString();
    case FieldKind::Destination:
        return value.isString() && stableId.match(value.toString()).hasMatch();
    case FieldKind::Parent:
        return value.isNull() || (value.isString() && stableId.match(value.toString()).hasMatch());
    }
    Q_UNREACHABLE();
}

// A required attachment argument that goes into its own FaristolMcpRequest member.
enum class AttachmentKind {
    Resource, // A resource ID.
    Filename,
    MediaType,
    Size, // Bytes.
};

struct AttachmentArgument {
    QString key;
    AttachmentKind kind;
};

QList<AttachmentArgument> attachmentArguments(Operation operation)
{
    switch (operation) {
    case Operation::ReadAttachment:
    case Operation::UnlinkAttachment:
        return {{resourceIdKey, AttachmentKind::Resource}};
    case Operation::CreateAttachmentUpload:
        return {{filenameKey, AttachmentKind::Filename}, {mediaTypeKey, AttachmentKind::MediaType}, {sizeKey, AttachmentKind::Size}};
    default:
        return {};
    }
}

QJsonObject attachmentSchema(AttachmentKind kind)
{
    const auto text = [](const QString &pattern, const QString &description) {
        return QJsonObject{{typeKey, u"string"_s}, {patternKey, pattern}, {descriptionKey, description}};
    };
    switch (kind) {
    case AttachmentKind::Resource:
        return idSchema();
    case AttachmentKind::Filename:
        return text(filenamePattern, u"The file name, for example report.pdf. The note shows it as the link text."_s);
    case AttachmentKind::MediaType:
        return text(mediaTypePattern, u"The media type of the file, for example application/pdf."_s);
    case AttachmentKind::Size:
        return {{typeKey, u"integer"_s},
                {u"minimum"_s, 1},
                {u"maximum"_s, LibrarySource::maxResourceSize},
                {descriptionKey, u"The maximum size of the upload body in bytes. The upload refuses a larger body."_s}};
    }
    Q_UNREACHABLE();
}

// Puts a valid value into its request member. Returns false for an invalid or absent value.
bool takeAttachmentArgument(AttachmentKind kind, const QJsonValue &value, FaristolMcpRequest &request)
{
    const auto text = value.toString();
    switch (kind) {
    case AttachmentKind::Resource:
        request.resourceId = text;
        return value.isString() && stableId.match(text).hasMatch();
    case AttachmentKind::Filename:
        request.filename = text;
        // The rule of the REST upload core, so a ticket never names a file that the upload refuses.
        return value.isString() && LibrarySource::validAttachmentFilename(text);
    case AttachmentKind::MediaType:
        request.mediaType = text;
        return value.isString() && mediaTypeValue.match(text).hasMatch();
    case AttachmentKind::Size: {
        // toInteger gives 0 for a fraction and for a number outside qint64. The tool refuses a size over
        // maxResourceSize with the REST size-limit code.
        request.size = value.toInteger(0);
        return request.size > 0;
    }
    }
    Q_UNREACHABLE();
}

QJsonObject inputSchema(const FaristolMcpTool &tool)
{
    QJsonObject properties;
    QJsonArray required;
    if (tool.idArgument) {
        const auto key = QString::fromLatin1(tool.idArgument);
        properties.insert(key, idSchema());
        required.append(key);
    }
    if (conditional(tool)) {
        properties.insert(revisionKey,
                          QJsonObject{{typeKey, u"string"_s},
                                      {patternKey, revisionPattern},
                                      {descriptionKey, u"The current revision from read_note or read_notebook, quotes included."_s}});
        required.append(revisionKey);
    }
    for (const auto &field : fieldArguments(tool.operation)) {
        properties.insert(field.key, fieldSchema(field.kind));
        if (field.required)
            required.append(field.key);
    }
    for (const auto &argument : attachmentArguments(tool.operation)) {
        properties.insert(argument.key, attachmentSchema(argument.kind));
        required.append(argument.key);
    }
    if (tool.writes()) {
        properties.insert(
            idempotencyKeyKey,
            QJsonObject{
                {typeKey, u"string"_s},
                {patternKey, keyPattern},
                {descriptionKey, u"Send the same key again to retry this write safely. When there is no key, Faristol makes a new key for each call."_s}});
    }
    if (tool.paginated()) {
        properties.insert(limitKey, QJsonObject{{typeKey, u"integer"_s}, {u"minimum"_s, 1}, {u"maximum"_s, maxPageSize}, {u"default"_s, 50}});
        properties.insert(cursorKey, cursorSchema());
    }
    if (tool.operation == Operation::Search) {
        properties.insert(queryKey, QJsonObject{{typeKey, u"string"_s}, {u"minLength"_s, 1}, {u"maxLength"_s, maxQueryLength}});
        properties.insert(fieldKey, QJsonObject{{u"enum"_s, searchFields}});
        required.append(queryKey);
    }
    return objectSchema(properties, required);
}

QJsonObject withRevision(QJsonObject properties, QJsonArray required)
{
    properties.insert(revisionKey, QJsonObject{{typeKey, u"string"_s}});
    required.append(revisionKey);
    return objectSchema(properties, required);
}

QJsonObject outputSchema(Operation operation)
{
    const QJsonObject text{{typeKey, u"string"_s}};
    const auto path = objectSchema({{u"entries"_s, arraySchema(objectSchema({{idKey, idSchema()}, {titleKey, text}}, {idKey, titleKey}))},
                                    {u"complete"_s, QJsonObject{{typeKey, u"boolean"_s}}}},
                                   {u"entries"_s, u"complete"_s});
    const QJsonObject noteFields{{kindKey, QJsonObject{{u"const"_s, u"note"_s}}},
                                 {idKey, idSchema()},
                                 {titleKey, text},
                                 {notebookIdKey, idSchema()},
                                 {notebookPathKey, path},
                                 {updatedKey, text}};
    const QJsonArray noteRequired{kindKey, idKey, titleKey, notebookIdKey, notebookPathKey, updatedKey};
    const QJsonObject notebookFields{{kindKey, QJsonObject{{u"const"_s, u"notebook"_s}}},
                                     {idKey, idSchema()},
                                     {titleKey, text},
                                     {parentIdKey, nullableIdSchema()},
                                     {pathKey, path}};
    const QJsonArray notebookRequired{kindKey, idKey, titleKey, parentIdKey, pathKey};
    // The REST attachment record. downloadPath is a REST API path.
    const QJsonObject attachmentFields{{idKey, idSchema()},
                                       {titleKey, text},
                                       {mediaTypeKey, text},
                                       {u"sizeBytes"_s, QJsonObject{{typeKey, u"integer"_s}, {u"minimum"_s, 0}}},
                                       {u"downloadPath"_s, text}};
    const QJsonArray attachmentRequired{idKey, titleKey, mediaTypeKey, u"sizeBytes"_s, u"downloadPath"_s};
    const QJsonObject url{{typeKey, u"string"_s}, {u"format"_s, u"uri"_s}};
    const QJsonObject timestamp{{typeKey, u"string"_s}, {u"format"_s, u"date-time"_s}};

    switch (operation) {
    case Operation::Note:
    case Operation::CreateNote:
    case Operation::UpdateNote:
    case Operation::MoveNote:
    case Operation::UnlinkAttachment: {
        auto fields = noteFields;
        fields.insert(bodyKey, text);
        auto required = noteRequired;
        required.append(bodyKey);
        return withRevision(fields, required);
    }
    case Operation::Notebook:
    case Operation::CreateNotebook:
    case Operation::RenameNotebook:
    case Operation::MoveNotebook:
        return withRevision(notebookFields, notebookRequired);
    case Operation::TrashNote:
    case Operation::TrashNotebook:
        return withRevision({{kindKey, QJsonObject{{u"enum"_s, QJsonArray{u"note"_s, u"notebook"_s}}}},
                             {idKey, idSchema()},
                             {u"state"_s, QJsonObject{{u"enum"_s, QJsonArray{u"live"_s, u"trashed"_s}}}},
                             {parentIdKey, nullableIdSchema()},
                             {u"changedCount"_s, QJsonObject{{typeKey, u"integer"_s}, {u"minimum"_s, 0}}}},
                            {kindKey, idKey, u"state"_s, parentIdKey, u"changedCount"_s});
    case Operation::ReadAttachment: {
        // A small image comes back as image content. Other files come with a download ticket.
        auto fields = attachmentFields;
        fields.insert(u"downloadUrl"_s, url);
        fields.insert(u"ticket"_s, text);
        fields.insert(u"ticketHeader"_s, text);
        fields.insert(u"expiresAt"_s, timestamp);
        return objectSchema(fields, attachmentRequired);
    }
    case Operation::CreateAttachmentUpload:
        return objectSchema({{u"uploadUrl"_s, url},
                             {u"method"_s, QJsonObject{{u"const"_s, u"PUT"_s}}},
                             {u"ticket"_s, text},
                             {u"ticketHeader"_s, text},
                             {u"expiresAt"_s, timestamp},
                             {idempotencyKeyKey, text}},
                            {u"uploadUrl"_s, u"method"_s, u"ticket"_s, u"ticketHeader"_s, u"expiresAt"_s, idempotencyKeyKey});
    case Operation::Notebooks:
    case Operation::Contents:
    case Operation::Search:
    case Operation::ListAttachments:
        break;
    }

    const auto notebook = objectSchema(notebookFields, notebookRequired);
    const auto note = objectSchema(noteFields, noteRequired);
    const QJsonObject item{{u"oneOf"_s, QJsonArray{notebook, note}}};
    const auto searchHit =
        objectSchema({{itemKey, item},
                      {matchedFieldsKey, arraySchema(QJsonObject{{u"enum"_s, QJsonArray{u"notebookTitle"_s, u"noteTitle"_s, u"noteBody"_s}}})},
                      {excerptKey, text}},
                     {itemKey, matchedFieldsKey});
    const auto resultItem = operation == Operation::Notebooks ? notebook
        : operation == Operation::Contents                    ? item
        : operation == Operation::ListAttachments             ? objectSchema(attachmentFields, attachmentRequired)
                                                              : searchHit;
    auto items = arraySchema(resultItem);
    items.insert(u"maxItems"_s, maxPageSize);
    const auto next = u"nextCursor"_s;
    return objectSchema({{itemsKey, items}, {next, QJsonObject{{u"anyOf"_s, QJsonArray{cursorSchema(), QJsonObject{{typeKey, u"null"_s}}}}}}},
                        {itemsKey, next});
}

QJsonObject annotations(const FaristolMcpTool &tool)
{
    if (!tool.writes())
        return {{u"readOnlyHint"_s, true}, {u"openWorldHint"_s, false}};
    return {{u"readOnlyHint"_s, false}, {u"destructiveHint"_s, tool.destructive}, {u"idempotentHint"_s, tool.idempotent}, {u"openWorldHint"_s, false}};
}

QJsonObject definition(const FaristolMcpTool &tool)
{
    return {{u"name"_s, QString::fromLatin1(tool.name)},
            {u"description"_s, QString::fromLatin1(tool.description)},
            {u"inputSchema"_s, inputSchema(tool)},
            {u"outputSchema"_s, outputSchema(tool.operation)},
            {u"annotations"_s, annotations(tool)}};
}
} // namespace

bool FaristolMcpTool::paginated() const
{
    return operation == Operation::Notebooks || operation == Operation::Contents || operation == Operation::Search || operation == Operation::ListAttachments;
}

bool FaristolMcpTool::writes() const
{
    return grant != Grant::None;
}

bool FaristolMcpTool::allowed(bool notesWrite, bool notebooksWrite) const
{
    return grant == Grant::None || (grant == Grant::Notes && notesWrite) || (grant == Grant::Notebooks && notebooksWrite);
}

QJsonArray faristolMcpTools(bool notesWrite, bool notebooksWrite)
{
    // One cached catalog for each combination of the two grant flags.
    static const auto definitions = [] {
        std::array<QJsonArray, 4> result;
        for (std::size_t variant = 0; variant < result.size(); ++variant) {
            for (const auto &tool : tools) {
                if (tool.allowed(variant & 1, variant & 2))
                    result[variant].append(definition(tool));
            }
        }
        return result;
    }();
    return definitions[(notesWrite ? 1 : 0) | (notebooksWrite ? 2 : 0)];
}

const FaristolMcpTool *faristolMcpTool(const QString &name)
{
    const auto it = std::ranges::find_if(tools, [&name](const FaristolMcpTool &tool) {
        return name == QLatin1StringView(tool.name);
    });
    return it == std::end(tools) ? nullptr : it;
}

std::optional<FaristolMcpRequest> faristolMcpToolRequest(const FaristolMcpTool &tool, const QJsonObject &arguments)
{
    FaristolMcpRequest request{tool.operation, {}, {}, {}, {}, {}, {}, {}, {}, 0};
    const auto idArgument = tool.idArgument ? QString::fromLatin1(tool.idArgument) : QString();
    if (tool.idArgument) {
        request.id = arguments.value(idArgument).toString();
        if (!stableId.match(request.id).hasMatch())
            return std::nullopt;
    }
    if (conditional(tool)) {
        const auto revision = arguments.value(revisionKey);
        if (!revision.isString() || !revisionValue.match(revision.toString()).hasMatch())
            return std::nullopt;
        request.revision = revision.toString().toLatin1();
    }
    const auto fields = fieldArguments(tool.operation);
    for (const auto &field : fields) {
        const auto value = arguments.value(field.key);
        if (value.isUndefined()) {
            if (field.required)
                return std::nullopt;
            continue;
        }
        if (!validField(field.kind, value))
            return std::nullopt;
        request.fields.insert(field.key, value);
    }
    if (tool.operation == Operation::UpdateNote && request.fields.isEmpty())
        return std::nullopt;
    const auto attachments = attachmentArguments(tool.operation);
    for (const auto &argument : attachments) {
        if (!takeAttachmentArgument(argument.kind, arguments.value(argument.key), request))
            return std::nullopt;
    }
    if (tool.writes() && arguments.contains(idempotencyKeyKey)) {
        const auto key = arguments.value(idempotencyKeyKey);
        if (!key.isString() || !keyValue.match(key.toString()).hasMatch())
            return std::nullopt;
        request.idempotencyKey = key.toString().toLatin1();
    }
    if (tool.operation == Operation::Search) {
        const auto query = arguments.value(queryKey).toString();
        if (query.trimmed().isEmpty() || query.toUcs4().size() > maxQueryLength)
            return std::nullopt;
        request.parameters.append({u"q"_s, query});
    }
    for (auto it = arguments.constBegin(); it != arguments.constEnd(); ++it) {
        const auto key = it.key();
        const auto value = it.value();
        const auto isField = std::ranges::any_of(fields, [&key](const FieldArgument &field) {
            return field.key == key;
        });
        const auto isAttachment = std::ranges::any_of(attachments, [&key](const AttachmentArgument &argument) {
            return argument.key == key;
        });
        if ((key == idArgument && tool.idArgument) || isField || isAttachment)
            continue;
        if ((key == revisionKey && conditional(tool)) || (key == idempotencyKeyKey && tool.writes()))
            continue;
        if (key == queryKey && tool.operation == Operation::Search)
            continue;
        if (key == limitKey && tool.paginated()) {
            const auto limit = value.toDouble();
            if (limit < 1 || limit > maxPageSize || std::floor(limit) != limit)
                return std::nullopt;
            request.parameters.append({key, QString::number(int(limit))});
        } else if (key == cursorKey && tool.paginated()) {
            if (value.toString().size() != cursorLength)
                return std::nullopt;
            request.parameters.append({key, value.toString()});
        } else if (key == fieldKey && tool.operation == Operation::Search) {
            if (!searchFields.contains(value))
                return std::nullopt;
            request.parameters.append({key, value.toString()});
        } else {
            return std::nullopt;
        }
    }
    return request;
}
