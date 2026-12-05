#include "FolioMcpTransport.h"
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

Response rpcError(Status status, int code, const QString &message, const QJsonValue &id = QJsonValue::Undefined, const QJsonObject &data = {})
{
    QJsonObject error{{u"code"_s, code}, {u"message"_s, message}};
    if (!data.isEmpty())
        error.insert(u"data"_s, data);
    QJsonObject reply{{u"jsonrpc"_s, u"2.0"_s}, {u"error"_s, error}};
    if (!id.isUndefined())
        reply.insert(u"id"_s, id);
    return {reply, status};
}

Response headerMismatch(const char *header, const QJsonValue &id)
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

Response rpcResponse(const QHttpHeaders &headers, const QByteArray &body)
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
        return Status::BadRequest; // This endpoint implements no client notifications.

    const QJsonArray supportedVersions{QString::fromLatin1(protocolVersion)};
    const auto versions = headers.values(versionHeader);
    if (versions.size() != 1 || versions.constFirst().isEmpty() || !plainHeaderValue(versions.constFirst())) {
        if (method == u"initialize"_s)
            return rpcError(Status::BadRequest,
                            -32020,
                            u"Folio supports MCP %1 and server/discover"_s.arg(QString::fromLatin1(protocolVersion)),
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
    if (method != u"server/discover"_s)
        return rpcError(Status::NotFound,
                        -32601,
                        u"Method not found. Folio supports server/discover in MCP %1"_s.arg(QString::fromLatin1(protocolVersion)),
                        id);

    const QJsonObject serverInfo{{u"name"_s, u"Joplin Folio"_s}, {u"version"_s, QStringLiteral(FOLIO_VERSION_STRING)}};
    const QJsonObject result{{u"resultType"_s, u"complete"_s},
                             {u"supportedVersions"_s, supportedVersions},
                             {u"capabilities"_s, QJsonObject{}},
                             {u"_meta"_s, QJsonObject{{u"io.modelcontextprotocol/serverInfo"_s, serverInfo}}}};
    return {QJsonObject{{u"jsonrpc"_s, u"2.0"_s}, {u"id"_s, id}, {u"result"_s, result}}};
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

FolioMcpStatus folioMcpHostStatus(const QHttpHeaders &headers, const QUrl &listenerUrl)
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

QHttpServerResponse
handleFolioMcp(const QHttpServerRequest &request, const QUrl &listenerUrl, const FolioMcpAuthorization &authorize, const QByteArray &challenge)
{
    const auto headers = request.headers();
    if (const auto status = folioMcpHostStatus(headers, listenerUrl); status != Status::Ok)
        return status;
    const auto status = authorize(headers);
    if (status != Status::Ok) {
        QHttpHeaders responseHeaders;
        responseHeaders.append(Header::CacheControl, "no-store");
        if (status == Status::Unauthorized)
            responseHeaders.append(Header::WWWAuthenticate, challenge);
        Response reply(status);
        reply.setHeaders(std::move(responseHeaders));
        return reply;
    }
    if (request.method() != QHttpServerRequest::Method::Post) {
        Response reply(Status::MethodNotAllowed);
        QHttpHeaders responseHeaders;
        responseHeaders.append(Header::Allow, "POST");
        reply.setHeaders(std::move(responseHeaders));
        return reply;
    }

    const auto contentType = headers.values(Header::ContentType);
    if (contentType.size() != 1 || contentType.constFirst().split(';').constFirst().trimmed().compare(jsonType, Qt::CaseInsensitive) != 0)
        return Status::UnsupportedMediaType;
    const auto accept = headers.values(Header::Accept);
    if (!accepts(accept, jsonType) || !accepts(accept, streamType))
        return Status::NotAcceptable;

    return rpcResponse(headers, request.body());
}
