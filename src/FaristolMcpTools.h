#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <optional>

// Keep the read values first and in this order. The read cursor scope includes the value.
enum class FaristolMcpOperation {
    Notebooks,
    Contents,
    Note,
    Search,
    Notebook,
    ListAttachments,
    ReadAttachment,
    CreateNote,
    UpdateNote,
    MoveNote,
    TrashNote,
    CreateAttachmentUpload,
    UnlinkAttachment,
    CreateNotebook,
    RenameNotebook,
    MoveNotebook,
    TrashNotebook,
};

// The client grant flag that a tool needs. None marks a read tool.
enum class FaristolMcpGrant {
    None,
    Notes,
    Notebooks,
};

struct FaristolMcpTool {
    FaristolMcpOperation operation;
    const char *name;
    const char *description;
    const char *idArgument;
    FaristolMcpGrant grant;
    bool destructive;
    bool idempotent;

    bool paginated() const;
    bool writes() const;
    bool allowed(bool notesWrite, bool notebooksWrite) const;
};

struct FaristolMcpRequest {
    FaristolMcpOperation operation;
    QString id;
    // Read query parameters.
    QList<std::pair<QString, QString>> parameters;
    // Write fields with the REST request body names.
    QJsonObject fields;
    // The If-Match revision of a conditional write. Empty for create_note and create_notebook.
    QByteArray revision;
    // Empty when the client sent no key.
    QByteArray idempotencyKey;
    // The resource of read_attachment and unlink_attachment. id is its note.
    QString resourceId;
    // The file that create_attachment_upload declares.
    QString filename;
    QString mediaType;
    qint64 size = 0;
};

// The read tools, plus the note write tools when notesWrite is set, plus the notebook write tools when notebooksWrite is set.
QJsonArray faristolMcpTools(bool notesWrite, bool notebooksWrite);
const FaristolMcpTool *faristolMcpTool(const QString &name);
std::optional<FaristolMcpRequest> faristolMcpToolRequest(const FaristolMcpTool &tool, const QJsonObject &arguments);
