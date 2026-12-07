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
constexpr auto notesScope = "notes:write";
constexpr auto notebooksScope = "notebooks:write";
// Every scope the server knows. Only registered clients receive the write scopes.
constexpr std::array supportedScopes{readScope, notesScope, notebooksScope};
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

// A 401 asks for client_secret_basic, like the REST token endpoint. retry adds Retry-After.
Response error(const QString &name, Status status = Status::BadRequest, int retry = 0)
{
    Response response(QJsonObject{{u"error"_s, name}}, status);
    auto headers = response.headers();
    if (status == Status::Unauthorized)
        headers.append(Header::WWWAuthenticate, "Basic realm=\"Faristol\"");
    if (retry > 0)
        headers.append(Header::RetryAfter, QByteArray::number(retry));
    response.setHeaders(std::move(headers));
    return noStore(std::move(response));
}

Response tokenResponse(const QByteArray &token, int expiresIn, const QString &scope)
{
    return noStore(Response(
        QJsonObject{{u"access_token"_s, QString::fromLatin1(token)}, {u"token_type"_s, u"Bearer"_s}, {u"expires_in"_s, expiresIn}, {u"scope"_s, scope}}));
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

// Registered clients: an empty request, or library:read alone, gets every granted scope.
// Otherwise the granted write scopes are limited to the requested ones. Call it with a valid request.
FaristolMcpOAuth::Grant effectiveGrant(FaristolMcpOAuth::Grant grant, const QByteArray &requested)
{
    const auto names = requested.split(' ');
    const bool everything = std::all_of(names.cbegin(), names.cend(), [](const QByteArray &name) {
        return name.isEmpty() || name == readScope;
    });
    if (!everything) {
        grant.notesWrite = grant.notesWrite && names.contains(notesScope);
        grant.notebooksWrite = grant.notebooksWrite && names.contains(notebooksScope);
    }
    return grant;
}

// RFC 8252 section 7.3: an http callback on a loopback host and any port, with a path and nothing else.
std::optional<QUrl> loopbackRedirect(const QByteArray &value)
{
    const QUrl url(QString::fromUtf8(value), QUrl::StrictMode);
    const auto host = url.host().toLower();
    const auto authority = value.indexOf("://");
    const auto path = authority < 0 ? -1 : value.indexOf('/', authority + 3);
    if (!url.isValid() || url.scheme() != u"http"_s || (host != u"127.0.0.1"_s && host != u"::1"_s && host != u"localhost"_s) || url.port() <= 0
        || url.path().isEmpty() || !url.userInfo().isEmpty() || path < 0 || value.sliced(authority + 3, path - authority - 3).contains('@') || url.hasQuery()
        || url.hasFragment()) {
        return std::nullopt;
    }
    return url;
}
}

FaristolMcpOAuth::FaristolMcpOAuth(const QUrl &origin, Configuration configuration, FaristolClientCredentials &credentials, bool loopback)
    : origin(origin)
    , resource(resourceUrl(origin))
    , configuration(std::move(configuration))
    , credentials(&credentials)
    , loopback(loopback)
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

bool FaristolMcpOAuth::registerMetadataRoutes(QHttpServer &http, const QUrl &origin, Flow flow, const std::shared_ptr<const bool> &enabled)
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
    return serve(resourceMetadataPath, resourceMetadata(origin)) && serve(serverMetadataPath, serverMetadata(origin, flow));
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

