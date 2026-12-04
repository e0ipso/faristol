#pragma once

#include <QHash>
#include <QHostAddress>
#include <QVariant>
#include <chrono>

class QHttpHeaders;
class QHttpServerRequest;
class QHttpServerResponse;

// Use on the server's owning thread. Only registration verifiers are persisted.
class FolioClientCredentials
{
public:
    using Clock = std::chrono::steady_clock;
    explicit FolioClientCredentials(QString path, Clock::time_point (*now)() = Clock::now);

    QVariantList clients(QString &error) const;
    // The returned map includes the secret only when a new verifier was committed.
    QVariantMap createClient(const QString &name, QString &error);
    QVariantMap rotateClient(const QString &id, QString &error);
    bool revokeClient(const QString &id, QString &error);

    QHttpServerResponse exchange(const QHttpServerRequest &request);
    // Returns the active client ID, or an empty string on authentication failure.
    QString authenticateBearer(const QHttpHeaders &headers) const;
    void clearTokens();

private:
    struct Token {
        QString clientId;
        QString secretVersion;
        Clock::time_point expires;
    };

    QVariantMap writeClient(const QString &id, const QString &name, QString &error);
    void clearClientTokens(const QString &id);
    int retryAfter(QHostAddress peer, Clock::time_point time);

    const QString registryPath;
    Clock::time_point (*const now)();
    QHash<QByteArray, Token> tokens;
    QHash<QHostAddress, int> peerRequests;
    int totalRequests = 0;
    Clock::time_point windowEnd = Clock::time_point::min();
};
