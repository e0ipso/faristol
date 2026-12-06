#pragma once

#include "FaristolMcpTools.h"
#include <QFuture>
#include <QHttpServerResponse>
#include <QJsonObject>
#include <functional>

class QHttpHeaders;
class QHttpServerRequest;
class QUrl;

using FaristolMcpStatus = QHttpServerResponse::StatusCode;
struct FaristolMcpReadResult {
    QJsonObject body;
    FaristolMcpStatus status;
};
using FaristolMcpReadTool = std::function<QFuture<FaristolMcpReadResult>(FaristolMcpReadRequest)>;

FaristolMcpStatus faristolMcpHostStatus(const QHttpHeaders &headers, const QUrl &listenerUrl);
QFuture<QHttpServerResponse>
handleFaristolMcp(const QHttpServerRequest &request, FaristolMcpStatus authorization, const QByteArray &challenge, const FaristolMcpReadTool &readTool);
