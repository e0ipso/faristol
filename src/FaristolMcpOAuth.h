#pragma once

#include "FaristolClientCredentials.h"
#include <QFuture>
#include <QUrl>
#include <memory>

class QHttpServer;
class QJsonObject;

// In-memory OAuth authority for one listener. The owner supplies registration
// and consent through a local host integration. HTTP callers cannot set grants.
class FaristolMcpOAuth
{
public:
    using Grant = FaristolClientCredentials::Grant;
    using Clock = FaristolClientCredentials::Clock;
    struct Registration {
        QString clientId;
        QString name;
        QUrl redirect;
    };
    using Consent = std::function<QFuture<std::optional<Grant>>(const Registration &)>;
    struct Configuration {
        Registration client;
        Consent requestConsent;
        Clock::time_point (*now)() = Clock::now;
    };

    FaristolMcpOAuth(const QUrl &origin, Configuration configuration);
    static bool valid(const Configuration &configuration);
    static bool registerRoutes(QHttpServer &http, const std::shared_ptr<FaristolMcpOAuth> &self);
    std::optional<FaristolClientCredentials::Client> authenticatedClient(const QHttpHeaders &headers) const;
    QByteArray challenge(bool invalidToken) const;
    bool enabled() const;
    void setEnabled(bool enabled);
    void revoke();

private:
    struct Approval {
        FaristolClientCredentials::Client client;
        QUrl audience;
        Clock::time_point expires;
    };
    struct Code {
        Approval approval;
        QByteArray challenge;
    };

    QJsonObject resourceMetadata() const;
    QJsonObject serverMetadata() const;
    QFuture<QHttpServerResponse> authorize(const QHttpServerRequest &request, QObject *context);
    QHttpServerResponse exchange(const QHttpServerRequest &request);
    void prune();

    const QUrl origin;
    const QUrl resource;
    const Configuration configuration;
    QHash<QByteArray, Code> codes;
    QHash<QByteArray, Approval> tokens;
    bool acceptingRequests = true;
    bool consentPending = false;
    quint64 consentGeneration = 0;
};
