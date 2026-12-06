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
    // The canonical /mcp URL for an HTTPS origin. Metadata, challenges and token audiences use it.
    static QUrl resourceUrl(const QUrl &origin);
    static QByteArray challenge(const QUrl &origin, bool invalidToken);
    // Registers the discovery metadata. publicFlow advertises the loopback authorization code
    // flow; otherwise only client_credentials at the REST token endpoint is advertised.
    // Both routes give 404 while *enabled is false.
    static bool registerMetadataRoutes(QHttpServer &http, const QUrl &origin, bool publicFlow, const std::shared_ptr<const bool> &enabled);
    // Registers the public authorization code flow. Call it only for a loopback listener.
    static bool registerRoutes(QHttpServer &http, const std::shared_ptr<FaristolMcpOAuth> &self);
    std::optional<FaristolClientCredentials::Client> authenticatedClient(const QHttpHeaders &headers) const;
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

    static QJsonObject resourceMetadata(const QUrl &origin);
    static QJsonObject serverMetadata(const QUrl &origin, bool publicFlow);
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
