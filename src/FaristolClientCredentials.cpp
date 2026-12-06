#include "FaristolClientCredentials.h"
#include "FaristolOAuth.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QHttpServerRequest>
#include <QHttpServerResponse>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMessageAuthenticationCode>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>
#include <openssl/crypto.h>
#include <optional>
#include <unistd.h>
#include <utility>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace
{
constexpr auto tokenLifetime = 900s;
constexpr auto requestWindow = 60s;
constexpr int requestsPerPeer = 10;
constexpr int requestsPerWindow = 120;
constexpr qsizetype maxFormSize = 4096;
constexpr qsizetype maxRegistrySize = 1024 * 1024;
constexpr qsizetype maxNameSize = 128;
constexpr auto privateFile = QFile::ReadOwner | QFile::WriteOwner;
constexpr auto privateDirectory = privateFile | QFile::ExeOwner;
constexpr auto sharedPermissions = QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;
constexpr auto clientIdBytes = 16;
constexpr auto saltBytes = 16;
constexpr auto secretBytes = 32;
constexpr auto readScope = "library:read";
constexpr auto notesScope = "notes:write";
constexpr auto notebooksScope = "notebooks:write";
using Grant = FaristolClientCredentials::Grant;

struct CredentialMessages {
    Q_DECLARE_TR_FUNCTIONS(FaristolClientCredentials)
};

QString registryError()
{
    return CredentialMessages::tr("Faristol cannot access its client registry. Check that the file is valid and Faristol can read and write it privately.");
}

bool isPrivate(const QFileInfo &info)
{
    return !info.isSymLink() && info.ownerId() == geteuid() && !(info.permissions() & sharedPermissions);
}

bool isHex(const QString &value, qsizetype bytes)
{
    const auto hex = value.toLatin1();
    return hex.size() == bytes * 2 && QString::fromLatin1(QByteArray::fromHex(hex).toHex()) == value;
}

bool validGrant(const Grant &grant)
{
    return !grant.library.isEmpty() && (grant.root.isEmpty() || isHex(grant.root, clientIdBytes));
}

QJsonObject storedGrant(const Grant &grant)
{
    return {{u"library"_s, QString::fromLatin1(grant.library.toHex())},
            {u"root"_s, grant.root},
            {u"notesWrite"_s, grant.notesWrite},
            {u"notebooksWrite"_s, grant.notebooksWrite}};
}

std::optional<Grant> readGrant(const QJsonValue &value)
{
    const auto grant = value.toObject();
    const auto identity = grant.value(u"library"_s).toString().toLatin1();
    const auto library = QByteArray::fromHex(identity);
    if (identity != library.toHex() || !grant.value(u"root"_s).isString() || !grant.value(u"notesWrite"_s).isBool()
        || !grant.value(u"notebooksWrite"_s).isBool())
        return std::nullopt;
    Grant result{library, grant.value(u"root"_s).toString(), grant.value(u"notesWrite"_s).toBool(), grant.value(u"notebooksWrite"_s).toBool()};
    return validGrant(result) ? std::optional(result) : std::nullopt;
}

class ClientRegistry
{
public:
    explicit ClientRegistry(const QString &path)
        : file(path)
        , lock(path + u".lock"_s)
    {
    }

    bool lockForWrite()
    {
        const auto parent = file.absoluteDir();
        const auto parentInfo = QFileInfo(parent.absolutePath());
        return file.isAbsolute() && QDir().mkpath(parent.absolutePath(), privateDirectory) && isPrivate(parentInfo) && lock.tryLock() && read();
    }

    bool read()
    {
        if (!file.isAbsolute())
            return false;
        const QFileInfo parent(file.absolutePath());
        if ((parent.exists() || parent.isSymLink()) && (!parent.isDir() || !isPrivate(parent)))
            return false;
        if (!file.exists() && !file.isSymLink())
            return true;
        QFile in(file.filePath());
        if (!file.isFile() || !isPrivate(file) || !in.open(QIODevice::ReadOnly))
            return false;
        const auto data = in.read(maxRegistrySize + 1);
        if (data.size() > maxRegistrySize || in.error() != QFile::NoError)
            return false;
        const auto root = QJsonDocument::fromJson(data).object();
        const auto entries = root.value(u"clients"_s);
        if (root.value(u"version"_s).toInt() != 1 || !entries.isObject())
            return false;
        clients = entries.toObject();
        for (auto it = clients.constBegin(); it != clients.constEnd(); ++it) {
            const auto client = it.value().toObject();
            const auto name = client.value(u"name"_s).toString();
            if (!isHex(it.key(), clientIdBytes) || name.trimmed().isEmpty() || name.size() > maxNameSize
                || !isHex(client.value(u"salt"_s).toString(), saltBytes)
                || !isHex(client.value(u"verifier"_s).toString(), QCryptographicHash::hashLength(QCryptographicHash::Sha256))
                || (client.contains(u"grant"_s) && !readGrant(client.value(u"grant"_s)))) {
                return false;
            }
        }
        return true;
    }

    bool save() const
    {
        const auto data = QJsonDocument(QJsonObject{{u"version"_s, 1}, {u"clients"_s, clients}}).toJson();
        QSaveFile out(file.filePath());
        return data.size() <= maxRegistrySize && out.open(QIODevice::WriteOnly) && out.setPermissions(privateFile) && out.write(data) == data.size()
            && out.commit();
    }

    QJsonObject clients;

private:
    QFileInfo file;
    QLockFile lock;
};

QByteArray secretVerifier(QByteArrayView secret, const QByteArray &saltHex)
{
    // Faristol generates 256-bit secrets. A salted SHA-256 HMAC provides a
    // fixed-length verifier for these random values.
    return QMessageAuthenticationCode::hash(secret, QByteArray::fromHex(saltHex), QCryptographicHash::Sha256).toHex();
}

std::optional<QHash<QByteArray, QByteArray>> tokenForm(const QHttpServerRequest &request)
{
    const auto types = request.headers().values(QHttpHeaders::WellKnownHeader::ContentType);
    if (types.size() != 1 || types.constFirst().split(';').constFirst().trimmed().toLower() != "application/x-www-form-urlencoded" || request.url().hasQuery()
        || request.body().size() > maxFormSize)
        return std::nullopt;

    const auto params = FaristolOAuth::formParameters(request.body());
    if (!params)
        return std::nullopt;
    for (const auto &name : params->keys()) {
        if (name != "grant_type" && name != "scope" && name != "resource")
            return std::nullopt;
    }
    return params;
}

using Status = QHttpServerResponse::StatusCode;

QHttpServerResponse tokenResponse(Status status, const QJsonObject &body, int retry = 0)
{
    QHttpServerResponse response(body, status);
    auto headers = response.headers();
    headers.append(QHttpHeaders::WellKnownHeader::CacheControl, "no-store");
    headers.append(QHttpHeaders::WellKnownHeader::Pragma, "no-cache");
    headers.append("X-Request-ID", QUuid::createUuid().toByteArray(QUuid::WithoutBraces));
    if (status == Status::Unauthorized)
        headers.append(QHttpHeaders::WellKnownHeader::WWWAuthenticate, "Basic realm=\"Faristol\"");
    if (retry > 0)
        headers.append(QHttpHeaders::WellKnownHeader::RetryAfter, QByteArray::number(retry));
    response.setHeaders(std::move(headers));
    return response;
}

QHttpServerResponse tokenError(Status status, const QString &error, int retry = 0)
{
    return tokenResponse(status, {{u"error"_s, error}}, retry);
}
} // namespace