QJsonObject FaristolMcpOAuth::serverMetadata(const QUrl &origin, Flow flow)
{
    if (flow == Flow::ClientCredentials) {
        // The authorization code flow is not served on this listener.
        return {{u"issuer"_s, origin.toString(QUrl::FullyEncoded)},
                {u"token_endpoint"_s, atPath(origin, clientCredentialsTokenPath).toString(QUrl::FullyEncoded)},
                {u"grant_types_supported"_s, QJsonArray{u"client_credentials"_s}},
                {u"token_endpoint_auth_methods_supported"_s, QJsonArray{u"client_secret_basic"_s}},
                {u"scopes_supported"_s, supportedScopeArray()}};
    }
    // One token endpoint serves every advertised grant and authentication method.
    const auto authMethods = flow == Flow::RegisteredAndPublic ? QJsonArray{u"none"_s, u"client_secret_basic"_s} : QJsonArray{u"client_secret_basic"_s};
    return {{u"issuer"_s, origin.toString(QUrl::FullyEncoded)},
            {u"authorization_endpoint"_s, atPath(origin, authorizePath).toString(QUrl::FullyEncoded)},
            {u"token_endpoint"_s, atPath(origin, tokenPath).toString(QUrl::FullyEncoded)},
            {u"scopes_supported"_s, supportedScopeArray()},
            {u"response_types_supported"_s, QJsonArray{u"code"_s}},
            {u"grant_types_supported"_s, QJsonArray{u"authorization_code"_s, u"client_credentials"_s}},
            {u"token_endpoint_auth_methods_supported"_s, authMethods},
            {u"code_challenge_methods_supported"_s, QJsonArray{u"S256"_s}},
            {u"authorization_response_iss_parameter_supported"_s, true}};
}

QByteArray FaristolMcpOAuth::challenge(const QUrl &origin, bool invalidToken)
{
    return QByteArray("Bearer ") + (invalidToken ? "error=\"invalid_token\", " : "") + "resource_metadata=\"" + atPath(origin, resourceMetadataPath).toEncoded()
        + "\", scope=\"" + readScope + '"';
}

std::optional<FaristolMcpOAuth::Client> FaristolMcpOAuth::client(const QByteArray &id, const QByteArray &redirect) const
{
    const auto &builtIn = configuration.client;
    if (id == builtIn.clientId.toUtf8()) {
        // The public client has no secret, so its code goes only to the configured loopback redirect.
        if (!loopback || redirect != builtIn.redirect.toEncoded())
            return std::nullopt;
        return Client{builtIn.clientId, builtIn.name, builtIn.redirect, redirect, std::nullopt};
    }
    auto registration = credentials ? credentials->registration(QString::fromUtf8(id)) : std::nullopt;
    const auto target = loopbackRedirect(redirect);
    if (!registration || !registration->grant || !target)
        return std::nullopt;
    return Client{registration->id, registration->name, *target, redirect, std::move(registration)};
}

QFuture<Response> FaristolMcpOAuth::authorize(const QHttpServerRequest &request, QObject *context)
{
    if (!enabled())
        return QtFuture::makeReadyValueFuture(Response(Status::NotFound));
    if (const auto status = faristolMcpHostStatus(request.headers(), origin); status != Status::Ok)
        return QtFuture::makeReadyValueFuture(Response(status));
    const auto query = request.url().query(QUrl::FullyEncoded).toLatin1();
    const auto params = query.size() <= maxParametersSize ? FaristolOAuth::formParameters(query) : std::nullopt;
    if (!params)
        return QtFuture::makeReadyValueFuture(error(u"invalid_request"_s));
    const auto clientId = params->value("client_id");
    if (clientId != configuration.client.clientId.toUtf8()) {
        // Any peer can reach a registered client's prompt. Limit requests before the registry is read.
        if (!credentials)
            return QtFuture::makeReadyValueFuture(error(u"temporarily_unavailable"_s, Status::ServiceUnavailable, 1));
        if (const auto retry = credentials->retryAfter(request.remoteAddress()); retry > 0)
            return QtFuture::makeReadyValueFuture(error(u"rate_limited"_s, Status::TooManyRequests, retry));
    }
    // An unknown client or an unsafe redirect gets an error page, never a redirect.
    const auto client = this->client(clientId, params->value("redirect_uri"));
    if (!client)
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
        return QtFuture::makeReadyValueFuture(redirect(client->redirect, state, origin, "error", "temporarily_unavailable"));

    consentPending = true;
    const auto generation = consentGeneration;
    const auto registration = client->registration;
    const ConsentRequest consent{client->id,
                                 client->name,
                                 registration.has_value(),
                                 registration ? registration->grant : std::nullopt,
                                 request.remoteAddress()};
    return configuration.requestConsent(consent)
        .onCanceled(context,
                    [] {
                        return std::optional<Grant>();
                    })
        .then(context, [this, client = *client, requestedScope, state, challenge, generation](std::optional<Grant> grant) {
            if (generation != consentGeneration)
                return redirect(client.redirect, state, origin, "error", "access_denied");
            consentPending = false;
            return approve(client, std::move(grant), requestedScope, state, challenge);
        });
}

