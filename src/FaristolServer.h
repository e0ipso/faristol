#pragma once
#include "FaristolApiMutation.h"
#include "FaristolClientCredentials.h"
#include "FaristolMcpOAuth.h"
#include <QHostAddress>
#include <QJsonObject>
#include <QSslConfiguration>
#include <QString>
#include <QUrl>
#include <functional>
#include <memory>

class LibraryOperations;
class FaristolApiAccess;
class FaristolTransferTickets;
class QHttpServer;

struct FaristolListenerSettings {
    QHostAddress address = QHostAddress::LocalHost;
    quint16 port = 0;
    QSslConfiguration tls{};
};

struct FaristolServerPaths {
    QString credentials;
    QString certificate;
    QString privateKey;
};

// The host controls when the listener serves the injected library.
class FaristolServer
{
public:
    class Listener
    {
    public:
        virtual ~Listener() = default;
        // Return an empty string on success or an error with the listener stopped.
        virtual QString start(LibraryOperations &library,
                              FaristolClientCredentials &credentials,
                              const FaristolListenerSettings &settings,
                              const FaristolServerPaths &paths) = 0;
        virtual void stop() = 0;
    };

    // Both dependencies outlive the server. The host gives the server exclusive
    // use of its listener. Construct and use the server on the library's owning
    // thread.
    FaristolServer(LibraryOperations &library, Listener &listener, FaristolListenerSettings settings, FaristolServerPaths paths);
    ~FaristolServer();
    FaristolServer(const FaristolServer &) = delete;
    FaristolServer &operator=(const FaristolServer &) = delete;

    QString start();
    // Stop the listener before changing its settings.
    QString start(const FaristolListenerSettings &settings);
    void stop();
    bool isRunning() const;
    FaristolClientCredentials &clientCredentials();
    FaristolApiAccess requestAccess(const QHttpHeaders &headers);
    QVariantMap createScopedClient(const QString &name, const QString &notebookId, QString &error);

private:
    LibraryOperations &library;
    Listener &listener;
    const FaristolListenerSettings settings;
    const FaristolServerPaths paths;
    FaristolClientCredentials credentials;
    bool running = false;
};

class FaristolHttpsListener final : public FaristolServer::Listener
{
public:
    using MutationSink = std::function<void(const FaristolApiMutation &)>;
    explicit FaristolHttpsListener(MutationSink mutationSink = {});
    FaristolHttpsListener(MutationSink mutationSink, FaristolMcpOAuth::Configuration oauthConfiguration);
    ~FaristolHttpsListener() override;

    QString start(LibraryOperations &library,
                  FaristolClientCredentials &credentials,
                  const FaristolListenerSettings &settings,
                  const FaristolServerPaths &paths) override;
    void stop() override;
    QUrl listeningUrl() const;
    QUrl mcpUrl() const;
    void setMcpEnabled(bool enabled);
    QJsonObject connectionSettings() const;

private:
    friend class FaristolApiServerTest;
    // The disposable HTTPS fixture is the only caller that can install this route.
    using McpClientResolver = std::function<std::optional<FaristolClientCredentials::Client>(const QHttpHeaders &)>;
    FaristolHttpsListener(MutationSink mutationSink, McpClientResolver fixtureMcpClient);

    const MutationSink mutationSink;
    const std::optional<FaristolMcpOAuth::Configuration> oauthConfiguration;
    // Shared with every MCP route. MCP routes give 404 while it is false.
    const std::shared_ptr<bool> mcpEnabled = std::make_shared<bool>(true);
    // The public authorization code flow runs only when this returns true for the listener address.
    // FaristolApiServerTest replaces it before start() to run the non-loopback paths on 127.0.0.1.
    std::function<bool(const QHostAddress &)> isLoopback = [](const QHostAddress &address) {
        return address.isLoopback();
    };
    std::shared_ptr<FaristolMcpOAuth> mcpOAuth;
    // The single-use tickets of the attachment transfer endpoints. Null while the listener serves no MCP.
    std::shared_ptr<FaristolTransferTickets> transferTickets;
    const McpClientResolver fixtureMcpClient;
    // The canonical /mcp URL of the running listener, or empty when it serves no MCP.
    QUrl mcpResource;
    std::unique_ptr<QHttpServer> httpServer;
};
