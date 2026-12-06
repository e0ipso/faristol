#include "FaristolMcpTools.h"
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr int maxPageSize = 100;
constexpr int maxQueryLength = 256;
constexpr int cursorLength = 87;
constexpr FaristolMcpTool tools[] = {
    {FaristolMcpRead::Notebooks, "list_notebooks", "List the top-level notebooks visible within the library grant.", nullptr},
    {FaristolMcpRead::Contents, "list_notebook_contents", "List the immediate child notebooks and notes in a notebook.", "notebookId"},
    {FaristolMcpRead::Note, "read_note", "Read a note's body and scoped notebook path by stable ID.", "noteId"},
    {FaristolMcpRead::Search, "search_library", "Search visible titles and readable note bodies for a literal phrase.", nullptr},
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

const auto idPattern = u"^[a-f0-9]{32}$"_s;
const QRegularExpression stableId(u"\\A[a-f0-9]{32}\\z"_s);
const QJsonArray searchFields{u"all"_s, u"notebookTitle"_s, u"noteTitle"_s, u"noteBody"_s};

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
    return {{typeKey, u"string"_s}, {u"pattern"_s, idPattern}};
}

QJsonObject cursorSchema()
{
    return {{typeKey, u"string"_s}, {u"minLength"_s, cursorLength}, {u"maxLength"_s, cursorLength}};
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
    if (tool.paginated()) {
        properties.insert(limitKey, QJsonObject{{typeKey, u"integer"_s}, {u"minimum"_s, 1}, {u"maximum"_s, maxPageSize}, {u"default"_s, 50}});
        properties.insert(cursorKey, cursorSchema());
    }
    if (tool.operation == FaristolMcpRead::Search) {
        properties.insert(queryKey, QJsonObject{{typeKey, u"string"_s}, {u"minLength"_s, 1}, {u"maxLength"_s, maxQueryLength}});
        properties.insert(fieldKey, QJsonObject{{u"enum"_s, searchFields}});
        required.append(queryKey);
    }
    return objectSchema(properties, required);
}

QJsonObject outputSchema(FaristolMcpRead operation)
{
    const QJsonObject text{{typeKey, u"string"_s}};
    const QJsonObject null{{typeKey, u"null"_s}};
    const auto path = objectSchema({{u"entries"_s, arraySchema(objectSchema({{idKey, idSchema()}, {titleKey, text}}, {idKey, titleKey}))},
                                    {u"complete"_s, QJsonObject{{typeKey, u"boolean"_s}}}},
                                   {u"entries"_s, u"complete"_s});
    QJsonObject noteFields{{kindKey, QJsonObject{{u"const"_s, u"note"_s}}},
                           {idKey, idSchema()},
                           {titleKey, text},
                           {notebookIdKey, idSchema()},
                           {notebookPathKey, path},
                           {updatedKey, text}};
    QJsonArray noteRequired{kindKey, idKey, titleKey, notebookIdKey, notebookPathKey, updatedKey};
    if (operation == FaristolMcpRead::Note) {
        noteFields.insert(bodyKey, text);
        noteRequired.append(bodyKey);
        return objectSchema(noteFields, noteRequired);
    }

    const auto notebook = objectSchema({{kindKey, QJsonObject{{u"const"_s, u"notebook"_s}}},
                                        {idKey, idSchema()},
                                        {titleKey, text},
                                        {parentIdKey, QJsonObject{{u"anyOf"_s, QJsonArray{idSchema(), null}}}},
                                        {pathKey, path}},
                                       {kindKey, idKey, titleKey, parentIdKey, pathKey});
    const auto note = objectSchema(noteFields, noteRequired);
    const QJsonObject item{{u"oneOf"_s, QJsonArray{notebook, note}}};
    const auto searchHit =
        objectSchema({{itemKey, item},
                      {matchedFieldsKey, arraySchema(QJsonObject{{u"enum"_s, QJsonArray{u"notebookTitle"_s, u"noteTitle"_s, u"noteBody"_s}}})},
                      {excerptKey, text}},
                     {itemKey, matchedFieldsKey});
    const auto resultItem = operation == FaristolMcpRead::Notebooks ? notebook : operation == FaristolMcpRead::Contents ? item : searchHit;
    auto items = arraySchema(resultItem);
    items.insert(u"maxItems"_s, maxPageSize);
    const auto next = u"nextCursor"_s;
    return objectSchema({{itemsKey, items}, {next, QJsonObject{{u"anyOf"_s, QJsonArray{cursorSchema(), null}}}}}, {itemsKey, next});
}
}

bool FaristolMcpTool::paginated() const
{
    return operation != FaristolMcpRead::Note;
}

QJsonArray faristolMcpTools()
{
    static const auto definitions = [] {
        QJsonArray result;
        for (const auto &tool : tools) {
            result.append(QJsonObject{{u"name"_s, QString::fromLatin1(tool.name)},
                                      {u"description"_s, QString::fromLatin1(tool.description)},
                                      {u"inputSchema"_s, inputSchema(tool)},
                                      {u"outputSchema"_s, outputSchema(tool.operation)},
                                      {u"annotations"_s, QJsonObject{{u"readOnlyHint"_s, true}, {u"openWorldHint"_s, false}}}});
        }
        return result;
    }();
    return definitions;
}

const FaristolMcpTool *faristolMcpTool(const QString &name)
{
    const auto it = std::ranges::find_if(tools, [&name](const FaristolMcpTool &tool) {
        return name == QLatin1StringView(tool.name);
    });
    return it == std::end(tools) ? nullptr : it;
}

std::optional<FaristolMcpReadRequest> faristolMcpToolRequest(const FaristolMcpTool &tool, const QJsonObject &arguments)
{
    FaristolMcpReadRequest request{tool.operation, {}, {}};
    const auto idArgument = tool.idArgument ? QString::fromLatin1(tool.idArgument) : QString();
    if (tool.idArgument) {
        request.id = arguments.value(idArgument).toString();
        if (!stableId.match(request.id).hasMatch())
            return std::nullopt;
    }
    if (tool.operation == FaristolMcpRead::Search) {
        const auto query = arguments.value(queryKey).toString();
        if (query.trimmed().isEmpty() || query.toUcs4().size() > maxQueryLength)
            return std::nullopt;
        request.parameters.append({u"q"_s, query});
    }
    for (auto it = arguments.constBegin(); it != arguments.constEnd(); ++it) {
        const auto key = it.key();
        const auto value = it.value();
        if (key == idArgument && tool.idArgument)
            continue;
        if (key == queryKey && tool.operation == FaristolMcpRead::Search)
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
        } else if (key == fieldKey && tool.operation == FaristolMcpRead::Search) {
            if (!searchFields.contains(value))
                return std::nullopt;
            request.parameters.append({key, value.toString()});
        } else {
            return std::nullopt;
        }
    }
    return request;
}
