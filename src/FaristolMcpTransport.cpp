#include "FaristolMcpTransport.h"
#include <QHttpServerRequest>
#include <QHttpServerResponse>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
using Response = QHttpServerResponse;
using Status = Response::StatusCode;
using Header = QHttpHeaders::WellKnownHeader;

constexpr auto protocolVersion = "2026-07-28";
constexpr auto versionHeader = "Mcp-Protocol-Version";
constexpr auto methodHeader = "Mcp-Method";
constexpr auto nameHeader = "Mcp-Name";
constexpr auto jsonType = "application/json";
constexpr auto streamType = "text/event-stream";

QFuture<Response> ready(Response response)
{
    return QtFuture::makeReadyValueFuture(std::move(response));
}

Response authResponse(Status status, const QByteArray &challenge)
{
    Response response(status);
    QHttpHeaders headers;
    headers.append(Header::CacheControl, "no-store");
    if (status == Status::Unauthorized)
        headers.append(Header::WWWAuthenticate, challenge);
    response.setHeaders(std::move(headers));
    return response;
}

Response rpcSuccess(const QJsonValue &id, QJsonObject result)
{
    result.insert(u"resultType"_s, u"complete"_s);
    Response response(QJsonObject{{u"jsonrpc"_s, u"2.0"_s}, {u"id"_s, id}, {u"result"_s, result}});
    auto headers = response.headers();
    headers.append(Header::CacheControl, "no-store");
    response.setHeaders(std::move(headers));
    return response;
}

Response privateDiscoveryResult(const QJsonValue &id, QJsonObject result)
{
    result.insert(u"cacheScope"_s, u"private"_s);
    result.insert(u"ttlMs"_s, 0);
    return rpcSuccess(id, std::move(result));
}

// A text block, then the extra content blocks in their order.
QJsonObject toolResult(const QString &text, const QJsonArray &extraContent = {})
{
    QJsonArray content{QJsonObject{{u"type"_s, u"text"_s}, {u"text"_s, text}}};
    for (const auto &block : extraContent)
        content.append(block);
    return {{u"content"_s, content}};
}

Response toolError(const QJsonValue &id, const QString &message)
{
    auto result = toolResult(message);
    result.insert(u"isError"_s, true);
    return rpcSuccess(id, std::move(result));
}

QFuture<Response> rpcError(Status status, int code, const QString &message, const QJsonValue &id = QJsonValue::Undefined, const QJsonObject &data = {})
{
    QJsonObject error{{u"code"_s, code}, {u"message"_s, message}};
    if (!data.isEmpty())
        error.insert(u"data"_s, data);
    QJsonObject reply{{u"jsonrpc"_s, u"2.0"_s}, {u"error"_s, error}};
    if (!id.isUndefined())
        reply.insert(u"id"_s, id);
    return ready(Response(reply, status));
}

QFuture<Response> headerMismatch(const char *header, const QJsonValue &id)
{
    return rpcError(Status::BadRequest, -32020, u"Missing, malformed or mismatched %1 header"_s.arg(QString::fromLatin1(header)), id);
}

bool accepts(const QList<QByteArray> &headers, QByteArrayView mimeType)
{
    for (const auto &header : headers) {
        for (const auto &entry : header.split(',')) {
            const auto fields = entry.split(';');
            if (QByteArrayView(fields.constFirst()).trimmed().compare(mimeType, Qt::CaseInsensitive) != 0)
                continue;
            bool acceptable = true;
            for (auto it = std::next(fields.cbegin()); it != fields.cend(); ++it) {
                const QByteArrayView field(*it);
                const auto separator = field.indexOf('=');
                if (separator < 0 || field.first(separator).trimmed().compare("q", Qt::CaseInsensitive) != 0)
                    continue;
                bool parsed = false;
                const double quality = field.sliced(separator + 1).trimmed().toDouble(&parsed);
                acceptable = parsed && quality > 0 && quality <= 1;
                break;
            }
            if (acceptable)
                return true;
        }
    }
    return false;
}

bool plainHeaderValue(QByteArrayView value)
{
    return std::all_of(value.cbegin(), value.cend(), [](unsigned char ch) {
        return ch == '\t' || (ch >= 0x20 && ch <= 0x7e);
    });
}

