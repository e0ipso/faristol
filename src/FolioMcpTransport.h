#pragma once

#include <QHttpServerResponse>
#include <functional>

class QHttpHeaders;
class QHttpServerRequest;
class QUrl;

using FolioMcpStatus = QHttpServerResponse::StatusCode;
using FolioMcpAuthorization = std::function<FolioMcpStatus(const QHttpHeaders &)>;

FolioMcpStatus folioMcpHostStatus(const QHttpHeaders &headers, const QUrl &listenerUrl);
QHttpServerResponse
handleFolioMcp(const QHttpServerRequest &request, const QUrl &listenerUrl, const FolioMcpAuthorization &authorize, const QByteArray &challenge);