Response
FaristolMcpOAuth::approve(const Client &client, std::optional<Grant> grant, const QByteArray &scope, const QByteArray &state, const QByteArray &challenge)
{
    const auto fail = [&](const QByteArray &reason) {
        return redirect(client.redirect, state, origin, "error", reason);
    };
    if (!grant)
        return fail("access_denied");
    Code code{{}, challenge, client.id, client.redirectValue, client.registration.has_value(), {}};
    if (const auto &approved = client.registration) {
        // The stored grant is authoritative. Deny when the client was rotated, revoked or moved to
        // another library while the owner decided.
        const auto current = credentials ? credentials->registration(client.id) : std::nullopt;
        if (!current || !current->grant || current->secretVersion != approved->secretVersion || current->grant->library != approved->grant->library)
            return fail("access_denied");
        code.approval.client = {client.id, effectiveGrant(*current->grant, scope)};
        code.secretVersion = current->secretVersion;
    } else {
        if (grant->library.isEmpty() || (!grant->root.isEmpty() && !LibrarySource::validResourceId(grant->root)))
            return fail("access_denied");
        grant->notesWrite = false;
        grant->notebooksWrite = false;
        // Give each approval a separate principal for scoped pagination.
        const auto id = FaristolOAuth::randomHex(secretLength / 2);
        if (id.isEmpty())
            return fail("server_error");
        code.approval.client = {QString::fromLatin1(id), std::move(grant)};
    }
    const auto value = FaristolOAuth::randomHex(secretLength / 2);
    const auto key = FaristolOAuth::digest(value);
    if (value.isEmpty() || codes.contains(key))
        return fail("server_error");
    code.approval.audience = resource;
    code.approval.expires = configuration.now() + codeLifetime;
    codes.insert(key, std::move(code));
    return redirect(client.redirect, state, origin, "code", value);
}

QHttpServerResponse FaristolMcpOAuth::exchange(const QHttpServerRequest &request)
{
    if (!enabled())
        return Response(Status::NotFound);
    if (const auto status = faristolMcpHostStatus(request.headers(), origin); status != Status::Ok)
        return Response(status);
    const auto headers = request.headers();
    const auto types = headers.values(Header::ContentType);
    if (request.url().hasQuery() || request.body().size() > maxParametersSize || types.size() != 1
        || types.constFirst().split(';').constFirst().trimmed().toLower() != "application/x-www-form-urlencoded") {
        return error(u"invalid_request"_s);
    }
    const auto params = FaristolOAuth::formParameters(request.body());
    // No client_secret_post: a confidential client authenticates with client_secret_basic only.
    if (!params || params->contains("client_secret"))
        return error(u"invalid_request"_s);
    const auto grantType = params->value("grant_type");
    if (grantType == "client_credentials") {
        // The advertised token endpoint serves every advertised grant. exchange() applies its own rate limit.
        return credentials ? credentials->exchange(request, resource) : error(u"temporarily_unavailable"_s, Status::ServiceUnavailable, 1);
    }
    if (grantType != "authorization_code")
        return error(u"unsupported_grant_type"_s);
    return headers.contains(Header::Authorization) ? exchangeRegistered(request, *params) : exchangePublic(*params);
}