bool matchesName(const QHttpHeaders &headers, const QJsonValue &name)
{
    const auto values = headers.values(nameHeader);
    if (values.size() != 1 || !plainHeaderValue(values.constFirst()) || !name.isString())
        return false;

    const auto &value = values.constFirst();
    constexpr QByteArrayView prefix("=?base64?");
    constexpr QByteArrayView suffix("?=");
    if (value.startsWith(prefix) && value.endsWith(suffix)) {
        const auto encoded = QByteArrayView(value).sliced(prefix.size(), value.size() - prefix.size() - suffix.size());
        const auto decoded = QByteArray::fromBase64Encoding(encoded.toByteArray(), QByteArray::AbortOnBase64DecodingErrors);
        return decoded && decoded.decoded == name.toString().toUtf8();
    }
    return value == name.toString().toUtf8();
}

// Keep the error code in the text so that clients can detect stale_revision and similar failures.
QString toolErrorText(const QJsonObject &body)
{
    const auto code = body.value(u"code"_s).toString();
    const auto message = body.value(u"message"_s).toString();
    return code.isEmpty() ? message : code + u": "_s + message;
}

bool succeeded(Status status)
{
    return int(status) >= 200 && int(status) < 300;
}

QFuture<Response>
rpcResponse(const QHttpHeaders &headers, const QByteArray &body, const QByteArray &challenge, FaristolMcpGrants grants, const FaristolMcpToolCall &callTool)
{
    QJsonParseError parseError;
    const auto value = QJsonValue::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return rpcError(Status::BadRequest, -32700, u"Parse error"_s);

    const auto message = value.toObject();
    const auto id = message.value(u"id"_s);
    const bool validId = id.isString() || (id.isDouble() && std::trunc(id.toDouble()) == id.toDouble());
    const auto method = message.value(u"method"_s).toString();
    if (message.value(u"jsonrpc"_s).toString() != u"2.0"_s || method.isEmpty() || message.contains(u"result"_s) || message.contains(u"error"_s)
        || (!id.isUndefined() && !validId)) {
        return rpcError(Status::BadRequest, -32600, u"Invalid Request"_s, validId ? id : QJsonValue::Undefined);
    }
    if (!validId)
        return ready(Response(Status::BadRequest)); // This endpoint implements no client notifications.

    const QJsonArray supportedVersions{QString::fromLatin1(protocolVersion)};
    const auto versions = headers.values(versionHeader);
    if (versions.size() != 1 || versions.constFirst().isEmpty() || !plainHeaderValue(versions.constFirst())) {
        if (method == u"initialize"_s)
            return rpcError(Status::BadRequest,
                            -32020,
                            u"Faristol supports MCP %1 and server/discover"_s.arg(QString::fromLatin1(protocolVersion)),
                            id,
                            {{u"supported"_s, supportedVersions}});
        return headerMismatch(versionHeader, id);
    }

    const auto params = message.value(u"params"_s).toObject();
    const auto meta = params.value(u"_meta"_s).toObject();
    const auto version = meta.value(u"io.modelcontextprotocol/protocolVersion"_s);
    if (!version.isString() || version.toString().isEmpty())
        return rpcError(Status::BadRequest, -32602, u"Expected a protocol version in params._meta"_s, id);
    if (versions.constFirst() != version.toString().toUtf8())
        return headerMismatch(versionHeader, id);

    const auto methods = headers.values(methodHeader);
    if (methods.size() != 1 || !plainHeaderValue(methods.constFirst()) || methods.constFirst() != method.toUtf8())
        return headerMismatch(methodHeader, id);
    if (versions.constFirst() != protocolVersion) {
        return rpcError(Status::BadRequest, -32022, u"Unsupported protocol version"_s, id, {{u"supported"_s, supportedVersions}, {u"requested"_s, version}});
    }
    if (!meta.value(u"io.modelcontextprotocol/clientCapabilities"_s).isObject())
        return rpcError(Status::BadRequest, -32602, u"Expected client capabilities in params._meta"_s, id);

    if (method == u"tools/call"_s || method == u"resources/read"_s || method == u"prompts/get"_s) {
        const auto name = params.value(method == u"resources/read"_s ? u"uri"_s : u"name"_s);
        if (!matchesName(headers, name))
            return headerMismatch(nameHeader, id);
    }
    if (method == u"server/discover"_s) {
        const QJsonObject serverInfo{{u"name"_s, u"Faristol"_s}, {u"version"_s, QStringLiteral(FARISTOL_VERSION_STRING)}};
        return ready(privateDiscoveryResult(id,
                                            {{u"supportedVersions"_s, supportedVersions},
                                             {u"capabilities"_s, QJsonObject{{u"tools"_s, QJsonObject{{u"listChanged"_s, false}}}}},
                                             {u"_meta"_s, QJsonObject{{u"io.modelcontextprotocol/serverInfo"_s, serverInfo}}}}));
    }
    if (method == u"tools/list"_s) {
        if (params.contains(u"cursor"_s))
            return rpcError(Status::Ok, -32602, u"The tool list has a single page."_s, id);
        return ready(privateDiscoveryResult(id, {{u"tools"_s, faristolMcpTools(grants.notesWrite, grants.notebooksWrite)}}));
    }
    if (method == u"tools/call"_s) {
        const auto *tool = faristolMcpTool(params.value(u"name"_s).toString());
        if (!tool)
            return rpcError(Status::Ok, -32602, u"The tool is unavailable."_s, id);
        const auto arguments = params.value(u"arguments"_s);
        if (!arguments.isUndefined() && !arguments.isObject())
            return rpcError(Status::Ok, -32602, u"The tool arguments must be an object."_s, id);
        // An early refusal. The access layer checks the grant again before each write.
        if (!tool->allowed(grants.notesWrite, grants.notebooksWrite))
            return ready(toolError(id, u"insufficient_scope: The token does not grant this tool."_s));
        auto call = faristolMcpToolRequest(*tool, arguments.toObject());
        if (!call)
            return ready(toolError(id, u"The tool arguments are invalid."_s));

        return callTool(std::move(*call)).then([id, challenge](FaristolMcpResult reply) {
            if (reply.status == Status::Unauthorized)
                return authResponse(reply.status, challenge);
            if (!succeeded(reply.status))
                return toolError(id, toolErrorText(reply.body));
            auto result = toolResult(QString::fromUtf8(QJsonDocument(reply.body).toJson(QJsonDocument::Compact)), reply.content);
            result.insert(u"structuredContent"_s, std::move(reply.body));
            return rpcSuccess(id, std::move(result));
        });
    }
    return rpcError(Status::NotFound, -32601, u"Method not found."_s, id);
}

