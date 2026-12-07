#pragma once

#include "FaristolClientCredentials.h"
#include <QFuture>
#include <QHostAddress>
#include <QPointer>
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
    // The built-in public client. It is served only on a loopback listener.
    struct Registration {
        QString clientId;
        QString name;
        QUrl redirect;
    };
    // What the owner is asked to approve.
    struct ConsentRequest {
        QString clientId;
        QString name;
        // True for a client from the FaristolClientCredentials registry.
        bool registered = false;
        // The stored grant of a registered client. Empty for the public client.
        std::optional<Grant> grant;
        QHostAddress peer;
    };
    // Resolve with a grant to approve, or with nullopt to deny. For a registered client
    // only approval counts: the stored grant is used, not the returned one.
    using Consent = std::function<QFuture<std::optional<Grant>>(const ConsentRequest &)>;
    struct Configuration {
        Registration client;
        Consent requestConsent;
        Clock::time_point (*now)() = Clock::now;
    };
    // The authorization server metadata a listener advertises.
    enum class Flow {
        // client_credentials at the REST token endpoint only. No authorization endpoint.
        ClientCredentials,
        // The authorization code flow for registered clients.
        Registered,
        // Registered clients and the built-in public client. Loopback listeners only.
        RegisteredAndPublic,
    };

    // credentials must outlive every request this object serves. loopback enables the public client.
    FaristolMcpOAuth(const QUrl &origin, Configuration configuration, FaristolClientCredentials &credentials, bool loopback);
    static bool valid(const Configuration &configuration);
    // The canonical /mcp URL for an HTTPS origin. Metadata, challenges and token audiences use it.
    static QUrl resourceUrl(const QUrl &origin);
    static QByteArray challenge(const QUrl &origin, bool invalidToken);
    // Registers the discovery metadata for flow. Both routes give 404 while *enabled is false.
    static bool registerMetadataRoutes(QHttpServer &http, const QUrl &origin, Flow flow, const std::shared_ptr<const bool> &enabled);
    // Registers the authorization and token endpoints of the authorization code flow.
    static bool registerRoutes(QHttpServer &http, const std::shared_ptr<FaristolMcpOAuth> &self);
    // Resolves public-client tokens only. Registered-client tokens resolve through FaristolClientCredentials.
    std::optional<FaristolClientCredentials::Client> authenticatedClient(const QHttpHeaders &headers) const;
    Flow flow() const;
    bool enabled() const;
    void setEnabled(bool enabled);
    void revoke();

private:
    using Parameters = QHash<QByteArray, QByteArray>;
    struct Approval {
        FaristolClientCredentials::Client client;
        QUrl audience;
        Clock::time_point expires;
    };
    struct Code {
        Approval approval;
        QByteArray challenge;
        // The OAuth client_id and the exact redirect_uri of the authorization request.
        QString clientId;
        QByteArray redirect;
        // True for a registered client. Its exchange must authenticate with client_secret_basic.
        bool confidential = false;
        // The registration's secret version at approval. Rotation invalidates the code.
        QString secretVersion;
    };
    // A validated authorization request client.
    struct Client {
        QString id;
        QString name;
        QUrl redirect;
        QByteArray redirectValue;
        std::optional<FaristolClientCredentials::Registration> registration;
    };

    static QJsonObject resourceMetadata(const QUrl &origin);
    static QJsonObject serverMetadata(const QUrl &origin, Flow flow);
    std::optional<Client> client(const QByteArray &id, const QByteArray &redirect) const;
    QFuture<QHttpServerResponse> authorize(const QHttpServerRequest &request, QObject *context);
    QHttpServerResponse
    approve(const Client &client, std::optional<Grant> grant, const QByteArray &scope, const QByteArray &state, const QByteArray &challenge);
    QHttpServerResponse exchange(const QHttpServerRequest &request);
    QHttpServerResponse exchangePublic(const Parameters &params);
    QHttpServerResponse exchangeRegistered(const QHttpServerRequest &request, const Parameters &params);
    // Finds the code that params redeem for clientId, with a matching redirect, audience and PKCE verifier.
    std::optional<QHash<QByteArray, Code>::iterator> redeemable(const Parameters &params, const QString &clientId);
    void prune();

    const QUrl origin;
    const QUrl resource;
    const Configuration configuration;
    const QPointer<FaristolClientCredentials> credentials;
    const bool loopback;
    QHash<QByteArray, Code> codes;
    QHash<QByteArray, Approval> tokens;
    bool acceptingRequests = true;
    bool consentPending = false;
    quint64 consentGeneration = 0;
};
