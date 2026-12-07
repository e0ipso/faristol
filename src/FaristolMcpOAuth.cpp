#include "FaristolMcpOAuth.h"
#include "FaristolMcpTransport.h"
#include "FaristolOAuth.h"
#include "LibrarySource.h"
#include <QHttpServer>
#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>
#include <array>
#include <openssl/crypto.h>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace
{
using Response = QHttpServerResponse;
using Status = Response::StatusCode;
using Header = QHttpHeaders::WellKnownHeader;

constexpr auto resourceMetadataPath = "/.well-known/oauth-protected-resource/mcp";
constexpr auto serverMetadataPath = "/.well-known/oauth-authorization-server";
constexpr auto authorizePath = "/mcp/oauth/authorize";
constexpr auto tokenPath = "/mcp/oauth/token";
// The REST client_credentials endpoint that FaristolHttpsListener registers on every address.
constexpr auto clientCredentialsTokenPath = "/oauth/token";
// The scope in the challenge and in every token from the authorization code flow.
constexpr auto readScope = "library:read";
// Every scope the server knows. Registered clients receive write scopes through client_credentials.
constexpr std::array supportedScopes{"library:read", "notes:write", "notebooks:write"};
constexpr auto codeLifetime = 2min;
constexpr auto tokenLifetime = 15min;
constexpr int tokenLifetimeSeconds = std::chrono::duration_cast<std::chrono::seconds>(tokenLifetime).count();
constexpr int maxApprovals = 64;
constexpr int maxParametersSize = 4096;
constexpr int secretLength = 64;

QUrl atPath(QUrl origin, const char *path)
{
    origin.setPath(QString::fromLatin1(path));
    return origin;
}

Response noStore(Response response)
{
    auto headers = response.headers();
    headers.append(Header::CacheControl, "no-store");
    headers.append(Header::Pragma, "no-cache");
    headers.append("Referrer-Policy", "no-referrer");
    response.setHeaders(std::move(headers));
    return response;
}

Response error(const QString &name, Status status = Status::BadRequest)
{
    return noStore(Response(QJsonObject{{u"error"_s, name}}, status));
}

Response redirect(QUrl target, const QByteArray &state, const QUrl &issuer, const QByteArray &field, const QByteArray &value)
{
    QByteArray query = field + '=' + value + "&iss=" + issuer.toEncoded().toPercentEncoding();
    if (!state.isEmpty())
        query += "&state=" + state.toPercentEncoding();
    target.setQuery(QString::fromLatin1(query), QUrl::StrictMode);
    Response response(Status::SeeOther);
    QHttpHeaders headers;
    headers.append(Header::Location, target.toEncoded());
    response.setHeaders(std::move(headers));
    return noStore(std::move(response));
}

bool validPkce(QByteArrayView value, qsizetype min, qsizetype max)
{
    return value.size() >= min && value.size() <= max && std::all_of(value.begin(), value.end(), [](unsigned char ch) {
               return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' || ch == '~';
           });
}

bool validAudience(const QByteArray &value, const QUrl &resource)
{
    const auto requested = QUrl::fromEncoded(value, QUrl::StrictMode);
    return requested.isValid() && requested == resource;
}

QJsonArray supportedScopeArray()
{
    QJsonArray scopes;
    for (const auto *name : supportedScopes)
        scopes.append(QString::fromLatin1(name));
    return scopes;
}

// RFC 6749 section 3.3: a space-delimited list. An empty list means the default scope.
bool validRequestedScope(const QByteArray &requested)
{
    if (requested.isEmpty())
        return true;
    bool hasRead = false;
    for (const auto &name : requested.split(' ')) {
        if (std::find(supportedScopes.begin(), supportedScopes.end(), name) == supportedScopes.end())
            return false;
        hasRead = hasRead || name == readScope;
    }
    return hasRead;
}
}

FaristolMcpOAuth::FaristolMcpOAuth(const QUrl &origin, Configuration configuration)
    : origin(origin)
    , resource(resourceUrl(origin))
    , configuration(std::move(configuration))
{
}

bool FaristolMcpOAuth::valid(const Configuration &configuration)
{
    const auto &client = configuration.client;
    const auto &redirect = client.redirect;
    return configuration.requestConsent && configuration.now && !client.clientId.isEmpty() && !client.name.trimmed().isEmpty() && redirect.isValid()
        && redirect.scheme() == u"http"_s && QHostAddress(redirect.host()).isLoopback() && redirect.port() > 0 && !redirect.path().isEmpty()
        && !redirect.authority().contains(u'@') && !redirect.hasQuery() && !redirect.hasFragment();
}

QUrl FaristolMcpOAuth::resourceUrl(const QUrl &origin)
{
    return atPath(origin, "/mcp");
}