bool matchesAuthority(QByteArrayView authority, const QUrl &listenerUrl)
{
    if (authority.compare(listenerUrl.authority(QUrl::FullyEncoded).toLatin1(), Qt::CaseInsensitive) == 0)
        return true;
    if (listenerUrl.port() != 443)
        return false;
    auto defaultPort = listenerUrl;
    defaultPort.setPort(-1);
    return authority.compare(defaultPort.authority(QUrl::FullyEncoded).toLatin1(), Qt::CaseInsensitive) == 0;
}
} // namespace

FaristolMcpStatus faristolMcpHostStatus(const QHttpHeaders &headers, const QUrl &listenerUrl)
{
    const auto origins = headers.values(Header::Origin);
    if (!origins.isEmpty()) {
        const QByteArrayView origin(origins.constFirst());
        constexpr QByteArrayView https("https://");
        if (origins.size() != 1 || !origin.startsWith(https) || !matchesAuthority(origin.sliced(https.size()), listenerUrl))
            return Status::Forbidden;
    }

    const auto hosts = headers.values(Header::Host);
    if (hosts.size() != 1 || !matchesAuthority(hosts.constFirst(), listenerUrl))
        return Status::BadRequest;
    return Status::Ok;
}

QFuture<QHttpServerResponse> handleFaristolMcp(const QHttpServerRequest &request,
                                               FaristolMcpStatus authorization,
                                               const QByteArray &challenge,
                                               FaristolMcpGrants grants,
                                               const FaristolMcpToolCall &callTool)
{
    if (authorization != Status::Ok)
        return ready(authResponse(authorization, challenge));
    const auto headers = request.headers();
    if (request.method() != QHttpServerRequest::Method::Post) {
        Response reply(Status::MethodNotAllowed);
        QHttpHeaders responseHeaders;
        responseHeaders.append(Header::Allow, "POST");
        reply.setHeaders(std::move(responseHeaders));
        return ready(std::move(reply));
    }

    const auto contentType = headers.values(Header::ContentType);
    if (contentType.size() != 1 || contentType.constFirst().split(';').constFirst().trimmed().compare(jsonType, Qt::CaseInsensitive) != 0)
        return ready(Response(Status::UnsupportedMediaType));
    const auto accept = headers.values(Header::Accept);
    if (!accepts(accept, jsonType) || !accepts(accept, streamType))
        return ready(Response(Status::NotAcceptable));

    const auto body = request.body();
    if (body.size() > 64 * 1024)
        return ready(Response(Status::PayloadTooLarge));
    return rpcResponse(headers, body, challenge, grants, callTool);
}