FaristolClientCredentials::FaristolClientCredentials(QString path, Clock::time_point (*now)())
    : registryPath(std::move(path))
    , now(now)
{
}

QVariantList FaristolClientCredentials::clients(QString &error, const QByteArray &library) const
{
    ClientRegistry registry(registryPath);
    if (!registry.read()) {
        error = registryError();
        return {};
    }
    QVariantList list;
    for (auto it = registry.clients.constBegin(); it != registry.clients.constEnd(); ++it) {
        const auto client = it.value().toObject();
        QVariantMap summary{{u"id"_s, it.key()}, {u"name"_s, client.value(u"name"_s).toString()}};
        if (!library.isEmpty()) {
            const auto grant = readGrant(client.value(u"grant"_s));
            if (grant && grant->library == library) {
                summary.insert(u"grant"_s,
                               QVariantMap{{u"root"_s, grant->root}, {u"notesWrite"_s, grant->notesWrite}, {u"notebooksWrite"_s, grant->notebooksWrite}});
            }
        }
        list.append(summary);
    }
    error.clear();
    return list;
}

QVariantMap FaristolClientCredentials::createClient(const QString &name, QString &error)
{
    return createClient(name, std::nullopt, error);
}

QVariantMap FaristolClientCredentials::createClient(const QString &name, Grant grant, QString &error)
{
    return createClient(name, std::optional(std::move(grant)), error);
}

QVariantMap FaristolClientCredentials::createClient(const QString &name, std::optional<Grant> grant, QString &error)
{
    const auto trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > maxNameSize) {
        error = CredentialMessages::tr("Use a name between 1 and %1 characters for the client.").arg(maxNameSize);
        return {};
    }
    if (grant && !validGrant(*grant)) {
        error = CredentialMessages::tr("Choose a valid library and notebook for the client.");
        return {};
    }
    const auto id = QString::fromLatin1(FaristolOAuth::randomHex(clientIdBytes));
    if (id.isEmpty()) {
        error = CredentialMessages::tr("Faristol could not generate client credentials.");
        return {};
    }
    return writeClient(id, trimmed, grant, error);
}

