#pragma once

#include "FaristolClientCredentials.h"
#include <QFuture>
#include <QHostAddress>
#include <QList>
#include <QPointer>
#include <QUrl>
#include <memory>

class QHttpServer;
class QJsonObject;

// In-memory OAuth authority for one listener. The owner supplies registration
// and consent through a local host integration. HTTP callers cannot set grants.
// Refresh tokens are in memory too, so a restart ends every session.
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
    // The approved principal of a public client while its refresh token family lives, or nullopt after it ends.
    std::optional<FaristolClientCredentials::Client> publicClient(const QString &id) const;
    // Called with the principal ID of a public client when its refresh token family ends, revoke() included.
    using ClientEnded = std::function<void(const QString &id)>;
    void setClientEnded(ClientEnded ended);
    Flow flow() const;
    bool enabled() const;
    void setEnabled(bool enabled);
    // Ends every pending code, public access token and refresh token family, and the registered access tokens that a family issued.
    void revoke();

private:
    using Parameters = QHash<QByteArray, QByteArray>;
    struct Approval {
        FaristolClientCredentials::Client client;
        QUrl audience;
        Clock::time_point expires;
        // The refresh token family of an access token. Empty for a code.
        QByteArray family;
    };
    struct Code {
        Approval approval;
        QByteArray challenge;
        // The OAuth client_id and the exact redirect_uri of the authorization request.
        QString clientId;
        QByteArray redirect;
        // True for a registered client. Its exchange must authenticate with client_secret_basic.
        bool confidential = false;
        // The registration's secret version and FaristolClientCredentials::clientEpoch at approval.
        // Rotation, revocation, or a grant removal or library change invalidates the code, even when undone.
        QString secretVersion;
        quint64 epoch = 0;
    };
    // The refresh tokens that one authorization code exchange started. Every refresh rotates the token.
    struct Family {
        QString clientId;
        // True for a registered client. Its refresh must authenticate with client_secret_basic.
        bool confidential = false;
        // The registration's secret version at approval, and FaristolClientCredentials::clientEpoch at the
        // code exchange. A change of either ends the family.
        QString secretVersion;
        quint64 epoch = 0;
        QUrl audience;
        // The principal and grant at approval. For a registered client, the write flags are the issued scope.
        FaristolClientCredentials::Client approved;
        // The absolute end of the family. No access token of the family expires later.
        Clock::time_point expires;
        Clock::time_point lastUse;
        // The digest of the live refresh token, and of the most recent consumed ones, oldest first, for replay detection.
        QByteArray current;
        QList<QByteArray> consumed;
    };
    // A new refresh token and the digest that the server keeps.
    struct RefreshToken {
        QByteArray value;
        QByteArray key;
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
    QHttpServerResponse refresh(const QHttpServerRequest &request, const Parameters &params);
    // Issues the access token of a valid refresh at now. Once it exists, it replaces the family's previous
    // access token. It expires with the family at the latest.
    std::optional<FaristolClientCredentials::IssuedToken> refreshedToken(const QByteArray &id,
                                                                         const Family &family,
                                                                         const FaristolClientCredentials::Registration &client,
                                                                         const QByteArray &requested,
                                                                         Clock::time_point now);
    // Authenticates a registered client with client_secret_basic after the shared rate limit.
    // Returns the error response, or nullopt with client set.
    std::optional<QHttpServerResponse>
    authenticateRegistered(const QHttpServerRequest &request, const Parameters &params, FaristolClientCredentials::Registration &client);
    // Finds the code that params redeem for clientId, with a matching redirect, audience and PKCE verifier.
    std::optional<QHash<QByteArray, Code>::iterator> redeemable(const Parameters &params, const QString &clientId);
    // Return an unused family ID or refresh token. Empty or nullopt when none can be generated.
    QByteArray newFamilyId() const;
    std::optional<RefreshToken> newRefreshToken() const;
    // Stores family with first as its live refresh token. Evicts the family with the oldest last use when the store is full.
    void startFamily(const QByteArray &id, Family family, const QByteArray &first);
    // Ends a family, its refresh tokens and its live access tokens.
    void dropFamily(const QByteArray &id);
    // Removes a family's live access tokens from the store that holds them.
    void clearFamilyTokens(const QByteArray &id, bool confidential);
    void prune();

    const QUrl origin;
    const QUrl resource;
    const Configuration configuration;
    const QPointer<FaristolClientCredentials> credentials;
    const bool loopback;
    QHash<QByteArray, Code> codes;
    QHash<QByteArray, Approval> tokens;
    // Families by ID, and the family of each current or consumed refresh token digest.
    QHash<QByteArray, Family> families;
    QHash<QByteArray, QByteArray> refreshIndex;
    ClientEnded clientEnded;
    bool acceptingRequests = true;
    bool consentPending = false;
    quint64 consentGeneration = 0;
};
