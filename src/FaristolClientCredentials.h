#pragma once

#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QUrl>
#include <QVariant>
#include <chrono>
#include <optional>

class QHttpHeaders;
class QHttpServerRequest;
class QHttpServerResponse;

// Use on the server's owning thread. Only registration verifiers are persisted.
class FaristolClientCredentials : public QObject
{
public:
    struct Grant {
        QByteArray library;
        // An empty root is an explicit grant over the whole selected library.
        QString root;
        bool notesWrite = false;
        bool notebooksWrite = false;

        bool operator==(const Grant &) const = default;
    };
    struct Client {
        QString id;
        std::optional<Grant> grant;
    };
    // A registry entry without its verifier. secretVersion changes on every rotation.
    struct Registration {
        QString id;
        QString name;
        std::optional<Grant> grant;
        QString secretVersion;
    };
    enum class BasicStatus {
        Missing,
        Invalid,
        Unavailable,
        Ok
    };
    struct BasicCredentials {
        BasicStatus status = BasicStatus::Invalid;
        // Set only when status is Ok.
        Registration client;
    };
    struct IssuedToken {
        QByteArray accessToken;
        QString scope;
        int expiresIn = 0;
    };

    using Clock = std::chrono::steady_clock;
    explicit FaristolClientCredentials(QString path, Clock::time_point (*now)() = Clock::now);

    // Optionally display grant details scoped to the supplied library. Never expose registry secrets.
    QVariantList clients(QString &error, const QByteArray &library = {}) const;
    // The returned map includes the secret only when a new verifier was committed.
    QVariantMap createClient(const QString &name, QString &error);
    QVariantMap createClient(const QString &name, Grant grant, QString &error);
    bool setGrant(const QString &id, std::optional<Grant> grant, QString &error);
    QVariantMap rotateClient(const QString &id, QString &error);
    bool revokeClient(const QString &id, QString &error);

    // mcpResource is the listener's canonical /mcp URL, or empty when the listener serves no MCP.
    QHttpServerResponse exchange(const QHttpServerRequest &request, const QUrl &mcpResource);
    // An empty audience accepts only REST tokens. Otherwise the token audience must match.
    // Returns the active client ID, or an empty string on authentication failure.
    QString authenticateBearer(const QHttpHeaders &headers, const QUrl &audience) const;
    // Resolves the current registration, intersected with this token's scopes.
    std::optional<Client> authenticatedClient(const QHttpHeaders &headers, const QUrl &audience) const;
    void clearTokens();

    // Returns nullopt for a malformed or unknown ID and when the registry cannot be read.
    std::optional<Registration> registration(const QString &id) const;
    // Verifies client_secret_basic. Missing means the request has no Authorization header.
    BasicCredentials verifyBasic(const QHttpHeaders &headers) const;
    // Issues a token for an already verified client. The write flags are limited to the client's grant.
    // A non-empty family links the token to an MCP refresh token family, and the new token replaces the
    // family's previous one. The token expires at notAfter at the latest. Returns nullopt when the client
    // has no grant, no token can be generated, or less than one second remains before notAfter.
    std::optional<IssuedToken> issueToken(const Registration &client,
                                          bool notesWrite,
                                          bool notebooksWrite,
                                          const QUrl &audience,
                                          const QByteArray &family = {},
                                          std::optional<Clock::time_point> notAfter = std::nullopt);
    // Removes the access tokens of one refresh token family. An empty family matches no token.
    void clearFamilyTokens(const QByteArray &family);
    // Changes each time this process ends the client's tokens: on creation, secret rotation, revocation,
    // and when a grant is removed, added or moved to another library. A same-library grant change keeps it.
    // An MCP refresh token family ends when the value differs from the one at its code exchange.
    quint64 clientEpoch(const QString &id) const;
    // Counts one token or authorization request from peer. Returns the seconds to wait, or 0 when allowed.
    int retryAfter(const QHostAddress &peer);

private:
    struct Token {
        QString clientId;
        QString secretVersion;
        Clock::time_point expires;
        QByteArray library;
        bool notesWrite;
        bool notebooksWrite;
        QUrl audience;
        // The MCP refresh token family, or empty.
        QByteArray family;
    };

    QVariantMap createClient(const QString &name, std::optional<Grant> grant, QString &error);
    QVariantMap writeClient(const QString &id, const QString &name, const std::optional<Grant> &grant, QString &error);
    void clearClientTokens(const QString &id);
    std::optional<IssuedToken> issue(const Registration &client,
                                     const QByteArray &library,
                                     bool notesWrite,
                                     bool notebooksWrite,
                                     const QUrl &audience,
                                     const QByteArray &family = {},
                                     std::optional<Clock::time_point> notAfter = std::nullopt);
    int retryAfter(QHostAddress peer, Clock::time_point time);

    const QString registryPath;
    Clock::time_point (*const now)();
    QHash<QByteArray, Token> tokens;
    // clearClientTokens increments a client's entry. Entries are never removed, so an old value never comes back.
    QHash<QString, quint64> clientEpochs;
    QHash<QHostAddress, int> peerRequests;
    int totalRequests = 0;
    Clock::time_point windowEnd = Clock::time_point::min();
};