QVariantMap FaristolClientCredentials::rotateClient(const QString &id, QString &error)
{
    return writeClient(id, {}, std::nullopt, error);
}

QVariantMap FaristolClientCredentials::writeClient(const QString &id, const QString &name, const std::optional<Grant> &grant, QString &error)
{
    ClientRegistry registry(registryPath);
    if (!registry.lockForWrite()) {
        error = registryError();
        return {};
    }
    auto record = registry.clients.value(id).toObject();
    if (name.isEmpty() && record.isEmpty()) {
        error = CredentialMessages::tr("The client no longer exists.");
        return {};
    }
    const auto secret = FaristolOAuth::randomHex(secretBytes);
    const auto salt = FaristolOAuth::randomHex(saltBytes);
    if (secret.isEmpty() || salt.isEmpty() || (!name.isEmpty() && !record.isEmpty())) {
        error = CredentialMessages::tr("Faristol could not generate client credentials.");
        return {};
    }
    if (!name.isEmpty())
        record.insert(u"name"_s, name);
    if (grant)
        record.insert(u"grant"_s, storedGrant(*grant));
    record.insert(u"salt"_s, QString::fromLatin1(salt));
    record.insert(u"verifier"_s, QString::fromLatin1(secretVerifier(secret, salt)));
    registry.clients.insert(id, record);
    if (!registry.save()) {
        error = registryError();
        return {};
    }
    clearClientTokens(id);
    error.clear();
    return {{u"id"_s, id}, {u"name"_s, record.value(u"name"_s).toString()}, {u"secret"_s, QString::fromLatin1(secret)}};
}

bool FaristolClientCredentials::setGrant(const QString &id, std::optional<Grant> grant, QString &error)
{
    ClientRegistry registry(registryPath);
    if (!registry.lockForWrite()) {
        error = registryError();
        return false;
    }
    auto record = registry.clients.value(id).toObject();
    if (record.isEmpty() || (grant && !validGrant(*grant))) {
        error = CredentialMessages::tr("The client or the selected grant is invalid.");
        return false;
    }
    const auto previous = readGrant(record.value(u"grant"_s));
    if (grant)
        record.insert(u"grant"_s, storedGrant(*grant));
    else
        record.remove(u"grant"_s);
    registry.clients.insert(id, record);
    if (!registry.save()) {
        error = registryError();
        return false;
    }
    if (!previous || !grant || previous->library != grant->library)
        clearClientTokens(id);
    error.clear();
    return true;
}

bool FaristolClientCredentials::revokeClient(const QString &id, QString &error)
{
    ClientRegistry registry(registryPath);
    if (!registry.lockForWrite()) {
        error = registryError();
        return false;
    }
    if (registry.clients.contains(id)) {
        registry.clients.remove(id);
        if (!registry.save()) {
            error = registryError();
            return false;
        }
    }
    clearClientTokens(id);
    error.clear();
    return true;
}

