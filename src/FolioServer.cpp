#include "FolioServer.h"
#include "FolioTlsIdentity.h"
#include <QCoreApplication>
#include <QHttpServer>
#include <QNetworkProxy>
#include <QSslCertificate>
#include <QSslServer>
#include <QSslSocket>
#include <utility>

namespace
{
QUrl httpsUrl(const QHostAddress &address, quint16 port)
{
    QUrl url;
    url.setScheme(QStringLiteral("https"));
    url.setHost(address.toString());
    url.setPort(port);
    return url;
}
} // namespace

FolioServer::FolioServer(LibraryOperations &library, Listener &listener, FolioListenerSettings settings, FolioServerPaths paths)
    : library(library)
    , listener(listener)
    , settings(std::move(settings))
    , paths(std::move(paths))
{
}

FolioServer::~FolioServer()
{
    stop();
}

QString FolioServer::start()
{
    return start(settings);
}

QString FolioServer::start(const FolioListenerSettings &settings)
{
    if (running)
        return {};
    const auto error = listener.start(library, settings, paths);
    running = error.isEmpty();
    return error;
}

void FolioServer::stop()
{
    if (running) {
        running = false;
        listener.stop();
    }
}

bool FolioServer::isRunning() const
{
    return running;
}

FolioHttpsListener::FolioHttpsListener() = default;
FolioHttpsListener::~FolioHttpsListener() = default;

QString FolioHttpsListener::start(LibraryOperations &, const FolioListenerSettings &settings, const FolioServerPaths &paths)
{
    if (httpServer)
        return {};

    const auto &address = settings.address;
    if (address.isNull() || address == QHostAddress::Any || address == QHostAddress::AnyIPv4 || address == QHostAddress::AnyIPv6 || address.isMulticast()
        || address.isBroadcast()) {
        return QCoreApplication::translate("FolioServer", "Select a specific local address for the HTTPS listener.");
    }
    if (!QSslSocket::supportsSsl())
        return QCoreApplication::translate("FolioServer", "HTTPS is unavailable. Check that the Qt TLS backend is installed.");
    auto http = std::make_unique<QHttpServer>();
    auto socket = std::make_unique<QSslServer>();
    socket->setProxy(QNetworkProxy::NoProxy);
    const auto url = httpsUrl(address, settings.port).toDisplayString();
    if (!socket->listen(address, settings.port)) {
        if (socket->serverError() == QAbstractSocket::AddressInUseError)
            return QCoreApplication::translate("FolioServer",
                                               "Cannot listen on %1. Choose a different port "
                                               "or stop the service using it.")
                .arg(url);
        return QCoreApplication::translate("FolioServer",
                                           "Cannot listen on %1. Check that the address is "
                                           "available on this device. %2")
            .arg(url, socket->errorString());
    }
    // Reserve the address before replacing its certificate. No connections are
    // handed to the HTTP server until TLS has been configured and the socket has
    // been bound.
    auto tls = settings.tls;
    if (const auto error = configureFolioTls(address, paths, tls); !error.isEmpty())
        return error;
    socket->setSslConfiguration(tls);
    if (!http->bind(socket.get()))
        return QCoreApplication::translate("FolioServer", "Could not attach the HTTP server to %1.").arg(url);
    // QHttpServer takes ownership of the bound QSslServer and its connections.
    socket.release();
    httpServer = std::move(http);
    return {};
}

void FolioHttpsListener::stop()
{
    httpServer.reset();
}

QUrl FolioHttpsListener::listeningUrl() const
{
    if (!httpServer)
        return {};
    const auto *socket = httpServer->servers().constFirst();
    return httpsUrl(socket->serverAddress(), socket->serverPort());
}

QJsonObject FolioHttpsListener::connectionSettings() const
{
    if (!httpServer)
        return {};
    const auto *socket = static_cast<const QSslServer *>(httpServer->servers().constFirst());
    const auto certificate = socket->sslConfiguration().localCertificate();
    return {{QStringLiteral("url"), listeningUrl().toString(QUrl::FullyEncoded)}, {QStringLiteral("certificate"), QString::fromLatin1(certificate.toPem())}};
}