bool FaristolMcpOAuth::registerMetadataRoutes(QHttpServer &http, const QUrl &origin, bool publicFlow, const std::shared_ptr<const bool> &enabled)
{
    using Method = QHttpServerRequest::Method;
    const auto serve = [&http, origin, enabled](const char *path, QJsonObject metadata) {
        return http.route(QString::fromLatin1(path), Method::Get, &http, [origin, enabled, metadata](const QHttpServerRequest &request) {
            if (!*enabled)
                return Response(Status::NotFound);
            if (const auto status = faristolMcpHostStatus(request.headers(), origin); status != Status::Ok)
                return Response(status);
            return Response(metadata);
        });
    };
    return serve(resourceMetadataPath, resourceMetadata(origin)) && serve(serverMetadataPath, serverMetadata(origin, publicFlow));
}

bool FaristolMcpOAuth::registerRoutes(QHttpServer &http, const std::shared_ptr<FaristolMcpOAuth> &self)
{
    using Method = QHttpServerRequest::Method;
    return http.route(QString::fromLatin1(authorizePath), Method::Get, &http, [self, context = &http](const QHttpServerRequest &request) {
        return self->authorize(request, context);
    }) && http.route(QString::fromLatin1(tokenPath), Method::Post, &http, [self](const QHttpServerRequest &request) {
        return self->exchange(request);
    });
}

QJsonObject FaristolMcpOAuth::resourceMetadata(const QUrl &origin)
{
    return {{u"resource"_s, resourceUrl(origin).toString(QUrl::FullyEncoded)},
            {u"authorization_servers"_s, QJsonArray{origin.toString(QUrl::FullyEncoded)}},
            {u"scopes_supported"_s, supportedScopeArray()},
            {u"bearer_methods_supported"_s, QJsonArray{u"header"_s}}};
}

QJsonObject FaristolMcpOAuth::serverMetadata(const QUrl &origin, bool publicFlow)
{
    if (!publicFlow) {
        // Registered clients only. The authorization code flow is not served on this listener.
        return {{u"issuer"_s, origin.toString(QUrl::FullyEncoded)},
                {u"token_endpoint"_s, atPath(origin, clientCredentialsTokenPath).toString(QUrl::FullyEncoded)},
                {u"grant_types_supported"_s, QJsonArray{u"client_credentials"_s}},
                {u"token_endpoint_auth_methods_supported"_s, QJsonArray{u"client_secret_basic"_s}},
                {u"scopes_supported"_s, supportedScopeArray()}};
    }
    return {{u"issuer"_s, origin.toString(QUrl::FullyEncoded)},
            {u"authorization_endpoint"_s, atPath(origin, authorizePath).toString(QUrl::FullyEncoded)},
            {u"token_endpoint"_s, atPath(origin, tokenPath).toString(QUrl::FullyEncoded)},
            {u"scopes_supported"_s, supportedScopeArray()},
            {u"response_types_supported"_s, QJsonArray{u"code"_s}},
            {u"grant_types_supported"_s, QJsonArray{u"authorization_code"_s}},
            {u"token_endpoint_auth_methods_supported"_s, QJsonArray{u"none"_s}},
            {u"code_challenge_methods_supported"_s, QJsonArray{u"S256"_s}},
            {u"authorization_response_iss_parameter_supported"_s, true}};
}

QByteArray FaristolMcpOAuth::challenge(const QUrl &origin, bool invalidToken)
{
    return QByteArray("Bearer ") + (invalidToken ? "error=\"invalid_token\", " : "") + "resource_metadata=\"" + atPath(origin, resourceMetadataPath).toEncoded()
        + "\", scope=\"" + readScope + '"';
}

QFuture<Response> FaristolMcpOAuth::authorize(const QHttpServerRequest &request, QObject *context)
{
    if (!enabled())
        return QtFuture::makeReadyValueFuture(Response(Status::NotFound));
    if (const auto status = faristolMcpHostStatus(request.headers(), origin); status != Status::Ok)
        return QtFuture::makeReadyValueFuture(Response(status));
    const auto query = request.url().query(QUrl::FullyEncoded).toLatin1();
    const auto params = query.size() <= maxParametersSize ? FaristolOAuth::formParameters(query) : std::nullopt;
    const auto &client = configuration.client;
    if (!params || params->value("client_id") != client.clientId.toUtf8() || params->value("redirect_uri") != client.redirect.toEncoded())
        return QtFuture::makeReadyValueFuture(error(u"invalid_request"_s));

    const auto state = params->value("state");
    const auto challenge = params->value("code_challenge");
    if (params->value("response_type") != "code" || params->value("code_challenge_method") != "S256" || !validPkce(challenge, 43, 43) || state.isEmpty()
        || state.size() > 512) {
        return QtFuture::makeReadyValueFuture(error(u"invalid_request"_s));
    }
    if (!validAudience(params->value("resource"), resource))
        return QtFuture::makeReadyValueFuture(error(u"invalid_target"_s));
    const auto requestedScope = params->value("scope");
    if (!validRequestedScope(requestedScope))
        return QtFuture::makeReadyValueFuture(error(u"invalid_scope"_s));

    prune();
    if (consentPending || codes.size() + tokens.size() >= maxApprovals)
        return QtFuture::makeReadyValueFuture(redirect(client.redirect, state, origin, "error", "temporarily_unavailable"));

    consentPending = true;
    const auto generation = consentGeneration;
    return configuration.requestConsent(client)
        .onCanceled(context,
                    [] {
                        return std::optional<Grant>();
                    })
        .then(context, [this, state, challenge, generation](std::optional<Grant> grant) {
            const auto &client = configuration.client;
            if (generation != consentGeneration)
                return redirect(client.redirect, state, origin, "error", "access_denied");
            consentPending = false;
            if (!grant || grant->library.isEmpty() || (!grant->root.isEmpty() && !LibrarySource::validResourceId(grant->root)))
                return redirect(client.redirect, state, origin, "error", "access_denied");
            grant->notesWrite = false;
            grant->notebooksWrite = false;
            const auto code = FaristolOAuth::randomHex(secretLength / 2);
            const auto key = FaristolOAuth::digest(code);
            if (code.isEmpty() || codes.contains(key))
                return redirect(client.redirect, state, origin, "error", "server_error");
            // Give each approval a separate principal for scoped pagination.
            const auto id = FaristolOAuth::randomHex(secretLength / 2);
            if (id.isEmpty())
                return redirect(client.redirect, state, origin, "error", "server_error");
            codes.insert(key, {{{QString::fromLatin1(id), std::move(grant)}, resource, configuration.now() + codeLifetime}, challenge});
            return redirect(client.redirect, state, origin, "code", code);
        });
}

