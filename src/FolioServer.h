#pragma once
#include "FolioApiMutation.h"
#include "FolioClientCredentials.h"
#include "FolioMcpOAuth.h"
#include <QHostAddress>
#include <QJsonObject>
#include <QSslConfiguration>
#include <QString>
#include <QUrl>
#include <functional>
#include <memory>

class LibraryOperations;
class FolioApiAccess;
class QHttpServer;

struct FolioListenerSettings {
    QHostAddress address = QHostAddress::LocalHost;
    quint16 port = 0;
    QSslConfiguration tls{};
};

struct FolioServerPaths {
    QString credentials;
    QString certificate;
    QString privateKey;
};

// The host controls when the listener serves the injected library.
class FolioServer
{
public:
    class Listener
    {
    public:
        virtual ~Listener() = default;
        // Return an empty string on success or an error with the listener stopped.
        virtual QString
        start(LibraryOperations &library, FolioClientCredentials &credentials, const FolioListenerSettings &settings, const FolioServerPaths &paths) = 0;
        virtual void stop() = 0;
    };

    // Both dependencies outlive the server. The host gives the server exclusive
    // use of its listener. Construct and use the server on the library's owning
    // thread.
    FolioServer(LibraryOperations &library, Listener &listener, FolioListenerSettings settings, FolioServerPaths paths);
    ~FolioServer();
    FolioServer(const FolioServer &) = delete;
    FolioServer &operator=(const FolioServer &) = delete;

    QString start();
    // Stop the listener before changing its settings.
    QString start(const FolioListenerSettings &settings);
    void stop();
    bool isRunning() const;
    FolioClientCredentials &clientCredentials();
    FolioApiAccess requestAccess(const QHttpHeaders &headers);
    QVariantMap createScopedClient(const QString &name, const QString &notebookId, QString &error);

private:
    LibraryOperations &library;
    Listener &listener;
    const FolioListenerSettings settings;
    const FolioServerPaths paths;
    FolioClientCredentials credentials;
    bool running = false;
};

class FolioHttpsListener final : public FolioServer::Listener
{
public:
    using MutationSink = std::function<void(const FolioApiMutation &)>;
    explicit FolioHttpsListener(MutationSink mutationSink = {});
    FolioHttpsListener(MutationSink mutationSink, FolioMcpOAuth::Configuration oauthConfiguration);
    ~FolioHttpsListener() override;

    QString
    start(LibraryOperations &library, FolioClientCredentials &credentials, const FolioListenerSettings &settings, const FolioServerPaths &paths) override;
    void stop() override;
    QUrl listeningUrl() const;
    QUrl mcpUrl() const;
    void setMcpEnabled(bool enabled);
    QJsonObject connectionSettings() const;

private:
    friend class FolioApiServerTest;
    // The disposable HTTPS fixture is the only caller that can install this route.
    using McpClientResolver = std::function<std::optional<FolioClientCredentials::Client>(const QHttpHeaders &)>;
    FolioHttpsListener(MutationSink mutationSink, McpClientResolver fixtureMcpClient);

    const MutationSink mutationSink;
    const std::optional<FolioMcpOAuth::Configuration> oauthConfiguration;
    bool mcpEnabled = true;
    std::shared_ptr<FolioMcpOAuth> mcpOAuth;
    const McpClientResolver fixtureMcpClient;
    std::unique_ptr<QHttpServer> httpServer;
};
