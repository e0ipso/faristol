#pragma once

#include "FaristolMcpTools.h"
#include <QFuture>
#include <QHttpServerResponse>
#include <QJsonArray>
#include <QJsonObject>
#include <functional>

class QHttpHeaders;
class QHttpServerRequest;
class QUrl;

using FaristolMcpStatus = QHttpServerResponse::StatusCode;
// A 2xx status carries the structured tool result. Any other status carries an error body {code, message}.
struct FaristolMcpResult {
    QJsonObject body;
    FaristolMcpStatus status;
    // MCP content blocks that follow the text form of a 2xx body, for example an image block. Errors ignore them.
    QJsonArray content = {};
};
using FaristolMcpToolCall = std::function<QFuture<FaristolMcpResult>(FaristolMcpRequest)>;
// The authenticated client's write grant flags, already narrowed by the token scope.
struct FaristolMcpGrants {
    bool notesWrite = false;
    bool notebooksWrite = false;
};

FaristolMcpStatus faristolMcpHostStatus(const QHttpHeaders &headers, const QUrl &listenerUrl);
QFuture<QHttpServerResponse> handleFaristolMcp(const QHttpServerRequest &request,
                                               FaristolMcpStatus authorization,
                                               const QByteArray &challenge,
                                               FaristolMcpGrants grants,
                                               const FaristolMcpToolCall &callTool);
