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
    };
    struct Client {
        QString id;
        std::optional<Grant> grant;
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

private:
    struct Token {
        QString clientId;
        QString secretVersion;
        Clock::time_point expires;
        QByteArray library;
        bool notesWrite;
        bool notebooksWrite;
        QUrl audience;
    };

    QVariantMap createClient(const QString &name, std::optional<Grant> grant, QString &error);
    QVariantMap writeClient(const QString &id, const QString &name, const std::optional<Grant> &grant, QString &error);
    void clearClientTokens(const QString &id);
    int retryAfter(QHostAddress peer, Clock::time_point time);

    const QString registryPath;
    Clock::time_point (*const now)();
    QHash<QByteArray, Token> tokens;
    QHash<QHostAddress, int> peerRequests;
    int totalRequests = 0;
    Clock::time_point windowEnd = Clock::time_point::min();
};