QHttpServerResponse FaristolMcpOAuth::exchangePublic(const Parameters &params)
{
    const auto &clientId = configuration.client.clientId;
    if (!loopback || params.value("client_id") != clientId.toUtf8())
        return error(u"invalid_client"_s);
    if (!validAudience(params.value("resource"), resource))
        return error(u"invalid_target"_s);
    const auto found = redeemable(params, clientId);
    if (!found || (*found)->confidential)
        return error(u"invalid_grant"_s);

    const auto token = FaristolOAuth::randomHex(secretLength / 2);
    const auto key = FaristolOAuth::digest(token);
    if (token.isEmpty() || tokens.contains(key))
        return error(u"server_error"_s, Status::ServiceUnavailable);
    auto approval = std::move((*found)->approval);
    codes.erase(*found);
    approval.expires = configuration.now() + tokenLifetime;
    tokens.insert(key, std::move(approval));
    return tokenResponse(token, tokenLifetimeSeconds, QString::fromLatin1(readScope));
}

QHttpServerResponse FaristolMcpOAuth::exchangeRegistered(const QHttpServerRequest &request, const Parameters &params)
{
    if (!credentials)
        return error(u"temporarily_unavailable"_s, Status::ServiceUnavailable, 1);
    if (const auto retry = credentials->retryAfter(request.remoteAddress()); retry > 0)
        return error(u"rate_limited"_s, Status::TooManyRequests, retry);
    const auto basic = credentials->verifyBasic(request.headers());
    if (basic.status == FaristolClientCredentials::BasicStatus::Unavailable)
        return error(u"temporarily_unavailable"_s, Status::ServiceUnavailable, 1);
    if (basic.status != FaristolClientCredentials::BasicStatus::Ok)
        return error(u"invalid_client"_s, Status::Unauthorized);
    const auto &client = basic.client;
    if (params.contains("client_id") && params.value("client_id") != client.id.toUtf8())
        return error(u"invalid_client"_s, Status::Unauthorized);
    if (!validAudience(params.value("resource"), resource))
        return error(u"invalid_target"_s);
    const auto found = redeemable(params, client.id);
    if (!found || !(*found)->confidential)
        return error(u"invalid_grant"_s);

    // verifyBasic read the registry just now. Rotation, revocation or a library change since approval invalidates the code.
    const auto approved = (*found)->approval.client.grant;
    if ((*found)->secretVersion != client.secretVersion || !client.grant || !approved || client.grant->library != approved->library) {
        codes.erase(*found);
        return error(u"invalid_grant"_s);
    }
    const auto issued = credentials->issueToken(client, approved->notesWrite, approved->notebooksWrite, resource);
    if (!issued)
        return error(u"server_error"_s, Status::ServiceUnavailable);
    codes.erase(*found);
    return tokenResponse(issued->accessToken, issued->expiresIn, issued->scope);
}

std::optional<QHash<QByteArray, FaristolMcpOAuth::Code>::iterator> FaristolMcpOAuth::redeemable(const Parameters &params, const QString &clientId)
{
    const auto code = params.value("code");
    const auto verifier = params.value("code_verifier");
    if (code.size() != secretLength || !validPkce(verifier, 43, 128))
        return std::nullopt;
    prune();
    const auto found = codes.find(FaristolOAuth::digest(code));
    if (found == codes.end() || found->clientId != clientId || found->redirect != params.value("redirect_uri"))
        return std::nullopt;
    const auto actual = FaristolOAuth::digest(verifier).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    if (found->approval.audience != resource || actual.size() != found->challenge.size()
        || CRYPTO_memcmp(actual.constData(), found->challenge.constData(), actual.size()) != 0)
        return std::nullopt;
    return found;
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

FaristolMcpOAuth::Flow FaristolMcpOAuth::flow() const
{
    return loopback ? Flow::RegisteredAndPublic : Flow::Registered;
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