QHttpServerResponse FaristolClientCredentials::exchange(const QHttpServerRequest &request, const QUrl &mcpResource)
{
    const auto time = now();
    if (const auto retry = retryAfter(request.remoteAddress(), time); retry > 0)
        return tokenError(Status::TooManyRequests, u"rate_limited"_s, retry);

    const auto form = tokenForm(request);
    if (!form || form->value("grant_type").isEmpty())
        return tokenError(Status::BadRequest, u"invalid_request"_s);
    if (form->value("grant_type") != "client_credentials")
        return tokenError(Status::BadRequest, u"unsupported_grant_type"_s);

    const auto basic = QByteArray::fromBase64Encoding(FaristolOAuth::credential(request.headers(), "Basic ", 512), QByteArray::AbortOnBase64DecodingErrors);
    const auto sep = basic.decoded.indexOf(':');
    if (!basic || sep < 1)
        return tokenError(Status::Unauthorized, u"invalid_client"_s);
    const auto id = FaristolOAuth::decodeFormValue(basic.decoded.first(sep));
    const auto secret = FaristolOAuth::decodeFormValue(basic.decoded.sliced(sep + 1));
    if (!id || id->size() != clientIdBytes * 2 || !secret || secret->size() != secretBytes * 2)
        return tokenError(Status::Unauthorized, u"invalid_client"_s);

    ClientRegistry registry(registryPath);
    if (!registry.read())
        return tokenError(Status::ServiceUnavailable, u"temporarily_unavailable"_s, 1);
    const auto clientId = QString::fromLatin1(*id);
    const auto client = registry.clients.value(clientId).toObject();
    const auto salt = client.value(u"salt"_s).toString();
    const auto stored = client.value(u"verifier"_s).toString().toLatin1();
    const auto supplied = secretVerifier(*secret, salt.toLatin1());
    if (stored.isEmpty() || supplied.size() != stored.size() || CRYPTO_memcmp(stored.constData(), supplied.constData(), stored.size()) != 0)
        return tokenError(Status::Unauthorized, u"invalid_client"_s);

    const auto grant = readGrant(client.value(u"grant"_s));
    const auto requestedScope = form->value("scope");
    const auto scopes = requestedScope.split(' ');
    const bool notes = grant && grant->notesWrite && (requestedScope.isEmpty() || scopes.contains(notesScope));
    const bool notebooks = grant && grant->notebooksWrite && (requestedScope.isEmpty() || scopes.contains(notebooksScope));
    if (!requestedScope.isEmpty() && (!scopes.contains(readScope) || !std::all_of(scopes.cbegin(), scopes.cend(), [notes, notebooks](const auto &name) {
            return name == readScope || (notes && name == notesScope) || (notebooks && name == notebooksScope);
        })))
        return tokenError(Status::BadRequest, u"invalid_scope"_s);

    QUrl audience;
    if (form->contains("resource")) {
        // RFC 8707: accept only the listener's canonical /mcp URL, compared strictly.
        const auto requested = QUrl::fromEncoded(form->value("resource"), QUrl::StrictMode);
        if (mcpResource.isEmpty() || !requested.isValid() || requested != mcpResource)
            return tokenError(Status::BadRequest, u"invalid_target"_s);
        audience = mcpResource;
    }

    tokens.removeIf([time](auto it) {
        return it.value().expires <= time;
    });
    const auto token = FaristolOAuth::randomHex(secretBytes);
    const auto digest = FaristolOAuth::digest(token);
    if (token.isEmpty() || tokens.contains(digest))
        return tokenError(Status::ServiceUnavailable, u"temporarily_unavailable"_s, 1);
    tokens.insert(digest, {clientId, salt, now() + tokenLifetime, grant ? grant->library : QByteArray(), notes, notebooks, audience});
    QString scope = QString::fromLatin1(readScope);
    if (notes)
        scope += u" notes:write"_s;
    if (notebooks)
        scope += u" notebooks:write"_s;
    return tokenResponse(
        Status::Ok,
        {{u"access_token"_s, QString::fromLatin1(token)}, {u"token_type"_s, u"Bearer"_s}, {u"expires_in"_s, int(tokenLifetime.count())}, {u"scope"_s, scope}});
}

QString FaristolClientCredentials::authenticateBearer(const QHttpHeaders &headers, const QUrl &audience) const
{
    const auto client = authenticatedClient(headers, audience);
    return client ? client->id : QString();
}

std::optional<FaristolClientCredentials::Client> FaristolClientCredentials::authenticatedClient(const QHttpHeaders &headers, const QUrl &audience) const
{
    const auto token = FaristolOAuth::credential(headers, "Bearer ", secretBytes * 2 + 8);
    if (token.size() != secretBytes * 2)
        return {};
    const auto match = tokens.constFind(FaristolOAuth::digest(token));
    if (match == tokens.cend() || match->expires <= now() || match->audience != audience)
        return {};
    ClientRegistry registry(registryPath);
    if (!registry.read())
        return {};
    const auto registration = registry.clients.value(match->clientId).toObject();
    if (registration.value(u"salt"_s).toString() != match->secretVersion)
        return std::nullopt;
    auto grant = readGrant(registration.value(u"grant"_s));
    if (grant && grant->library != match->library)
        grant.reset();
    if (grant) {
        grant->notesWrite &= match->notesWrite;
        grant->notebooksWrite &= match->notebooksWrite;
    }
    return Client{match->clientId, grant};
}

void FaristolClientCredentials::clearTokens()
{
    tokens.clear();
}

void FaristolClientCredentials::clearClientTokens(const QString &id)
{
    tokens.removeIf([&id](auto it) {
        return it.value().clientId == id;
    });
}

int FaristolClientCredentials::retryAfter(QHostAddress peer, Clock::time_point time)
{
    if (time >= windowEnd) {
        peerRequests.clear();
        totalRequests = 0;
        windowEnd = time + requestWindow;
    }
    bool ipv4 = false;
    const auto address = peer.toIPv4Address(&ipv4);
    if (ipv4)
        peer.setAddress(address);
    else
        peer.setScopeId({});

    if (totalRequests >= requestsPerWindow || peerRequests.value(peer) >= requestsPerPeer)
        return int(std::chrono::ceil<std::chrono::seconds>(windowEnd - time).count());
    ++peerRequests[peer];
    ++totalRequests;
    return 0;
}
