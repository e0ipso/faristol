#pragma once

#include <functional>

class QHttpHeaders;
class QHttpServerRequest;
class QHttpServerResponse;
class QUrl;

using FolioMcpAuthorization = std::function<bool(const QHttpHeaders &)>;

QHttpServerResponse handleFolioMcp(const QHttpServerRequest &request, const QUrl &listenerUrl, const FolioMcpAuthorization &authorize);
