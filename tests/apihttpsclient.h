#pragma once

// An HTTPS client of Faristol's API for tests. It trusts only the certificate of the listener, sends
// any method with the API's Idempotency-Key and If-Match headers, and waits for the answer with the
// event loop running, so the listener and the backend keep working while it waits.

#include <QByteArray>
#include <QDebug>
#include <QEventLoop>
#include <QHttpHeaders>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVariantMap>
#include <memory>

namespace FaristolTest
{
struct HttpsResponse {
    int status = 0;
    QJsonObject body;
    QByteArray etag;
    QByteArray bytes;
    QByteArray noteEtag;
    QByteArray connection;
};

class FixtureHttpsClient
{
public:
    explicit FixtureHttpsClient(const QJsonObject &connection)
        : origin(connection.value(QStringLiteral("url")).toString())
        , trust(connection.value(QStringLiteral("certificate")).toString().toLatin1())
    {
        network.setProxy(QNetworkProxy::NoProxy);
    }

    // `headers` adds request headers, such as the MCP ones.
    HttpsResponse send(const QByteArray &method,
                       const QString &path,
                       const QUrlQuery &query = {},
                       const QByteArray &body = {},
                       const QByteArray &key = {},
                       const QByteArray &revision = {},
                       const QByteArray &contentType = {},
                       const QHttpHeaders &headers = {})
    {
        if (origin.scheme() != QStringLiteral("https") || trust.isNull())
            return {};
        auto url = origin;
        url.setPath(path);
        url.setQuery(query);
        QNetworkRequest request(url);
        request.setHeaders(headers);
        auto tls = QSslConfiguration::defaultConfiguration();
        tls.setCaCertificates({trust});
        tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
        request.setSslConfiguration(tls);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        if (!authorization.isEmpty())
            request.setRawHeader("Authorization", authorization);
        if (!body.isEmpty()) {
            const auto defaultType = path == QStringLiteral("/oauth/token") ? "application/x-www-form-urlencoded" : "application/json";
            request.setRawHeader("Content-Type", contentType.isEmpty() ? QByteArray(defaultType) : contentType);
        }
        if (!key.isEmpty())
            request.setRawHeader("Idempotency-Key", key);
        if (!revision.isEmpty())
            request.setRawHeader("If-Match", revision);

        bool verifiedPeer = false;
        const std::unique_ptr<QNetworkReply> reply(network.sendCustomRequest(request, method, body));
        const auto recordPeer = [&] {
            verifiedPeer |= reply->sslConfiguration().peerCertificate() == trust;
        };
        QObject::connect(reply.get(), &QNetworkReply::encrypted, reply.get(), recordPeer);
        QObject::connect(reply.get(), &QNetworkReply::metaDataChanged, reply.get(), recordPeer);
        if (!reply->isFinished()) {
            // Let the client and listener dispatch I/O continuously during streaming.
            QEventLoop wait;
            QObject::connect(reply.get(), &QNetworkReply::finished, &wait, &QEventLoop::quit);
            QTimer::singleShot(timeout, &wait, &QEventLoop::quit);
            wait.exec();
        }
        if (!reply->isFinished()) {
            reply->abort();
            qWarning() << "HTTPS fixture request timed out:" << method << path;
            return {};
        }
        recordPeer();
        if (!verifiedPeer) {
            qWarning() << "HTTPS fixture peer verification failed:" << method << path << reply->errorString();
            return {};
        }
        auto bytes = reply->readAll();
        return {reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                QJsonDocument::fromJson(bytes).object(),
                reply->rawHeader("ETag"),
                std::move(bytes),
                reply->rawHeader("Faristol-Note-ETag"),
                reply->rawHeader("Connection")};
    }

    QByteArray authorization;
    // The longest wait for one answer, in milliseconds.
    int timeout = 5000;

private:
    QUrl origin;
    QSslCertificate trust;
    QNetworkAccessManager network;
};

// Gets a token with the client_credentials of `registration` ({id, secret}) and makes the client
// send it: a REST token, or an MCP token when `resource` is the listener's /mcp URL. Returns the
// HTTP status of the token request, or 0 when a 200 answer has no token.
inline int signIn(FixtureHttpsClient &client, const QVariantMap &registration, const QUrl &resource = {})
{
    const QByteArray basic = registration.value(QStringLiteral("id")).toByteArray() + ':' + registration.value(QStringLiteral("secret")).toByteArray();
    client.authorization = "Basic " + basic.toBase64();
    QByteArray form("grant_type=client_credentials");
    if (!resource.isEmpty())
        form += "&resource=" + resource.toEncoded().toPercentEncoding();
    const auto token = client.send("POST", QStringLiteral("/oauth/token"), {}, form);
    const auto accessToken = token.body.value(QStringLiteral("access_token")).toString().toLatin1();
    client.authorization = "Bearer " + accessToken;
    return accessToken.isEmpty() && token.status == 200 ? 0 : token.status;
}
} // namespace FaristolTest