QHttpServerResponse FaristolMcpOAuth::exchange(const QHttpServerRequest &request)
{
    if (!enabled())
        return Response(Status::NotFound);
    if (const auto status = faristolMcpHostStatus(request.headers(), origin); status != Status::Ok)
        return Response(status);
    const auto headers = request.headers();
    const auto types = headers.values(Header::ContentType);
    if (request.url().hasQuery() || request.body().size() > maxParametersSize || headers.contains(Header::Authorization) || types.size() != 1
        || types.constFirst().split(';').constFirst().trimmed().toLower() != "application/x-www-form-urlencoded") {
        return error(u"invalid_request"_s);
    }
    const auto params = FaristolOAuth::formParameters(request.body());
    if (!params || params->contains("client_secret"))
        return error(u"invalid_request"_s);
    if (params->value("grant_type") != "authorization_code")
        return error(u"unsupported_grant_type"_s);
    if (params->value("client_id") != configuration.client.clientId.toUtf8())
        return error(u"invalid_client"_s);
    if (!validAudience(params->value("resource"), resource))
        return error(u"invalid_target"_s);

    const auto code = params->value("code");
    const auto verifier = params->value("code_verifier");
    if (code.size() != secretLength || !validPkce(verifier, 43, 128) || params->value("redirect_uri") != configuration.client.redirect.toEncoded())
        return error(u"invalid_grant"_s);
    prune();
    const auto found = codes.find(FaristolOAuth::digest(code));
    if (found == codes.end())
        return error(u"invalid_grant"_s);
    const auto actual = FaristolOAuth::digest(verifier).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    if (found->approval.audience != resource || CRYPTO_memcmp(actual.constData(), found->challenge.constData(), actual.size()) != 0)
        return error(u"invalid_grant"_s);

    const auto token = FaristolOAuth::randomHex(secretLength / 2);
    const auto key = FaristolOAuth::digest(token);
    if (token.isEmpty() || tokens.contains(key))
        return error(u"server_error"_s, Status::ServiceUnavailable);
    auto approval = std::move(found->approval);
    codes.erase(found);
    approval.expires = configuration.now() + tokenLifetime;
    tokens.insert(key, std::move(approval));
    return noStore(Response(QJsonObject{{u"access_token"_s, QString::fromLatin1(token)},
                                        {u"token_type"_s, u"Bearer"_s},
                                        {u"expires_in"_s, tokenLifetimeSeconds},
                                        {u"scope"_s, QString::fromLatin1(readScope)}}));
}

std::optional<FaristolClientCredentials::Client> FaristolMcpOAuth::authenticatedClient(const QHttpHeaders &headers) const
{
    const auto token = FaristolOAuth::credential(headers, "Bearer ", secretLength);
    if (token.size() != secretLength)
        return {};
    const auto found = tokens.constFind(FaristolOAuth::digest(token));
    if (found == tokens.cend() || found->expires <= configuration.now() || found->audience != resource)
        return {};
    return found->client;
}

void FaristolMcpOAuth::prune()
{
    const auto now = configuration.now();
    codes.removeIf([now](const auto &entry) {
        return entry.value().approval.expires <= now;
    });
    tokens.removeIf([now](const auto &entry) {
        return entry.value().expires <= now;
    });
}

void FaristolMcpOAuth::revoke()
{
    ++consentGeneration;
    consentPending = false;
    codes.clear();
    tokens.clear();
}

bool FaristolMcpOAuth::enabled() const
{
    return acceptingRequests;
}

void FaristolMcpOAuth::setEnabled(bool enabled)
{
    acceptingRequests = enabled;
    if (!enabled)
        revoke();
}
