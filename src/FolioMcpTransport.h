#pragma once

#include "FolioMcpTools.h"
#include <QFuture>
#include <QHttpServerResponse>
#include <QJsonObject>
#include <functional>

class QHttpHeaders;
class QHttpServerRequest;
class QUrl;

using FolioMcpStatus = QHttpServerResponse::StatusCode;
struct FolioMcpReadResult {
    QJsonObject body;
    FolioMcpStatus status;
};
using FolioMcpReadTool = std::function<QFuture<FolioMcpReadResult>(FolioMcpReadRequest)>;

FolioMcpStatus folioMcpHostStatus(const QHttpHeaders &headers, const QUrl &listenerUrl);
QFuture<QHttpServerResponse>
handleFolioMcp(const QHttpServerRequest &request, FolioMcpStatus authorization, const QByteArray &challenge, const FolioMcpReadTool &readTool);
