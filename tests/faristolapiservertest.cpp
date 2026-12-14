#include "Api.h"
#include "FaristolApiHost.h"
#include "FaristolTransferTickets.h"
#include "LibraryOperations.h"
#include "SyncFolderSource.h"
#include "clipperfixture.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHttpHeaders>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPromise>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrlQuery>
#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <tuple>

using namespace Qt::StringLiterals;

namespace
{
FaristolServerPaths statePaths(const QDir &fixture)
{
    return {fixture.filePath(u"api/clients.json"_s), fixture.filePath(u"api/certificate.pem"_s), fixture.filePath(u"api/private-key.pem"_s)};
}

// Opens the fixture folder `directory` and waits until it is listed. Nothing selects it.
bool openFixtureLibrary(const QDir &fixture, const QString &directory, SyncFolderSource &source, LibraryOperations &library)
{
    if (!fixture.mkpath(directory))
        return false;
    source.open(fixture.filePath(directory), false);
    return QTest::qWaitFor([&library] {
        return library.apiMetadataReady();
    });
}

bool selectFixtureLibrary(const QDir &fixture, SyncFolderSource &source, LibraryOperations &library, FaristolApiHost &host)
{
    return openFixtureLibrary(fixture, u"library"_s, source, library) && host.selectCurrentLibrary();
}

QJsonObject connectionSettings(FaristolApiHost &host)
{
    return QJsonDocument::fromJson(host.exportConnectionSettings().toUtf8()).object();
}

QSslCertificate exportedCertificate(const QJsonObject &connection)
{
    return QSslCertificate(connection.value(u"certificate"_s).toString().toLatin1());
}

QNetworkRequest httpsRequest(const QUrl &url, const QSslCertificate &trust)
{
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setCaCertificates({trust});
    tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
    QNetworkRequest request(url);
    request.setSslConfiguration(tls);
    return request;
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The trimmed lines of a settings file as QSettings wrote it to disk.
QByteArrayList fileLines(const QString &path)
{
    QByteArrayList lines;
    for (const auto &line : readFile(path).split('\n'))
        lines.append(line.trimmed());
    return lines;
}

// A loopback port that is free now.
int freeLoopbackPort()
{
    QTcpServer spare;
    if (!spare.listen(QHostAddress::LocalHost))
        return 0;
    return spare.serverPort();
}

void verifyHttps(const QJsonObject &connection, const QSslCertificate &trust, bool accepted = true)
{
    const QUrl origin(connection.value(u"url"_s).toString());
    QCOMPARE(origin.scheme(), u"https"_s);
    QVERIFY(origin.port() > 0);
    QVERIFY(!trust.isNull());
    auto url = origin;
    url.setPath(u"/fixture-probe"_s);

    QNetworkAccessManager client;
    client.setProxy(QNetworkProxy::NoProxy);
    const auto *response = client.get(httpsRequest(url, trust));
    QSignalSpy finished(response, &QNetworkReply::finished);
    QSignalSpy sslErrors(response, &QNetworkReply::sslErrors);
    QTRY_COMPARE(finished.count(), 1);
    if (accepted) {
        QVERIFY(sslErrors.isEmpty());
        QCOMPARE(response->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 404);
        QCOMPARE(response->sslConfiguration().peerCertificate(), trust);
    } else {
        QVERIFY(!sslErrors.isEmpty());
        QCOMPARE(response->error(), QNetworkReply::SslHandshakeFailedError);
    }
}

struct HttpsResponse {
    int status = 0;
    QJsonObject body;
    QByteArray cacheControl;
    QByteArray retryAfter;
    QByteArray allow;
    QByteArray contentType;
    QByteArray payload;
    QNetworkReply::NetworkError networkError = QNetworkReply::NoError;
    QByteArray location;
    QByteArray wwwAuthenticate;
};

HttpsResponse
requestHttps(const QJsonObject &connection, const QString &path, const QHttpHeaders &headers, const QByteArray &body = {}, const QUrlQuery &query = {})
{
    QUrl url(connection.value(u"url"_s).toString());
    const auto trust = exportedCertificate(connection);
    if (url.scheme() != u"https"_s || trust.isNull())
        return {};
    url.setPath(path);
    url.setQuery(query);
    auto request = httpsRequest(url, trust);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeaders(headers);

    QNetworkAccessManager client;
    client.setProxy(QNetworkProxy::NoProxy);
    auto *reply = body.isNull() ? client.get(request) : client.post(request, body);
    QSignalSpy sslErrors(reply, &QNetworkReply::sslErrors);
    const bool finished = QTest::qWaitFor([reply] {
        return reply->isFinished();
    });
    if (!finished || !sslErrors.isEmpty())
        return {};
    if (reply->error() == QNetworkReply::ConnectionRefusedError) {
        HttpsResponse response;
        response.networkError = reply->error();
        return response;
    }
    if (reply->sslConfiguration().peerCertificate() != trust)
        return {};
    const auto payload = reply->readAll();
    return {reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
            QJsonDocument::fromJson(payload).object(),
            reply->rawHeader("Cache-Control"),
            reply->rawHeader("Retry-After"),
            reply->rawHeader("Allow"),
            reply->rawHeader("Content-Type"),
            payload,
            reply->error(),
            reply->rawHeader("Location"),
            reply->rawHeader("WWW-Authenticate")};
}

QByteArray basicCredentials(const QString &id, const QByteArray &secret)
{
    return "Basic " + QByteArray(id.toLatin1() + ':' + secret).toBase64();
}

// An empty scope omits the parameter, so the token gets every scope the registration grants.
HttpsResponse
requestToken(const QJsonObject &connection, const QString &id, const QByteArray &secret, const QUrl &resource = {}, const QByteArray &scope = "library:read")
{
    QHttpHeaders headers;
    headers.append(QHttpHeaders::WellKnownHeader::Authorization, basicCredentials(id, secret));
    headers.append(QHttpHeaders::WellKnownHeader::ContentType, "application/x-www-form-urlencoded");
    auto form = QByteArrayLiteral("grant_type=client_credentials");
    if (!scope.isEmpty())
        form += "&scope=" + scope.toPercentEncoding();
    if (!resource.isEmpty())
        form += "&resource=" + resource.toEncoded().toPercentEncoding();
    return requestHttps(connection, u"/oauth/token"_s, headers, form);
}

QHttpHeaders bearer(const HttpsResponse &response)
{
    QHttpHeaders headers;
    headers.append(QHttpHeaders::WellKnownHeader::Authorization, u"Bearer "_s + response.body.value(u"access_token"_s).toString());
    return headers;
}

using Header = QHttpHeaders::WellKnownHeader;
const auto mcpProtocol = u"2026-07-28"_s;

QByteArray mcpRequestBody(const QString &method, const QString &version, const QJsonValue &id, bool capabilities = true, QJsonObject params = {})
{
    QJsonObject meta{{u"io.modelcontextprotocol/protocolVersion"_s, version}};
    if (capabilities)
        meta.insert(u"io.modelcontextprotocol/clientCapabilities"_s, QJsonObject{});
    params.insert(u"_meta"_s, meta);
    QJsonObject request{{u"jsonrpc"_s, u"2.0"_s}, {u"method"_s, method}, {u"params"_s, params}};
    if (!id.isUndefined())
        request.insert(u"id"_s, id);
    return QJsonDocument(request).toJson(QJsonDocument::Compact);
}

QHttpHeaders mcpHeaders(const QString &method, const QByteArray &authorization = {})
{
    QHttpHeaders headers;
    if (!authorization.isEmpty())
        headers.append(Header::Authorization, authorization);
    headers.append(Header::ContentType, "application/json");
    headers.append(Header::Accept, "application/json, text/event-stream");
    headers.append("Mcp-Protocol-Version", mcpProtocol);
    headers.append("Mcp-Method", method);
    return headers;
}

HttpsResponse requestMcp(const QJsonObject &connection, const QString &method, const QByteArray &authorization = {}, const QJsonObject &params = {})
{
    auto headers = mcpHeaders(method, authorization);
    if (method == u"tools/call")
        headers.append("Mcp-Name", params.value(u"name"_s).toString());
    return requestHttps(connection, u"/mcp"_s, headers, mcpRequestBody(method, mcpProtocol, 1, true, params));
}

struct McpOAuthFixture {
    QString clientId;
    QString redirectUri = u"http://127.0.0.1:49152/callback"_s;
    QByteArray verifier = QByteArray(64, 'V');

    HttpsResponse authorize(const QJsonObject &connection, const QString &resource, const QString &scope = {}) const
    {
        const auto pkce =
            QCryptographicHash::hash(verifier, QCryptographicHash::Sha256).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        QUrlQuery query{
            {u"client_id"_s, clientId},
            {u"redirect_uri"_s, redirectUri},
            {u"response_type"_s, u"code"_s},
            {u"code_challenge_method"_s, u"S256"_s},
            {u"code_challenge"_s, QString::fromLatin1(pkce)},
            {u"state"_s, u"fixture-state"_s},
            {u"resource"_s, resource},
        };
        if (!scope.isEmpty())
            query.addQueryItem(u"scope"_s, scope);
        return requestHttps(connection, u"/mcp/oauth/authorize"_s, {}, {}, query);
    }

    // A registered client passes its client_secret_basic credentials as authorization.
    HttpsResponse
    exchange(const QJsonObject &connection, const QString &code, const QString &resource, const QByteArray &proof, const QByteArray &authorization = {}) const
    {
        const QUrlQuery form{
            {u"client_id"_s, clientId},
            {u"redirect_uri"_s, redirectUri},
            {u"grant_type"_s, u"authorization_code"_s},
            {u"code"_s, code},
            {u"code_verifier"_s, QString::fromLatin1(proof)},
            {u"resource"_s, resource},
        };
        QHttpHeaders headers;
        headers.append(Header::ContentType, "application/x-www-form-urlencoded");
        if (!authorization.isEmpty())
            headers.append(Header::Authorization, authorization);
        return requestHttps(connection, u"/mcp/oauth/token"_s, headers, form.query(QUrl::FullyEncoded).toLatin1());
    }

    // Redeems the refresh_token of issued. The public client names itself with client_id. A registered
    // client passes its client_secret_basic credentials as authorization. extra adds resource or scope.
    HttpsResponse refresh(const QJsonObject &connection,
                          const HttpsResponse &issued,
                          const QByteArray &authorization = {},
                          const QList<std::pair<QString, QString>> &extra = {}) const
    {
        QUrlQuery form{
            {u"grant_type"_s, u"refresh_token"_s},
            {u"refresh_token"_s, issued.body.value(u"refresh_token"_s).toString()},
        };
        QHttpHeaders headers;
        headers.append(Header::ContentType, "application/x-www-form-urlencoded");
        if (authorization.isEmpty())
            form.addQueryItem(u"client_id"_s, clientId);
        else
            headers.append(Header::Authorization, authorization);
        for (const auto &[name, value] : extra)
            form.addQueryItem(name, value);
        return requestHttps(connection, u"/mcp/oauth/token"_s, headers, form.query(QUrl::FullyEncoded).toLatin1());
    }
};

QString oauthError(const HttpsResponse &response)
{
    return QString::number(response.status) + u' ' + response.body.value(u"error"_s).toString();
}

bool writeFixtureFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

FaristolClientCredentials::Clock::time_point credentialTime;

// Records every log message while a test listens, so it can check what reached the logs.
QStringList capturedLogs;
void captureLog(QtMsgType, const QMessageLogContext &, const QString &message)
{
    capturedLogs.append(message);
}

// Turns Qt's HTTP server debug output back on above the listener's log filter. installFilter() runs the
// new filter before it returns the previous one, so the first pass has no filter to call.
QLoggingCategory::CategoryFilter listenerLogFilter = nullptr;
void showHttpLogs(QLoggingCategory *category)
{
    if (listenerLogFilter)
        listenerLogFilter(category);
    const auto name = QByteArrayView(category->categoryName());
    if (name == "qt.httpserver" || name.startsWith("qt.httpserver."))
        category->setEnabled(QtDebugMsg, true);
}

// A response read by rawHttps. continued is true when the listener sent 100 Continue first.
struct RawResponse {
    bool continued = false;
    int status = 0;
    QHttpHeaders headers;
    QByteArray body;
};

// The body of the message whose head ends at data[from], or nullopt until all of it arrived.
std::optional<QByteArray> messageBody(const QByteArray &data, qsizetype from, const QHttpHeaders &headers)
{
    if (headers.value(Header::TransferEncoding).compare("chunked", Qt::CaseInsensitive) != 0) {
        const auto length = headers.value(Header::ContentLength).toLongLong();
        return data.size() - from >= length ? std::optional(data.sliced(from, length)) : std::nullopt;
    }
    QByteArray body;
    for (;;) {
        const auto lineEnd = data.indexOf("\r\n", from);
        if (lineEnd < 0)
            return std::nullopt;
        const auto size = data.sliced(from, lineEnd - from).split(';').constFirst().toLongLong(nullptr, 16);
        if (size == 0)
            return body;
        if (data.size() < lineEnd + 2 + size + 2)
            return std::nullopt;
        body += data.sliced(lineEnd + 2, size);
        from = lineEnd + 2 + size + 2;
    }
}

// One HTTP/1.1 exchange on a new TLS connection, with request framing that QNetworkAccessManager does not send.
// head is the request line and its header lines, each ending in CRLF. When head has Expect: 100-continue, the body
// goes only after the listener sends 100 Continue, and not at all when a final response comes first.
RawResponse rawHttps(const QJsonObject &connection, const QByteArray &head, const QByteArray &body = {})
{
    const QUrl origin(connection.value(u"url"_s).toString());
    QSslSocket socket;
    socket.setProxy(QNetworkProxy::NoProxy);
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setCaCertificates({exportedCertificate(connection)});
    tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
    socket.setSslConfiguration(tls);
    socket.connectToHostEncrypted(origin.host(), quint16(origin.port()));
    if (!QTest::qWaitFor([&socket] {
            return socket.isEncrypted();
        }))
        return {};
    socket.write(head + "Host: " + origin.authority().toLatin1() + "\r\n\r\n");
    if (!head.toLower().contains("\nexpect: 100-continue\r\n"))
        socket.write(body);

    QByteArray data;
    RawResponse response;
    const auto complete = [&] {
        data += socket.readAll();
        for (;;) {
            const auto headEnd = data.indexOf("\r\n\r\n");
            if (headEnd < 0)
                return false;
            auto lines = data.first(headEnd).split('\n');
            const auto status = lines.takeFirst().split(' ').value(1).toInt();
            if (status == 100 && !response.continued) {
                response.continued = true;
                data.remove(0, headEnd + 4);
                socket.write(body);
                continue;
            }
            QHttpHeaders headers;
            for (const auto &line : std::as_const(lines)) {
                const auto colon = line.indexOf(':');
                if (colon > 0)
                    headers.append(line.first(colon).trimmed(), line.sliced(colon + 1).trimmed());
            }
            const auto payload = messageBody(data, headEnd + 4, headers);
            if (!payload)
                return false;
            response = {response.continued, status, std::move(headers), *payload};
            return true;
        }
    };
    return QTest::qWaitFor(complete) ? response : RawResponse{};
}

// bytes in chunked transfer coding, in chunks of at most size bytes.
QByteArray chunked(const QByteArray &bytes, qsizetype size)
{
    QByteArray encoded;
    for (qsizetype from = 0; from < bytes.size(); from += size) {
        const auto chunk = bytes.sliced(from, qMin(size, bytes.size() - from));
        encoded += QByteArray::number(chunk.size(), 16) + "\r\n" + chunk + "\r\n";
    }
    return encoded + "0\r\n\r\n";
}
} // namespace

class FaristolApiServerTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void persistentIdentityAndCertificateRefresh();
    void addressChangeAndInjectedIdentity_data();
    void addressChangeAndInjectedIdentity();
    void unavailableIdentity();
    void startWithLastSettings_data();
    void startWithLastSettings();
    void startWithLastSettingsRetriesAnInvalidAddress();
    void relaunchRestoresTheServer();
    void startAtLaunchMigration_data();
    void startAtLaunchMigration();
    void relaunchRefusals_data();
    void relaunchRefusals();
    void scopedCredentialLifecycle();
    void grantsStayWithSelectedLibrary();
    void notebookRowsShowTheTree();
    void mcpStreamableHttp();
    void mcpOAuthAuthorization();
    void desktopMcpLifecycle();
    void nonLoopbackMcpListener();
    void registeredMcpAuthorizationCode();
    void mcpRefreshPublicClient();
    void mcpRefreshRegisteredClient();
    void ipv6LoopbackMcpResource();
    void guardedMcpReadTools_data();
    void guardedMcpReadTools();
    void mcpAttachmentTools_data();
    void mcpAttachmentTools();
    void transferTickets();
    void servedOpenApiContract();
};

void FaristolApiServerTest::persistentIdentityAndCertificateRefresh()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto paths = statePaths(root);
    const auto settingsFile = root.filePath(u"settings.ini"_s);
    QJsonObject original;
    QSslCertificate certificate;
    QByteArray key;
    int port = 0;
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(settingsFile, QSettings::IniFormat);
        FaristolApiHost server(library, paths, settings);
        QVERIFY(!server.running());
        QVERIFY(!QFileInfo::exists(paths.privateKey));
        QVERIFY(server.exportConnectionSettings().isEmpty());
        QVERIFY(!server.errorString().isEmpty());
        QVERIFY(!server.start({}, 0));
        QVERIFY(!QFileInfo::exists(paths.privateKey));

        QVERIFY(selectFixtureLibrary(root, source, library, server));
        QVERIFY2(server.start({}, 0), qPrintable(server.errorString()));
        port = server.listeningUrl().port();
        QVERIFY(server.refreshMessage().isEmpty());
        original = connectionSettings(server);
        QCOMPARE(original.keys(), QStringList({u"certificate"_s, u"url"_s}));
        QCOMPARE(QUrl(original.value(u"url"_s).toString()), server.listeningUrl());
        certificate = exportedCertificate(original);
        QVERIFY(original.value(u"certificate"_s).toString().startsWith(u"-----BEGIN CERTIFICATE-----"_s));
        const QStringList commonName{u"Faristol 127.0.0.1"_s};
        QCOMPARE(certificate.subjectInfo(QSslCertificate::CommonName), commonName);
        QCOMPARE(certificate.issuerInfo(QSslCertificate::CommonName), commonName);
        QCOMPARE(certificate.subjectAlternativeNames().values(QSsl::IpAddressEntry), QStringList({u"127.0.0.1"_s}));
        verifyHttps(original, certificate);

        key = readFile(paths.privateKey);
        QVERIFY(!key.isEmpty());
        const auto groupOrOther = QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;
        QCOMPARE(QFile::permissions(paths.privateKey) & groupOrOther, QFile::Permissions());
    }

    QTcpServer released;
    QVERIFY(released.listen(QHostAddress::LocalHost, port));
    released.close();

    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(settingsFile, QSettings::IniFormat);
        FaristolApiHost server(library, paths, settings);
        QVERIFY(selectFixtureLibrary(root, source, library, server));
        QVERIFY2(server.start(u"127.0.0.1"_s, port), qPrintable(server.errorString()));
        QVERIFY(server.refreshMessage().isEmpty());
        QCOMPARE(connectionSettings(server), original);
        QVERIFY(readFile(paths.privateKey) == key);
        verifyHttps(original, certificate);
        server.stop();
        QVERIFY(!server.running());
        QVERIFY(server.listeningUrl().isEmpty());

        // Preserve the old files inside the fixture before generating a
        // replacement.
        QVERIFY(QFile::rename(paths.certificate, paths.certificate + u".previous"_s));
        QVERIFY(QFile::rename(paths.privateKey, paths.privateKey + u".previous"_s));
        QVERIFY2(server.start(u"127.0.0.1"_s, port), qPrintable(server.errorString()));
        QVERIFY(server.refreshMessage().contains(u"certificate changed"_s));
        const auto renewed = connectionSettings(server);
        QCOMPARE(renewed.value(u"url"_s), original.value(u"url"_s));
        QVERIFY(exportedCertificate(renewed) != certificate);
        verifyHttps(renewed, exportedCertificate(renewed));
        verifyHttps(renewed, certificate, false);

        QTcpServer spare;
        QVERIFY(spare.listen(QHostAddress::LocalHost));
        const auto nextPort = spare.serverPort();
        spare.close();
        QVERIFY2(server.start(u"127.0.0.1"_s, nextPort), qPrintable(server.errorString()));
        QVERIFY(server.refreshMessage().contains(u"URL changed"_s));
        QCOMPARE(exportedCertificate(connectionSettings(server)), exportedCertificate(renewed));
    }
    QVERIFY(fixture.remove());
}

void FaristolApiServerTest::addressChangeAndInjectedIdentity_data()
{
    QTest::addColumn<QString>("address");
    QTest::newRow("IPv4") << u"127.0.0.2"_s;
    QTest::newRow("IPv6") << u"::1"_s;
}

void FaristolApiServerTest::addressChangeAndInjectedIdentity()
{
    QFETCH(QString, address);
    if (address == u"::1") {
        QTcpServer probe;
        if (!probe.listen(QHostAddress::LocalHostIPv6))
            QSKIP("IPv6 loopback is unavailable.");
    } else {
        // Linux routes all of 127.0.0.0/8 to the loopback interface. macOS configures only
        // 127.0.0.1 there, so the IPv6 row is the address change that it tests.
        QTcpServer probe;
        if (!probe.listen(QHostAddress(address)))
            QSKIP("127.0.0.2 is not a local address on this device.");
    }

    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto paths = statePaths(root);
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(root.filePath(u"settings.ini"_s), QSettings::IniFormat);
        FaristolApiHost server(library, paths, settings);
        QVERIFY(selectFixtureLibrary(root, source, library, server));
        QVERIFY2(server.start(u"127.0.0.1"_s, 0), qPrintable(server.errorString()));
        const auto original = connectionSettings(server);
        QVERIFY2(server.start(address, 0), qPrintable(server.errorString()));
        QVERIFY(server.refreshMessage().contains(u"URL and certificate changed"_s));
        const auto changed = connectionSettings(server);
        QCOMPARE(QUrl(changed.value(u"url"_s).toString()).host(), address);
        QVERIFY(exportedCertificate(changed) != exportedCertificate(original));
        verifyHttps(changed, exportedCertificate(changed));

        QVERIFY(!server.start(u"invalid-address"_s, 0));
        QVERIFY(server.errorString().contains(u"Select a specific local address"_s));
        QVERIFY(!server.running());
        QVERIFY(server.listeningUrl().isEmpty());
        QVERIFY(server.exportConnectionSettings().isEmpty());

        // A bind refusal must leave the working identity available for retry.
        QTcpServer occupied;
        QVERIFY(occupied.listen(QHostAddress::LocalHost));
        QVERIFY(!server.start(u"127.0.0.1"_s, occupied.serverPort()));
        QVERIFY(server.errorString().contains(u"different port"_s));
        QVERIFY(!server.running());
        QVERIFY(server.listeningUrl().isEmpty());
        QCOMPARE(QSslCertificate(readFile(paths.certificate)), exportedCertificate(changed));
        QVERIFY2(server.start(address, 0), qPrintable(server.errorString()));
        QCOMPARE(exportedCertificate(connectionSettings(server)), exportedCertificate(changed));
        server.stop();

        auto tls = QSslConfiguration::defaultConfiguration();
        tls.setLocalCertificate(exportedCertificate(changed));
        tls.setPrivateKey(QSslKey(readFile(paths.privateKey), QSsl::Ec));
        FaristolHttpsListener listener;
        FaristolServer injected(library, listener, {}, {});
        const auto mismatch = injected.start({QHostAddress::LocalHost, 0, tls});
        QVERIFY(mismatch.contains(u"matching private key"_s));
        QVERIFY(listener.connectionSettings().isEmpty());
        QCOMPARE(injected.start({QHostAddress(address), 0, tls}), QString());
        verifyHttps(listener.connectionSettings(), exportedCertificate(changed));
    }
    QVERIFY(fixture.remove());
}

void FaristolApiServerTest::unavailableIdentity()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto paths = statePaths(root);
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(root.filePath(u"settings.ini"_s), QSettings::IniFormat);
        FaristolApiHost server(library, paths, settings);
        QVERIFY(selectFixtureLibrary(root, source, library, server));

        QFile obstruction(root.filePath(u"api"_s));
        QVERIFY(obstruction.open(QIODevice::WriteOnly));
        obstruction.close();
        QVERIFY(!server.start(u"127.0.0.1"_s, 0));
        QVERIFY(server.errorString().contains(u"identity directory"_s));
        QVERIFY(obstruction.remove());
        QVERIFY2(server.start(u"127.0.0.1"_s, 0), qPrintable(server.errorString()));
        const auto port = server.listeningUrl().port();
        server.stop();

        const auto privatePermissions = QFile::ReadOwner | QFile::WriteOwner;
        QVERIFY(QFile::setPermissions(paths.privateKey, privatePermissions | QFile::ReadGroup));
        QVERIFY(!server.start(u"127.0.0.1"_s, port));
        QVERIFY(!server.running());
        QVERIFY(server.errorString().contains(u"0600"_s));
        QVERIFY(QFile::setPermissions(paths.privateKey, privatePermissions));

        QVERIFY(QFile::rename(paths.certificate, paths.certificate + u".valid"_s));
        QFile corruptCertificate(paths.certificate);
        QVERIFY(corruptCertificate.open(QIODevice::WriteOnly));
        QCOMPARE(corruptCertificate.write("invalid certificate"), 19);
        corruptCertificate.close();
        QVERIFY(!server.start(u"127.0.0.1"_s, port));
        QVERIFY(!server.running());
        QVERIFY(server.errorString().contains(u"Restore a valid certificate"_s));
        QVERIFY(corruptCertificate.remove());
        QVERIFY(QFile::rename(paths.certificate + u".valid"_s, paths.certificate));
        QVERIFY2(server.start(u"127.0.0.1"_s, port), qPrintable(server.errorString()));
        const auto connection = connectionSettings(server);
        verifyHttps(connection, exportedCertificate(connection));
    }
    QVERIFY(fixture.remove());
}

void FaristolApiServerTest::startWithLastSettings_data()
{
    QTest::addColumn<QString>("address");
    QTest::newRow("IPv4") << u"127.0.0.1"_s;
    QTest::newRow("IPv6") << u"::1"_s;
}

// The status icon's Start uses the last requested address and port, or the API Server page's
// defaults when start() never ran (issue #40).
void FaristolApiServerTest::startWithLastSettings()
{
    QFETCH(QString, address);
    if (address == u"::1") {
        QTcpServer probe;
        if (!probe.listen(QHostAddress::LocalHostIPv6))
            QSKIP("IPv6 loopback is unavailable.");
    }

    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(root.filePath(u"settings.ini"_s), QSettings::IniFormat);
        FaristolApiHost server(library, statePaths(root), settings);
        QVERIFY(!server.startWithLastSettings());
        QVERIFY(!server.running());
        QVERIFY(selectFixtureLibrary(root, source, library, server));

        // Never started: 127.0.0.1:8443. Another program can hold that port, so the start then
        // fails with the port refusal.
        QTcpServer defaultPort;
        const auto defaultFree = defaultPort.listen(QHostAddress::LocalHost, 8443);
        defaultPort.close();
        if (defaultFree) {
            QVERIFY2(server.startWithLastSettings(), qPrintable(server.errorString()));
            QCOMPARE(server.listeningUrl().host(), u"127.0.0.1"_s);
            QCOMPARE(server.listeningUrl().port(), 8443);
        } else {
            QVERIFY(!server.startWithLastSettings());
            QVERIFY(server.errorString().contains(u"different port"_s));
        }
        server.stop();

        QTcpServer spare;
        QVERIFY(spare.listen(QHostAddress(address)));
        const int port = spare.serverPort();
        spare.close();
        QVERIFY(port != 8443);
        QVERIFY2(server.start(address, port), qPrintable(server.errorString()));
        server.stop();
        QVERIFY(!server.running());
        QVERIFY2(server.startWithLastSettings(), qPrintable(server.errorString()));
        QCOMPARE(server.listeningUrl().host(), address);
        QCOMPARE(server.listeningUrl().port(), port);
        // A running server on the last address and port stays as it is.
        const auto url = server.listeningUrl();
        QVERIFY(server.startWithLastSettings());
        QCOMPARE(server.listeningUrl(), url);
        server.stop();
    }
    QVERIFY(fixture.remove());
}

// A request with an address that does not parse is still the last request. The status icon's
// Start retries it and does not fall back to 127.0.0.1:8443 (issue #40).
void FaristolApiServerTest::startWithLastSettingsRetriesAnInvalidAddress()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(root.filePath(u"settings.ini"_s), QSettings::IniFormat);
        FaristolApiHost server(library, statePaths(root), settings);
        QVERIFY(selectFixtureLibrary(root, source, library, server));

        QVERIFY(!server.start(u"invalid-address"_s, 9443));
        const auto error = server.errorString();
        QVERIFY(!error.isEmpty());
        QVERIFY(!server.startWithLastSettings());
        QVERIFY(!server.running());
        QCOMPARE(server.errorString(), error);
        QVERIFY(server.listeningOnLoopback());
    }
    QVERIFY(fixture.remove());
}

// With start at launch on, the server runs again after a relaunch on the same library. Quitting, a
// library switch and the user's stop keep that setting. Only the setting turns it off (issues #41
// and #60).
void FaristolApiServerTest::relaunchRestoresTheServer()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto settingsFile = root.filePath(u"settings.ini"_s);
    const auto port = freeLoopbackPort();
    QVERIFY(port > 0);
    QVERIFY(port != 8443);
    QByteArray stored;
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(settingsFile, QSettings::IniFormat);
        FaristolApiHost server(library, statePaths(root), settings);
        QCOMPARE(server.storedAddress(), u"127.0.0.1"_s);
        QCOMPARE(server.storedPort(), 8443);
        QVERIFY(!server.listenerStored());
        QVERIFY(server.storedLibrary().isEmpty());
        // Without a stored listener, the setting cannot be turned on.
        server.setStartAtLaunch(true);
        QVERIFY(!server.startAtLaunch());
        QVERIFY(!server.errorString().isEmpty());
        QVERIFY(!QFileInfo::exists(settingsFile) || !fileLines(settingsFile).contains("startAtLaunch=true"));

        QVERIFY(selectFixtureLibrary(root, source, library, server));
        QVERIFY2(server.start(u"127.0.0.1"_s, port), qPrintable(server.errorString()));
        QCOMPARE(server.storedAddress(), u"127.0.0.1"_s);
        QCOMPARE(server.storedPort(), port);
        QVERIFY(server.listenerStored());
        QCOMPARE(server.storedLibrary(), server.currentLibrary());
        // A start stores the listener but does not turn on start at launch.
        QVERIFY(!server.startAtLaunch());
        server.setStartAtLaunch(true);
        QVERIFY(server.startAtLaunch());
        const auto lines = fileLines(settingsFile);
        QVERIFY(lines.contains("[ApiServer]"));
        QVERIFY(lines.contains("address=127.0.0.1"));
        QVERIFY(lines.contains("port=" + QByteArray::number(port)));
        QVERIFY(lines.contains("library=" + source.mutationIdentity().toHex()));
        QVERIFY(lines.contains("startAtLaunch=true"));

        // A start that fails writes nothing, so the next launch still uses the stored listener.
        stored = readFile(settingsFile);
        QVERIFY(!server.start(u"invalid-address"_s, 0));
        QVERIFY(!server.running());
        QCOMPARE(readFile(settingsFile), stored);
        server.stopForQuit();
        QCOMPARE(readFile(settingsFile), stored);
    }

    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(settingsFile, QSettings::IniFormat);
        FaristolApiHost server(library, statePaths(root), settings);
        QVERIFY(!server.running());
        QVERIFY(server.listeningOnLoopback());
        QVERIFY(openFixtureLibrary(root, u"library"_s, source, library));
        QVERIFY2(server.running(), qPrintable(server.errorString()));
        QCOMPARE(server.listeningUrl().host(), u"127.0.0.1"_s);
        QCOMPARE(server.listeningUrl().port(), port);
        QCOMPARE(server.selectedLibrary(), server.currentLibrary());
        QCOMPARE(readFile(settingsFile), stored);

        // A library switch stops the server and writes nothing. Only the first listing starts the
        // server, so the stored library listed again leaves it stopped.
        QVERIFY(openFixtureLibrary(root, u"other-library"_s, source, library));
        QVERIFY(!server.running());
        QVERIFY(openFixtureLibrary(root, u"library"_s, source, library));
        QVERIFY(!server.running());
        QCOMPARE(readFile(settingsFile), stored);

        // The user's stop stops this session only.
        QVERIFY(server.selectCurrentLibrary());
        QVERIFY2(server.start(u"127.0.0.1"_s, port), qPrintable(server.errorString()));
        server.stop();
        QVERIFY(!server.running());
        QVERIFY(server.startAtLaunch());
        QCOMPARE(readFile(settingsFile), stored);
    }

    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(settingsFile, QSettings::IniFormat);
        FaristolApiHost server(library, statePaths(root), settings);
        QVERIFY(openFixtureLibrary(root, u"library"_s, source, library));
        QVERIFY2(server.running(), qPrintable(server.errorString()));
        server.setStartAtLaunch(false);
        QVERIFY(!server.startAtLaunch());
        QVERIFY(server.running());
        QVERIFY(fileLines(settingsFile).contains("startAtLaunch=false"));
        server.stopForQuit();
    }

    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(settingsFile, QSettings::IniFormat);
        FaristolApiHost server(library, statePaths(root), settings);
        QVERIFY(openFixtureLibrary(root, u"library"_s, source, library));
        QVERIFY(!server.running());
        QVERIFY(server.errorString().isEmpty());
        QVERIFY(server.selectedLibrary().isEmpty());
        QVERIFY(!server.startAtLaunch());
        // The status icon's Start uses the stored listener.
        QCOMPARE(server.storedPort(), port);
        QVERIFY(server.selectCurrentLibrary());
        QVERIFY2(server.startWithLastSettings(), qPrintable(server.errorString()));
        QCOMPARE(server.listeningUrl().host(), u"127.0.0.1"_s);
        QCOMPARE(server.listeningUrl().port(), port);
        server.stopForQuit();
    }
    QVERIFY(fixture.remove());
}

void FaristolApiServerTest::startAtLaunchMigration_data()
{
    QTest::addColumn<QVariant>("legacy");
    QTest::addColumn<QVariant>("current");
    QTest::addColumn<bool>("expected");
    QTest::newRow("legacy on") << QVariant(true) << QVariant() << true;
    QTest::newRow("legacy off") << QVariant(false) << QVariant() << false;
    QTest::newRow("no setting") << QVariant() << QVariant() << false;
    QTest::newRow("current setting wins") << QVariant(true) << QVariant(false) << false;
}

// The pre-#60 key that a start set and a stop cleared becomes the start-at-launch setting once,
// and is then removed (issue #60).
void FaristolApiServerTest::startAtLaunchMigration()
{
    QFETCH(QVariant, legacy);
    QFETCH(QVariant, current);
    QFETCH(bool, expected);

    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto settingsFile = root.filePath(u"settings.ini"_s);
    {
        QSettings settings(settingsFile, QSettings::IniFormat);
        settings.setValue(u"ApiServer/address"_s, u"127.0.0.1"_s);
        settings.setValue(u"ApiServer/port"_s, 9443);
        settings.setValue(u"ApiServer/library"_s, QString::fromLatin1(QByteArray("folder:/notes").toHex()));
        if (legacy.isValid())
            settings.setValue(u"ApiServer/enabled"_s, legacy);
        if (current.isValid())
            settings.setValue(u"ApiServer/startAtLaunch"_s, current);
    }
    SyncFolderSource source;
    LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
    QSettings settings(settingsFile, QSettings::IniFormat);
    FaristolApiHost server(library, statePaths(root), settings);
    QCOMPARE(server.startAtLaunch(), expected);
    QVERIFY(server.listenerStored());
    QCOMPARE(server.storedLibrary(), u"/notes"_s);
    QVERIFY(!settings.contains(u"ApiServer/enabled"_s));
    QVERIFY(!fileLines(settingsFile).contains("enabled=true"));
    QVERIFY(fixture.remove());
}

void FaristolApiServerTest::relaunchRefusals_data()
{
    QTest::addColumn<QString>("library");
    QTest::addColumn<QString>("address");
    QTest::addColumn<bool>("portInUse");
    QTest::addColumn<QString>("reason");
    QTest::newRow("other library") << u"other-library"_s << QString() << false << u"library that it served is not open"_s;
    QTest::newRow("address not local") << u"library"_s << u"192.0.2.1"_s << false << u"192.0.2.1 is not an address of this computer"_s;
    QTest::newRow("port in use") << u"library"_s << QString() << true << u"Choose a different port"_s;
}

// A relaunch on another library, with a stored address that this computer no longer has, or with
// the stored port in use leaves the server stopped. errorString gives the reason, the settings
// file does not change, and a later listing does not try again (issue #41).
void FaristolApiServerTest::relaunchRefusals()
{
    QFETCH(QString, library);
    QFETCH(QString, address);
    QFETCH(bool, portInUse);
    QFETCH(QString, reason);

    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto settingsFile = root.filePath(u"settings.ini"_s);
    const auto port = freeLoopbackPort();
    QVERIFY(port > 0);
    {
        SyncFolderSource source;
        LibraryOperations operations(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(settingsFile, QSettings::IniFormat);
        FaristolApiHost server(operations, statePaths(root), settings);
        QVERIFY(selectFixtureLibrary(root, source, operations, server));
        QVERIFY2(server.start(u"127.0.0.1"_s, port), qPrintable(server.errorString()));
        server.setStartAtLaunch(true);
        server.stopForQuit();
        // The stored address belonged to a network that this computer has left.
        if (!address.isEmpty()) {
            QVERIFY(!server.localAddresses().contains(address));
            settings.setValue(u"ApiServer/address"_s, address);
            settings.sync();
            QCOMPARE(settings.status(), QSettings::NoError);
        }
    }
    const auto stored = readFile(settingsFile);
    QVERIFY(fileLines(settingsFile).contains("startAtLaunch=true"));

    QTcpServer occupant;
    if (portInUse)
        QVERIFY(occupant.listen(QHostAddress::LocalHost, port));
    {
        SyncFolderSource source;
        LibraryOperations operations(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(settingsFile, QSettings::IniFormat);
        FaristolApiHost server(operations, statePaths(root), settings);
        QVERIFY(openFixtureLibrary(root, library, source, operations));
        QVERIFY(!server.running());
        QVERIFY2(server.errorString().contains(reason), qPrintable(server.errorString()));
        // On the stored library, only Start is left for the user to do.
        QCOMPARE(server.selectedLibrary().isEmpty(), library != u"library"_s);
        QCOMPARE(readFile(settingsFile), stored);

        // The port is free and the stored library is listed again. The server still stays stopped.
        occupant.close();
        if (library == u"library"_s)
            QVERIFY(openFixtureLibrary(root, u"other-library"_s, source, operations));
        QVERIFY(openFixtureLibrary(root, u"library"_s, source, operations));
        QVERIFY(!server.running());
        QCOMPARE(readFile(settingsFile), stored);
    }
    QVERIFY(fixture.remove());
}

void FaristolApiServerTest::scopedCredentialLifecycle()
{
    using namespace std::chrono_literals;
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto paths = statePaths(root);
    const auto name = u"Automation fixture"_s;
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QVERIFY(root.mkpath(u"library"_s));
        source.open(root.filePath(u"library"_s), false);
        QTRY_VERIFY(library.apiMetadataReady());
        QString error;
        QString id;
        QByteArray secret;
        {
            FaristolHttpsListener listener;
            FaristolServer server(library, listener, {}, paths);
            error = server.start();
            QVERIFY2(error.isEmpty(), qPrintable(error));
            auto &credentials = server.clientCredentials();
            const auto created = credentials.createClient(name, {source.mutationIdentity(), {}, false, false}, error);
            QVERIFY2(error.isEmpty(), qPrintable(error));
            id = created.value(u"id"_s).toString();
            secret = created.value(u"secret"_s).toByteArray();
            QVERIFY(!id.isEmpty());
            QVERIFY(!secret.isEmpty());

            const auto issued = requestToken(listener.connectionSettings(), id, secret);
            QCOMPARE(issued.status, 200);
            QCOMPARE(issued.body.value(u"token_type"_s).toString(), u"Bearer"_s);
            QCOMPARE(issued.body.value(u"scope"_s).toString(), u"library:read"_s);
            QCOMPARE(issued.body.value(u"expires_in"_s).toInt(), 900);
            QCOMPARE(issued.cacheControl, QByteArrayLiteral("no-store"));
            QVERIFY(!issued.body.contains(u"refresh_token"_s));
            // The REST token endpoint serves client_credentials only. Its form also has no refresh_token parameter.
            QHttpHeaders refreshHeaders;
            refreshHeaders.append(Header::Authorization, basicCredentials(id, secret));
            refreshHeaders.append(Header::ContentType, "application/x-www-form-urlencoded");
            const auto restRefresh = [&](const QByteArray &form) {
                return oauthError(requestHttps(listener.connectionSettings(), u"/oauth/token"_s, refreshHeaders, form));
            };
            QCOMPARE(restRefresh("grant_type=refresh_token"), u"400 unsupported_grant_type"_s);
            QCOMPARE(restRefresh("grant_type=refresh_token&refresh_token=" + QByteArray(64, '0')), u"400 invalid_request"_s);
            const auto token = issued.body.value(u"access_token"_s).toString().toLatin1();
            QVERIFY(!token.isEmpty());
            const auto registry = readFile(paths.credentials);
            QVERIFY(!registry.isEmpty());
            QVERIFY(!registry.contains(secret));
            QVERIFY(!registry.contains(token));
            QCOMPARE(credentials.authenticateBearer(bearer(issued), {}), id);

            server.stop();
            error = server.start();
            QVERIFY2(error.isEmpty(), qPrintable(error));
            QVERIFY(credentials.authenticateBearer(bearer(issued), {}).isEmpty());
        }

        credentialTime = {};
        FaristolClientCredentials credentials(paths.credentials, [] {
            return credentialTime;
        });
        const QVariantList expectedClients{QVariantMap{{u"id"_s, id}, {u"name"_s, name}}};
        const auto clients = credentials.clients(error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(clients == expectedClients);
        // Serves MCP (with no fixture callers) so the rate limit below can mix /mcp-bound token requests.
        FaristolHttpsListener listener({}, [](const QHttpHeaders &) -> std::optional<FaristolClientCredentials::Client> {
            return std::nullopt;
        });
        error = listener.start(library, credentials, {}, paths);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const QLoggingCategory httpLogs("qt.httpserver.http1handler");
        QVERIFY(!httpLogs.isDebugEnabled());
        const auto connection = listener.connectionSettings();
        // Without the authorization code flow, the metadata advertises no refresh_token grant.
        const auto metadata = requestHttps(connection, u"/.well-known/oauth-authorization-server"_s, {});
        QCOMPARE(metadata.status, 200);
        QCOMPARE(metadata.body.value(u"grant_types_supported"_s).toArray(), QJsonArray{u"client_credentials"_s});
        const auto issued = requestToken(connection, id, secret);
        QCOMPARE(issued.status, 200);
        QCOMPARE(credentials.authenticateBearer(bearer(issued), {}), id);
        credentialTime += 899s;
        QCOMPARE(credentials.authenticateBearer(bearer(issued), {}), id);
        const auto notebooksPath = u"/v1/notebooks"_s;
        QCOMPARE(requestHttps(connection, notebooksPath, bearer(issued)).status, 200);
        credentialTime += 1s;
        const auto expired = requestHttps(connection, notebooksPath, bearer(issued));
        QCOMPARE(expired.status, 401);
        QCOMPARE(expired.body.value(u"code"_s).toString(), u"invalid_token"_s);
        QVERIFY(credentials.authenticateBearer(bearer(issued), {}).isEmpty());

        const auto renewed = requestToken(connection, id, secret);
        QCOMPARE(renewed.status, 200);
        QCOMPARE(credentials.authenticateBearer(bearer(renewed), {}), id);
        const auto rotated = credentials.rotateClient(id, error).value(u"secret"_s).toByteArray();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(!rotated.isEmpty());
        QVERIFY(rotated != secret);
        QVERIFY(credentials.authenticateBearer(bearer(renewed), {}).isEmpty());
        const auto rejected = requestToken(connection, id, secret);
        QCOMPARE(rejected.status, 401);
        const QJsonObject invalidClient{{u"error"_s, u"invalid_client"_s}};
        QVERIFY(rejected.body == invalidClient);
        const auto replacement = requestToken(connection, id, rotated);
        QCOMPARE(replacement.status, 200);
        QCOMPARE(credentials.authenticateBearer(bearer(replacement), {}), id);
        QVERIFY2(credentials.revokeClient(id, error), qPrintable(error));
        QVERIFY(credentials.authenticateBearer(bearer(replacement), {}).isEmpty());
        QCOMPARE(requestToken(connection, id, rotated).status, 401);

        const auto throttledClient = credentials.createClient(u"Throttle fixture"_s, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto throttledId = throttledClient.value(u"id"_s).toString();
        const auto throttleSecret = throttledClient.value(u"secret"_s).toByteArray();
        auto mcpResource = listener.listeningUrl();
        mcpResource.setPath(u"/mcp"_s);
        credentialTime += 60s;
        // Plain and /mcp-bound token requests share one per-peer budget.
        for (int i = 0; i < 10; ++i)
            QCOMPARE(requestToken(connection, throttledId, throttleSecret, i % 2 ? mcpResource : QUrl()).status, 200);
        const auto throttled = requestToken(connection, throttledId, throttleSecret);
        QCOMPARE(throttled.status, 429);
        QCOMPARE(throttled.retryAfter, QByteArrayLiteral("60"));
        const auto throttledMcp = requestToken(connection, throttledId, throttleSecret, mcpResource);
        QCOMPARE(throttledMcp.status, 429);
        QCOMPARE(throttledMcp.retryAfter, QByteArrayLiteral("60"));
        credentialTime += 60s;
        QCOMPARE(requestToken(connection, throttledId, throttleSecret).status, 200);
        listener.stop();
    }
    QVERIFY(fixture.remove());
}

void FaristolApiServerTest::grantsStayWithSelectedLibrary()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto notebookId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    const auto notebookPath = u"/v1/notebooks/"_s + notebookId;
    const auto firstTitle = u"First library notebook"_s;
    const auto secondTitle = u"Second library notebook"_s;
    const auto seedNotebook = [&](const QString &directory, const QString &title) {
        if (!root.mkpath(directory))
            return false;
        QFile notebook(root.filePath(directory + u'/' + notebookId + u".md"_s));
        const auto data = u"%1\n\nid: %2\nparent_id: \ntype_: 2"_s.arg(title, notebookId).toUtf8();
        return notebook.open(QIODevice::WriteOnly) && notebook.write(data) == data.size();
    };
    QVERIFY(seedNotebook(u"library"_s, firstTitle));
    QVERIFY(seedNotebook(u"other-library"_s, secondTitle));
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(root.filePath(u"settings.ini"_s), QSettings::IniFormat);
        FaristolApiHost server(library, statePaths(root), settings);
        QVERIFY(selectFixtureLibrary(root, source, library, server));
        const auto client = server.createClient(u"Library switch fixture"_s, notebookId);
        QVERIFY2(!client.isEmpty(), qPrintable(server.errorString()));
        const auto id = client.value(u"id"_s).toString();
        const auto secret = client.value(u"secret"_s).toByteArray();
        QVERIFY2(server.start(u"127.0.0.1"_s, 0), qPrintable(server.errorString()));
        const auto firstConnection = connectionSettings(server);
        const auto firstToken = requestToken(firstConnection, id, secret);
        QCOMPARE(firstToken.status, 200);
        const auto firstNotebook = requestHttps(firstConnection, notebookPath, bearer(firstToken));
        QCOMPARE(firstNotebook.status, 200);
        QCOMPARE(firstNotebook.body.value(u"title"_s).toString(), firstTitle);

        source.open(root.filePath(u"other-library"_s), false);
        QTRY_VERIFY(library.apiMetadataReady());
        QTRY_VERIFY(!server.running());
        QVERIFY(server.selectCurrentLibrary());
        QVERIFY2(server.start(u"127.0.0.1"_s, 0), qPrintable(server.errorString()));
        const auto secondConnection = connectionSettings(server);
        const auto secondToken = requestToken(secondConnection, id, secret);
        QCOMPARE(secondToken.status, 200);
        const auto denied = requestHttps(secondConnection, notebookPath, bearer(secondToken));
        QCOMPARE(denied.status, 404);
        QCOMPARE(denied.body.value(u"code"_s).toString(), u"not_found"_s);

        QVERIFY2(server.setClientGrant(id, notebookId, false, false), qPrintable(server.errorString()));
        const auto grantedToken = requestToken(secondConnection, id, secret);
        QCOMPARE(grantedToken.status, 200);
        const auto secondNotebook = requestHttps(secondConnection, notebookPath, bearer(grantedToken));
        QCOMPARE(secondNotebook.status, 200);
        QCOMPARE(secondNotebook.body.value(u"title"_s).toString(), secondTitle);
    }
    QVERIFY(fixture.remove());
}

void FaristolApiServerTest::notebookRowsShowTheTree()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    QVERIFY(root.mkpath(u"library"_s));
    const auto id = [](char digit) {
        return QString(32, QLatin1Char(digit));
    };
    const auto work = id('1');
    const auto workProjects = id('2');
    const auto faristol = id('3');
    const auto archive = id('4');
    const auto home = id('5');
    const auto homeProjects = id('6');
    const auto lost = id('7');
    const auto loopOne = id('8');
    const auto loopTwo = id('9');
    const auto loopChild = id('a');
    const auto seedNotebook = [&](const QString &notebookId, const QString &title, const QString &parentId) {
        QFile notebook(root.filePath(u"library/"_s + notebookId + u".md"_s));
        const auto data = u"%1\n\nid: %2\nparent_id: %3\ntype_: 2"_s.arg(title, notebookId, parentId).toUtf8();
        return notebook.open(QIODevice::WriteOnly) && notebook.write(data) == data.size();
    };
    // Siblings are seeded out of title order, so the rows must sort them.
    QVERIFY(seedNotebook(work, u"Work"_s, {}));
    QVERIFY(seedNotebook(workProjects, u"Projects"_s, work));
    QVERIFY(seedNotebook(faristol, u"Faristol"_s, workProjects));
    QVERIFY(seedNotebook(archive, u"Archive"_s, work));
    QVERIFY(seedNotebook(home, u"Home"_s, {}));
    QVERIFY(seedNotebook(homeProjects, u"Projects"_s, home));
    QVERIFY(seedNotebook(lost, u"Lost"_s, id('f')));
    QVERIFY(seedNotebook(loopOne, u"Loop one"_s, loopTwo));
    QVERIFY(seedNotebook(loopTwo, u"Loop two"_s, loopOne));
    // Sorts first, but hangs off the cycle, so the cycle and not this notebook goes to the top level.
    QVERIFY(seedNotebook(loopChild, u"Again"_s, loopTwo));

    SyncFolderSource source;
    LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
    QSettings settings(root.filePath(u"settings.ini"_s), QSettings::IniFormat);
    FaristolApiHost host(library, statePaths(root), settings);
    QVERIFY(host.notebooks().isEmpty());
    QVERIFY(selectFixtureLibrary(root, source, library, host));

    const auto row = [](const QString &value, const QString &text, int depth, const QString &parent, const QStringList &path) {
        return QVariantMap{{u"value"_s, value}, {u"text"_s, text}, {u"depth"_s, depth}, {u"parent"_s, parent}, {u"path"_s, path.join(u"  ›  "_s)}};
    };
    const QList<QVariantMap> expected{
        row(home, u"Home"_s, 0, {}, {u"Home"_s}),
        row(homeProjects, u"Projects"_s, 1, home, {u"Home"_s, u"Projects"_s}),
        row(loopOne, u"Loop one"_s, 0, {}, {u"Loop one"_s}),
        row(loopTwo, u"Loop two"_s, 1, loopOne, {u"Loop one"_s, u"Loop two"_s}),
        row(loopChild, u"Again"_s, 2, loopTwo, {u"Loop one"_s, u"Loop two"_s, u"Again"_s}),
        row(lost, u"Lost"_s, 0, {}, {u"Lost"_s}),
        row(work, u"Work"_s, 0, {}, {u"Work"_s}),
        row(archive, u"Archive"_s, 1, work, {u"Work"_s, u"Archive"_s}),
        row(workProjects, u"Projects"_s, 1, work, {u"Work"_s, u"Projects"_s}),
        row(faristol, u"Faristol"_s, 2, workProjects, {u"Work"_s, u"Projects"_s, u"Faristol"_s}),
    };
    const auto rows = host.notebooks();
    QStringList ids;
    for (const auto &value : rows)
        ids.append(value.toMap().value(u"value"_s).toString());
    QCOMPARE(QSet<QString>(ids.cbegin(), ids.cend()).size(), ids.size());
    QCOMPARE(rows.size(), expected.size());
    for (qsizetype index = 0; index < rows.size(); ++index) {
        const auto actual = rows.at(index).toMap();
        QCOMPARE(actual.value(u"value"_s).toString(), expected.at(index).value(u"value"_s).toString());
        QCOMPARE(actual.value(u"text"_s).toString(), expected.at(index).value(u"text"_s).toString());
        QCOMPARE(actual.value(u"depth"_s).toInt(), expected.at(index).value(u"depth"_s).toInt());
        QCOMPARE(actual.value(u"parent"_s).toString(), expected.at(index).value(u"parent"_s).toString());
        QCOMPARE(actual.value(u"path"_s).toString(), expected.at(index).value(u"path"_s).toString());
    }
}

void FaristolApiServerTest::mcpStreamableHttp()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto paths = statePaths(root);
    const auto discover = u"server/discover"_s;
    const auto mcp = u"/mcp"_s;
    const QByteArray fixtureBearer("Bearer faristol-mcp-transport-fixture");

    const auto headers = mcpHeaders(discover, fixtureBearer);
    const auto body = mcpRequestBody(discover, mcpProtocol, 1);
    const auto notebookId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    const auto title = u"McpTransportFixture"_s;
    QVERIFY(root.mkpath(u"library"_s));
    {
        QFile notebook(root.filePath(u"library/"_s + notebookId + u".md"_s));
        const auto data = u"%1\n\nid: %2\nparent_id: \ntype_: 2"_s.arg(title, notebookId).toUtf8();
        QVERIFY(notebook.open(QIODevice::WriteOnly));
        QCOMPARE(notebook.write(data), data.size());
    }

    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        source.open(root.filePath(u"library"_s), false);
        QTRY_VERIFY(library.apiMetadataReady());
        FaristolHttpsListener defaultListener;
        FaristolServer defaultServer(library, defaultListener, {}, paths);
        QString error = defaultServer.start();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto defaultConnection = defaultListener.connectionSettings();
        QCOMPARE(requestHttps(defaultConnection, mcp, headers, body).status, 404);
        const auto registered = defaultServer.clientCredentials().createClient(u"Audience fixture"_s, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto clientId = registered.value(u"id"_s).toString();
        const auto clientSecret = registered.value(u"secret"_s).toByteArray();
        const QJsonObject invalidTarget{{u"error"_s, u"invalid_target"_s}};
        auto defaultResource = defaultListener.listeningUrl();
        defaultResource.setPath(mcp);
        const auto noMcp = requestToken(defaultConnection, clientId, clientSecret, defaultResource);
        QCOMPARE(noMcp.status, 400);
        QVERIFY(noMcp.body == invalidTarget);
        QCOMPARE(noMcp.cacheControl, QByteArrayLiteral("no-store"));
        defaultServer.stop();

        FaristolHttpsListener listener(
            {},
            [fixtureBearer, identity = source.mutationIdentity()](const QHttpHeaders &requestHeaders) -> std::optional<FaristolClientCredentials::Client> {
                if (requestHeaders.values(Header::Authorization) != QList<QByteArray>{fixtureBearer})
                    return std::nullopt;
                return FaristolClientCredentials::Client{u"transport-fixture"_s, FaristolClientCredentials::Grant{identity, {}}};
            });
        FaristolServer server(library, listener, {}, paths);
        error = server.start();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto connection = listener.connectionSettings();
        const auto url = listener.listeningUrl();
        QCOMPARE(url.scheme(), u"https"_s);
        QCOMPARE(url.host(), u"127.0.0.1"_s);
        QCOMPARE(url, QUrl(connection.value(u"url"_s).toString()));
        QCOMPARE(exportedCertificate(connection), exportedCertificate(defaultConnection));

        auto &credentials = server.clientCredentials();
        auto mcpResource = url;
        mcpResource.setPath(mcp);
        const auto bound = requestToken(connection, clientId, clientSecret, mcpResource);
        QCOMPARE(bound.status, 200);
        QCOMPARE(credentials.authenticateBearer(bearer(bound), mcpResource), clientId);
        QVERIFY(credentials.authenticateBearer(bearer(bound), {}).isEmpty());
        QCOMPARE(requestHttps(connection, u"/v1/notebooks"_s, bearer(bound)).status, 401);
        const auto plain = requestToken(connection, clientId, clientSecret);
        QCOMPARE(plain.status, 200);
        QCOMPARE(credentials.authenticateBearer(bearer(plain), {}), clientId);
        QVERIFY(credentials.authenticateBearer(bearer(plain), mcpResource).isEmpty());
        auto otherResource = url;
        otherResource.setPath(u"/other"_s);
        const auto wrongTarget = requestToken(connection, clientId, clientSecret, otherResource);
        QCOMPARE(wrongTarget.status, 400);
        QVERIFY(wrongTarget.body == invalidTarget);
        QCOMPARE(requestToken(connection, clientId, QByteArray(64, '0'), mcpResource).body.value(u"error"_s).toString(), u"invalid_client"_s);

        const auto post = [&](const QHttpHeaders &requestHeaders, const QByteArray &request) {
            return requestHttps(connection, mcp, requestHeaders, request);
        };
        auto modified = headers;
        modified.removeAll(Header::Authorization);
        QCOMPARE(post(modified, body).status, 401);

        const auto first = post(headers, body);
        QCOMPARE(first.status, 200);
        QCOMPARE(first.contentType, QByteArray("application/json"));
        QCOMPARE(first.body.value(u"jsonrpc"_s).toString(), u"2.0"_s);
        QCOMPARE(first.body.value(u"id"_s).toInt(), 1);
        const auto result = first.body.value(u"result"_s).toObject();
        QCOMPARE(result.value(u"resultType"_s).toString(), u"complete"_s);
        QCOMPARE(result.value(u"supportedVersions"_s).toArray(), QJsonArray{mcpProtocol});
        const auto toolsCapability = result.value(u"capabilities"_s).toObject().value(u"tools"_s);
        QCOMPARE(toolsCapability, QJsonValue(QJsonObject{{u"listChanged"_s, false}}));
        const auto info = result.value(u"_meta"_s).toObject().value(u"io.modelcontextprotocol/serverInfo"_s).toObject();
        QCOMPARE(info.value(u"name"_s).toString(), u"Faristol"_s);
        QVERIFY(!info.value(u"version"_s).toString().isEmpty());

        auto sameOrigin = headers;
        sameOrigin.append(Header::Origin, url.toEncoded());
        const auto second = post(sameOrigin, mcpRequestBody(discover, mcpProtocol, u"fresh-connection"_s));
        QCOMPARE(second.status, 200);
        QCOMPARE(second.body.value(u"id"_s).toString(), u"fresh-connection"_s);

        const auto get = requestHttps(connection, mcp, headers);
        QCOMPARE(get.status, 405);
        QCOMPARE(get.allow, QByteArray("POST"));
        modified = headers;
        modified.append(Header::Origin, QByteArray("http://") + url.authority().toLatin1());
        QCOMPARE(post(modified, body).status, 403);
        modified = headers;
        modified.append(Header::Host, QByteArray("localhost:") + QByteArray::number(url.port()));
        QCOMPARE(post(modified, body).status, 400);
        modified = headers;
        modified.replaceOrAppend(Header::ContentType, "text/plain");
        QCOMPARE(post(modified, body).status, 415);
        modified = headers;
        modified.replaceOrAppend(Header::Accept, "application/json");
        QCOMPARE(post(modified, body).status, 406);

        const auto errorCode = [](const HttpsResponse &response) {
            return response.body.value(u"error"_s).toObject().value(u"code"_s).toInt();
        };
        const auto malformed = post(headers, "{");
        QCOMPARE(malformed.status, 400);
        QCOMPARE(errorCode(malformed), -32700);
        const auto batch = post(headers, "[]");
        QCOMPARE(batch.status, 400);
        QCOMPARE(errorCode(batch), -32600);
        const auto fractionalId = post(headers, mcpRequestBody(discover, mcpProtocol, 1.5));
        QCOMPARE(fractionalId.status, 400);
        QCOMPARE(errorCode(fractionalId), -32600);
        QVERIFY(!fractionalId.body.contains(u"id"_s));
        const auto missingCapabilities = post(headers, mcpRequestBody(discover, mcpProtocol, 2, false));
        QCOMPARE(missingCapabilities.status, 400);
        QCOMPARE(errorCode(missingCapabilities), -32602);
        const auto notification = post(headers, mcpRequestBody(u"notifications/initialized"_s, mcpProtocol, QJsonValue::Undefined));
        QCOMPARE(notification.status, 400);
        QVERIFY(notification.payload.isEmpty());

        modified = headers;
        modified.removeAll("Mcp-Method");
        const auto missingMethod = post(modified, body);
        QCOMPARE(missingMethod.status, 400);
        QCOMPARE(errorCode(missingMethod), -32020);
        modified = headers;
        modified.replaceOrAppend("Mcp-Protocol-Version", "2025-11-25");
        const auto mismatched = post(modified, body);
        QCOMPARE(mismatched.status, 400);
        QCOMPARE(errorCode(mismatched), -32020);
        const auto unsupported = post(modified, mcpRequestBody(discover, u"2025-11-25"_s, 3));
        QCOMPARE(unsupported.status, 400);
        QCOMPARE(errorCode(unsupported), -32022);
        const auto versionData = unsupported.body.value(u"error"_s).toObject().value(u"data"_s).toObject();
        QCOMPARE(versionData.value(u"supported"_s).toArray(), QJsonArray{mcpProtocol});
        QCOMPARE(versionData.value(u"requested"_s).toString(), u"2025-11-25"_s);
        modified = headers;
        modified.replaceOrAppend("Mcp-Method", "tools/list");
        const auto list = post(modified, mcpRequestBody(u"tools/list"_s, mcpProtocol, 4));
        QCOMPARE(list.status, 200);
        QCOMPARE(list.body.value(u"id"_s).toInt(), 4);
        QCOMPARE(list.body.value(u"result"_s).toObject().value(u"tools"_s).toArray().size(), 7);
        const auto name = u"Résumé"_s;
        const auto call = mcpRequestBody(u"tools/call"_s, mcpProtocol, 5, true, {{u"name"_s, name}});
        modified.replaceOrAppend("Mcp-Method", "tools/call");
        const auto missingName = post(modified, call);
        QCOMPARE(missingName.status, 400);
        QCOMPARE(errorCode(missingName), -32020);
        modified.append("Mcp-Name", "=?base64?" + name.toUtf8().toBase64() + "?=");
        const auto unsupportedCall = post(modified, call);
        QCOMPARE(unsupportedCall.status, 200);
        QCOMPARE(errorCode(unsupportedCall), -32602);

        const auto client = server.clientCredentials().createClient(u"REST fixture"_s, {source.mutationIdentity(), {}, false, false}, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto token = requestToken(connection, client.value(u"id"_s).toString(), client.value(u"secret"_s).toString().toLatin1());
        QCOMPARE(token.status, 200);
        const auto notebook = requestHttps(connection, u"/v1/notebooks/"_s + notebookId, bearer(token));
        QCOMPARE(notebook.status, 200);
        QCOMPARE(notebook.body.value(u"title"_s).toString(), title);
        const auto search = requestHttps(connection, u"/v1/search"_s, bearer(token), {}, QUrlQuery(u"q=McpTransportFixture&field=notebookTitle"_s));
        QCOMPARE(search.status, 200);
        const auto hits = search.body.value(u"items"_s).toArray();
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.first().toObject().value(u"item"_s).toObject().value(u"id"_s).toString(), notebookId);
        modified = headers;
        modified.replaceOrAppend(Header::Authorization, bearer(token).value(Header::Authorization));
        QCOMPARE(post(modified, body).status, 401);

        server.stop();
        QVERIFY(listener.listeningUrl().isEmpty());
        QCOMPARE(post(headers, body).networkError, QNetworkReply::ConnectionRefusedError);
    }
    QVERIFY(fixture.remove());
}

void FaristolApiServerTest::mcpOAuthAuthorization()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    QVERIFY(root.mkpath(u"library"_s));
    QVERIFY(root.mkpath(u"other"_s));
    const auto notebookId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    QVERIFY(
        writeFixtureFile(root.filePath(u"library/"_s + notebookId + u".md"_s), u"OAuth fixture\n\nid: %1\nparent_id: \ntype_: 2"_s.arg(notebookId).toUtf8()));

    SyncFolderSource source;
    LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
    source.open(root.filePath(u"library"_s), false);
    QTRY_VERIFY(library.apiMetadataReady());
    const auto identity = library.activeSource()->mutationIdentity();
    const McpOAuthFixture oauth{u"faristol-oauth-fixture"_s};
    bool allow = false;
    int decisions = 0;
    credentialTime = FaristolMcpOAuth::Clock::now();
    FaristolHttpsListener listener({},
                                   FaristolMcpOAuth::Configuration{
                                       {oauth.clientId, u"Faristol OAuth fixture"_s, QUrl(oauth.redirectUri)},
                                       [&](const FaristolMcpOAuth::ConsentRequest &) {
                                           ++decisions;
                                           auto promise = std::make_shared<QPromise<std::optional<FaristolMcpOAuth::Grant>>>();
                                           promise->start();
                                           auto future = promise->future();
                                           const auto decision = allow ? std::optional(FaristolMcpOAuth::Grant{identity, notebookId}) : std::nullopt;
                                           QTimer::singleShot(0, this, [promise, decision] {
                                               promise->addResult(decision);
                                               promise->finish();
                                           });
                                           return future;
                                       },
                                       [] {
                                           return credentialTime;
                                       },
                                   });
    FaristolServer server(library, listener, {}, statePaths(root));
    const auto error = server.start();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto connection = listener.connectionSettings();
    const auto origin = listener.listeningUrl().toString(QUrl::FullyEncoded);
    const auto resource = origin + u"/mcp"_s;
    const auto discover = [&](const QHttpHeaders &authorization) {
        return requestMcp(connection, u"server/discover"_s, authorization.value(Header::Authorization).toByteArray());
    };
    const auto challenge = discover({});
    QCOMPARE(challenge.status, 401);
    const QByteArray resourceChallenge = "resource_metadata=\"" + origin.toUtf8() + "/.well-known/oauth-protected-resource/mcp\"";
    QVERIFY(challenge.wwwAuthenticate.contains(resourceChallenge));
    const auto prm = requestHttps(connection, u"/.well-known/oauth-protected-resource/mcp"_s, {});
    QCOMPARE(prm.status, 200);
    QCOMPARE(prm.body.value(u"resource"_s).toString(), resource);
    const QJsonArray supportedScopes{u"library:read"_s, u"notes:write"_s, u"notebooks:write"_s};
    QCOMPARE(prm.body.value(u"scopes_supported"_s).toArray(), supportedScopes);
    const auto metadata = requestHttps(connection, u"/.well-known/oauth-authorization-server"_s, {});
    QCOMPARE(metadata.status, 200);
    QCOMPARE(metadata.body.value(u"issuer"_s).toString(), origin);
    QCOMPARE(metadata.body.value(u"scopes_supported"_s).toArray(), supportedScopes);
    // Loopback serves the public client and registered clients from one token endpoint.
    QCOMPARE(metadata.body.value(u"token_endpoint_auth_methods_supported"_s).toArray(), (QJsonArray{u"none"_s, u"client_secret_basic"_s}));
    QCOMPARE(metadata.body.value(u"grant_types_supported"_s).toArray(), (QJsonArray{u"authorization_code"_s, u"client_credentials"_s, u"refresh_token"_s}));

    const auto &verifier = oauth.verifier;
    const auto authorize = [&](const QString &audience) {
        return oauth.authorize(connection, audience);
    };
    const auto exchange = [&](const QString &code, const QString &audience, const QByteArray &proof) {
        return oauth.exchange(connection, code, audience, proof);
    };
    const auto refused = authorize(resource);
    QCOMPARE(refused.status, 303);
    const QUrlQuery refusedQuery(QUrl::fromEncoded(refused.location));
    QCOMPARE(refusedQuery.queryItemValue(u"error"_s), u"access_denied"_s);
    QVERIFY(!refusedQuery.hasQueryItem(u"code"_s));
    QCOMPARE(decisions, 1);
    QCOMPARE(authorize(origin + u"/v1"_s).status, 400);
    QCOMPARE(decisions, 1);

    allow = true;
    const auto accepted = authorize(resource);
    QCOMPARE(accepted.status, 303);
    const QUrlQuery approvedQuery(QUrl::fromEncoded(accepted.location));
    QCOMPARE(approvedQuery.queryItemValue(u"state"_s), u"fixture-state"_s);
    QCOMPARE(approvedQuery.queryItemValue(u"iss"_s, QUrl::FullyDecoded), origin);
    const auto code = approvedQuery.queryItemValue(u"code"_s);
    QVERIFY(!code.isEmpty());
    QCOMPARE(decisions, 2);
    QCOMPARE(exchange(code, origin + u"/v1"_s, verifier).status, 400);
    QCOMPARE(exchange(code, resource, QByteArray(64, 'M')).status, 400);
    const auto token = exchange(code, resource, verifier);
    QCOMPARE(token.status, 200);
    QCOMPARE(token.cacheControl, QByteArray("no-store"));
    QCOMPARE(token.body.value(u"expires_in"_s).toInt(), 900);
    QCOMPARE(token.body.value(u"refresh_token"_s).toString().size(), 64);
    QCOMPARE(exchange(code, resource, verifier).status, 400);
    QCOMPARE(discover(bearer(token)).status, 200);
    QVERIFY(!listener.connectionSettings().contains(u"access_token"_s));

    // Write scopes are known but not granted through this flow.
    const auto widened = oauth.authorize(connection, resource, u"library:read notes:write notebooks:write"_s);
    QCOMPARE(widened.status, 303);
    const auto widenedCode = QUrlQuery(QUrl::fromEncoded(widened.location)).queryItemValue(u"code"_s);
    QVERIFY(!widenedCode.isEmpty());
    QCOMPARE(decisions, 3);
    const auto widenedToken = exchange(widenedCode, resource, verifier);
    QCOMPARE(widenedToken.status, 200);
    QCOMPARE(widenedToken.body.value(u"scope"_s).toString(), u"library:read"_s);
    for (const auto &invalid : {u"library:read bogus:scope"_s, u"notes:write"_s}) {
        const auto rejected = oauth.authorize(connection, resource, invalid);
        QCOMPARE(rejected.status, 400);
        QCOMPARE(rejected.body.value(u"error"_s).toString(), u"invalid_scope"_s);
    }
    QCOMPARE(decisions, 3);

    QString createError;
    const auto rest = server.createScopedClient(u"REST fixture"_s, notebookId, createError);
    QVERIFY2(createError.isEmpty(), qPrintable(createError));
    const auto restToken = requestToken(connection, rest.value(u"id"_s).toString(), rest.value(u"secret"_s).toByteArray());
    QCOMPARE(restToken.status, 200);
    QCOMPARE(requestHttps(connection, u"/v1/notebooks"_s, bearer(restToken)).status, 200);
    QCOMPARE(requestHttps(connection, u"/v1/notebooks"_s, bearer(token)).status, 401);
    QCOMPARE(discover(bearer(restToken)).status, 401);
    // Registered clients with a /mcp-bound token also reach /mcp on loopback.
    const auto registeredMcpToken = requestToken(connection, rest.value(u"id"_s).toString(), rest.value(u"secret"_s).toByteArray(), QUrl(resource));
    QCOMPARE(registeredMcpToken.status, 200);
    QCOMPARE(discover(bearer(registeredMcpToken)).status, 200);
    // A registered writer gets every granted scope when it asks for none. Approve-flow tokens stay read-only.
    const auto writer = server.clientCredentials().createClient(u"MCP writer"_s, {identity, notebookId, true, true}, createError);
    QVERIFY2(!writer.isEmpty(), qPrintable(createError));
    const auto writerToken = requestToken(connection, writer.value(u"id"_s).toString(), writer.value(u"secret"_s).toByteArray(), QUrl(resource), {});
    QCOMPARE(writerToken.status, 200);
    QCOMPARE(writerToken.body.value(u"scope"_s).toString(), u"library:read notes:write notebooks:write"_s);
    const auto toolCount = [&](const HttpsResponse &token) {
        const auto list = requestMcp(connection, u"tools/list"_s, bearer(token).value(Header::Authorization).toByteArray());
        return list.status == 200 ? list.body.value(u"result"_s).toObject().value(u"tools"_s).toArray().size() : -1;
    };
    QCOMPARE(toolCount(writerToken), 17);
    QCOMPARE(toolCount(widenedToken), 7);

    source.open(root.filePath(u"other"_s), false);
    QTRY_VERIFY(library.apiMetadataReady() && library.activeSource()->mutationIdentity() != identity);
    const auto unapproved = discover(bearer(token));
    QCOMPARE(unapproved.status, 403);
    QVERIFY(unapproved.body.isEmpty());
    source.open(root.filePath(u"library"_s), false);
    QTRY_VERIFY(library.apiMetadataReady() && library.activeSource()->mutationIdentity() == identity);
    QCOMPARE(discover(bearer(token)).status, 200);

    const auto expiring = authorize(resource);
    QCOMPARE(expiring.status, 303);
    const auto expiringCode = QUrlQuery(QUrl::fromEncoded(expiring.location)).queryItemValue(u"code"_s);
    QVERIFY(!expiringCode.isEmpty());
    credentialTime += std::chrono::minutes(2);
    QCOMPARE(exchange(expiringCode, resource, verifier).status, 400);
    QCOMPARE(discover(bearer(token)).status, 200);

    credentialTime += std::chrono::minutes(13);
    QCOMPARE(discover(bearer(token)).status, 401);
    const auto renewed = authorize(resource);
    QCOMPARE(renewed.status, 303);
    const auto renewedCode = QUrlQuery(QUrl::fromEncoded(renewed.location)).queryItemValue(u"code"_s);
    const auto renewedToken = exchange(renewedCode, resource, verifier);
    QCOMPARE(renewedToken.status, 200);
    QCOMPARE(discover(bearer(renewedToken)).status, 200);
    listener.mcpOAuth->revoke();
    QCOMPARE(discover(bearer(renewedToken)).status, 401);
}

void FaristolApiServerTest::desktopMcpLifecycle()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto notebookId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    const auto siblingId = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
    const auto seedNotebook = [&](const QString &directory, const QString &id, const QString &title) {
        return root.mkpath(directory)
            && writeFixtureFile(root.filePath(directory + u'/' + id + u".md"_s), u"%1\n\nid: %2\nparent_id: \ntype_: 2"_s.arg(title, id).toUtf8());
    };
    QVERIFY(seedNotebook(u"library"_s, notebookId, u"First library notebook"_s));
    QVERIFY(seedNotebook(u"library"_s, siblingId, u"Unapproved notebook"_s));
    QVERIFY(seedNotebook(u"other-library"_s, notebookId, u"Second library notebook"_s));
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(root.filePath(u"settings.ini"_s), QSettings::IniFormat);
        FaristolApiHost host(library, statePaths(root), settings);
        QVERIFY(!host.mcpEnabled());
        QVERIFY(selectFixtureLibrary(root, source, library, host));
        const auto rest = host.createClient(u"Desktop REST fixture"_s, notebookId);
        QVERIFY2(!rest.isEmpty(), qPrintable(host.errorString()));
        QVERIFY2(host.start(u"127.0.0.1"_s, 0), qPrintable(host.errorString()));
        const auto connection = connectionSettings(host);
        const auto origin = host.listeningUrl();
        const auto resource = origin.toString(QUrl::FullyEncoded) + u"/mcp"_s;
        const auto restPath = u"/v1/notebooks/"_s + notebookId;
        const auto restToken = requestToken(connection, rest.value(u"id"_s).toString(), rest.value(u"secret"_s).toByteArray());
        QCOMPARE(restToken.status, 200);
        QCOMPARE(requestHttps(connection, restPath, bearer(restToken)).status, 200);
        QVERIFY(host.mcpUrl().isEmpty());
        QCOMPARE(requestMcp(connection, u"server/discover"_s).status, 404);

        host.setMcpEnabled(true);
        QCOMPARE(settings.value(u"ApiServer/mcpEnabled"_s).toBool(), true);
        QCOMPARE(host.mcpUrl(), QUrl(resource));
        QCOMPARE(requestMcp(connection, u"server/discover"_s).status, 401);
        const McpOAuthFixture oauth{u"faristol-local-client"_s};
        const auto authorize = [&] {
            return oauth.authorize(connection, resource);
        };
        // Drive the same pending-consent signal and resolution API as the desktop
        // dialog. Queue the decision so that the HTTP request is waiting for the
        // owner.
        const auto withOwner = [&](const auto &decide) {
            const auto decision = connect(
                &host,
                &FaristolApiHost::mcpConsentChanged,
                &host,
                [&host, decide] {
                    if (host.mcpConsentPending())
                        decide();
                },
                Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
            const auto response = authorize();
            disconnect(decision);
            return response;
        };
        QSignalSpy consent(&host, &FaristolApiHost::mcpConsentChanged);
        HttpsResponse concurrent;
        QVariantMap publicRequest;
        const auto denied = withOwner([&] {
            publicRequest = host.mcpConsentRequest();
            concurrent = authorize();
            host.resolveMcpConsent({});
        });
        QCOMPARE(publicRequest.value(u"registered"_s), QVariant(false));
        QCOMPARE(publicRequest.value(u"clientId"_s).toString(), u"faristol-local-client"_s);
        QCOMPARE(publicRequest.value(u"peer"_s).toString(), u"127.0.0.1"_s);
        QVERIFY(host.mcpConsentRequest().isEmpty());
        QCOMPARE(concurrent.status, 303);
        QCOMPARE(QUrlQuery(QUrl::fromEncoded(concurrent.location)).queryItemValue(u"error"_s), u"temporarily_unavailable"_s);
        QCOMPARE(denied.status, 303);
        QCOMPARE(QUrlQuery(QUrl::fromEncoded(denied.location)).queryItemValue(u"error"_s), u"access_denied"_s);
        QCOMPARE(consent.count(), 2);
        QVERIFY(!host.mcpConsentPending());

        const auto approve = [&] {
            return withOwner([&] {
                host.resolveMcpConsent(notebookId);
            });
        };
        const auto exchange = [&](const HttpsResponse &approved) {
            const QUrlQuery callback(QUrl::fromEncoded(approved.location));
            return oauth.exchange(connection, callback.queryItemValue(u"code"_s), resource, oauth.verifier);
        };
        const auto approved = approve();
        QCOMPARE(approved.status, 303);
        const auto mcpToken = exchange(approved);
        QCOMPARE(mcpToken.status, 200);
        const auto authorization = QByteArray("Bearer ") + mcpToken.body.value(u"access_token"_s).toString().toLatin1();
        const auto notebooks = requestMcp(connection, u"tools/call"_s, authorization, {{u"name"_s, u"list_notebooks"_s}});
        QCOMPARE(notebooks.status, 200);
        const auto items = notebooks.body.value(u"result"_s).toObject().value(u"structuredContent"_s).toObject().value(u"items"_s).toArray();
        QCOMPARE(items.size(), 1);
        QCOMPARE(items.first().toObject().value(u"id"_s).toString(), notebookId);

        // A registered client's prompt shows the stored grant and is decided without a notebook choice.
        const McpOAuthFixture registeredClient{rest.value(u"id"_s).toString()};
        QVariantMap registeredRequest;
        const auto registeredDecision = [&](bool approve) {
            const auto decision = connect(
                &host,
                &FaristolApiHost::mcpConsentChanged,
                &host,
                [&host, &registeredRequest, approve] {
                    if (!host.mcpConsentPending())
                        return;
                    registeredRequest = host.mcpConsentRequest();
                    host.resolveRegisteredMcpConsent(approve);
                },
                Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
            const auto response = registeredClient.authorize(connection, resource);
            disconnect(decision);
            return response;
        };
        const auto registeredDenied = registeredDecision(false);
        QCOMPARE(registeredDenied.status, 303);
        QCOMPARE(QUrlQuery(QUrl::fromEncoded(registeredDenied.location)).queryItemValue(u"error"_s), u"access_denied"_s);
        QCOMPARE(registeredRequest,
                 (QVariantMap{{u"registered"_s, true},
                              {u"name"_s, u"Desktop REST fixture"_s},
                              {u"clientId"_s, registeredClient.clientId},
                              {u"root"_s, notebookId},
                              {u"notebook"_s, u"First library notebook"_s},
                              {u"notesWrite"_s, false},
                              {u"notebooksWrite"_s, false},
                              {u"peer"_s, u"127.0.0.1"_s}}));
        QVERIFY(host.mcpConsentRequest().isEmpty());
        const auto registeredApproved = registeredDecision(true);
        QCOMPARE(registeredApproved.status, 303);
        const auto registeredCode = QUrlQuery(QUrl::fromEncoded(registeredApproved.location)).queryItemValue(u"code"_s);
        QVERIFY(!registeredCode.isEmpty());
        // The approved code redeems on loopback with client_secret_basic and PKCE for the stored grant's scopes.
        const auto registeredToken = registeredClient.exchange(connection,
                                                               registeredCode,
                                                               resource,
                                                               registeredClient.verifier,
                                                               basicCredentials(registeredClient.clientId, rest.value(u"secret"_s).toByteArray()));
        QCOMPARE(registeredToken.status, 200);
        QCOMPARE(registeredToken.body.value(u"scope"_s).toString(), u"library:read"_s);
        QCOMPARE(requestMcp(connection, u"server/discover"_s, bearer(registeredToken).value(Header::Authorization).toByteArray()).status, 200);
        const auto registeredBasic = basicCredentials(registeredClient.clientId, rest.value(u"secret"_s).toByteArray());
        const auto publicRefreshed = oauth.refresh(connection, mcpToken);
        QCOMPARE(publicRefreshed.status, 200);
        const auto registeredRefreshed = registeredClient.refresh(connection, registeredToken, registeredBasic);
        QCOMPARE(registeredRefreshed.status, 200);

        host.setMcpEnabled(false);
        QCOMPARE(settings.value(u"ApiServer/mcpEnabled"_s), QVariant(false));
        QVERIFY(host.mcpUrl().isEmpty());
        QCOMPARE(requestMcp(connection, u"server/discover"_s, authorization).status, 404);
        QCOMPARE(requestHttps(connection, restPath, bearer(restToken)).status, 200);
        host.setMcpEnabled(true);
        QCOMPARE(requestMcp(connection, u"server/discover"_s, authorization).status, 401);
        // MCP off ended both refresh families.
        QCOMPARE(oauthError(oauth.refresh(connection, publicRefreshed)), u"400 invalid_grant"_s);
        QCOMPARE(oauthError(registeredClient.refresh(connection, registeredRefreshed, registeredBasic)), u"400 invalid_grant"_s);
        QCOMPARE(requestMcp(connection, u"server/discover"_s, bearer(registeredRefreshed).value(Header::Authorization).toByteArray()).status, 401);

        const auto renewed = exchange(approve());
        QCOMPARE(renewed.status, 200);
        const auto renewedAuthorization = QByteArray("Bearer ") + renewed.body.value(u"access_token"_s).toString().toLatin1();
        QCOMPARE(requestMcp(connection, u"server/discover"_s, renewedAuthorization).status, 200);
        source.open(root.filePath(u"other-library"_s), false);
        QTRY_VERIFY(!host.running() && library.apiMetadataReady());
        QVERIFY(host.selectedLibrary().isEmpty());
        QVERIFY(host.mcpUrl().isEmpty());
        QCOMPARE(requestMcp(connection, u"server/discover"_s, renewedAuthorization).networkError, QNetworkReply::ConnectionRefusedError);
        QVERIFY(host.selectCurrentLibrary());
        // Keep the HTTPS origin fixed so the old bearer must be refused even at its
        // original audience.
        QVERIFY2(host.start(u"127.0.0.1"_s, origin.port()), qPrintable(host.errorString()));
        QCOMPARE(host.mcpUrl(), QUrl(resource));
        QCOMPARE(requestMcp(connectionSettings(host), u"server/discover"_s, renewedAuthorization).status, 401);
        // The stop ended the refresh family too.
        QCOMPARE(oauthError(oauth.refresh(connectionSettings(host), renewed)), u"400 invalid_grant"_s);
    }
    QVERIFY(fixture.remove());
}

// Seam: replace FaristolHttpsListener::isLoopback before start to run the non-loopback paths on 127.0.0.1.
void FaristolApiServerTest::nonLoopbackMcpListener()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto notebookId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    const auto outsideId = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
    const auto insideNote = u"11111111111111111111111111111111"_s;
    const auto outsideNote = u"22222222222222222222222222222222"_s;
    QVERIFY(root.mkpath(u"library"_s));
    QVERIFY(writeFixtureFile(root.filePath(u"library/info.json"_s), R"({"version":3})"));
    for (const auto &[id, title] : {std::pair{notebookId, u"Network fixture"_s}, std::pair{outsideId, u"Outside fixture"_s}})
        QVERIFY(writeFixtureFile(root.filePath(u"library/"_s + id + u".md"_s), u"%1\n\nid: %2\nparent_id: \ntype_: 2"_s.arg(title, id).toUtf8()));
    for (const auto &[id, parent] : {std::pair{insideNote, notebookId}, std::pair{outsideNote, outsideId}})
        QVERIFY(writeFixtureFile(
            root.filePath(u"library/"_s + id + u".md"_s),
            u"Lighthouse report\n\nThe lighthouse fixture body.\n\nid: %1\nparent_id: %2\nupdated_time: 2023-11-14T22:13:20.000Z\nmarkup_language: 1\nencryption_applied: 0\ntype_: 1"_s
                .arg(id, parent)
                .toUtf8()));
    SyncFolderSource source;
    LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
    source.open(root.filePath(u"library"_s), false);
    QTRY_VERIFY(library.apiMetadataReady());
    const McpOAuthFixture oauth{u"faristol-network-fixture"_s};
    int decisions = 0;
    FaristolHttpsListener listener({},
                                   FaristolMcpOAuth::Configuration{
                                       {oauth.clientId, u"Faristol network fixture"_s, QUrl(oauth.redirectUri)},
                                       [&](const FaristolMcpOAuth::ConsentRequest &) {
                                           ++decisions;
                                           return QtFuture::makeReadyValueFuture(std::optional<FaristolMcpOAuth::Grant>());
                                       },
                                   });
    listener.isLoopback = [](const QHostAddress &) {
        return false;
    };
    FaristolServer server(library, listener, {}, statePaths(root));
    const auto error = server.start();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    // Registered clients sign in here. The public client is refused before any consent is opened.
    QVERIFY(listener.mcpOAuth);
    const auto connection = listener.connectionSettings();
    const auto origin = listener.listeningUrl().toString(QUrl::FullyEncoded);
    const auto resource = origin + u"/mcp"_s;
    QCOMPARE(listener.mcpUrl(), QUrl(resource));

    const auto publicAuthorize = oauth.authorize(connection, resource);
    QCOMPARE(publicAuthorize.status, 400);
    QCOMPARE(publicAuthorize.body.value(u"error"_s).toString(), u"invalid_request"_s);
    const auto publicExchange = oauth.exchange(connection, QString(64, u'0'), resource, oauth.verifier);
    QCOMPARE(publicExchange.status, 400);
    QCOMPARE(publicExchange.body.value(u"error"_s).toString(), u"invalid_client"_s);
    QCOMPARE(decisions, 0);

    const auto metadata = requestHttps(connection, u"/.well-known/oauth-authorization-server"_s, {});
    QCOMPARE(metadata.status, 200);
    const QJsonObject expected{{u"issuer"_s, origin},
                               {u"authorization_endpoint"_s, QString(origin + u"/mcp/oauth/authorize"_s)},
                               {u"token_endpoint"_s, QString(origin + u"/mcp/oauth/token"_s)},
                               {u"scopes_supported"_s, QJsonArray{u"library:read"_s, u"notes:write"_s, u"notebooks:write"_s}},
                               {u"response_types_supported"_s, QJsonArray{u"code"_s}},
                               {u"grant_types_supported"_s, QJsonArray{u"authorization_code"_s, u"client_credentials"_s, u"refresh_token"_s}},
                               {u"token_endpoint_auth_methods_supported"_s, QJsonArray{u"client_secret_basic"_s}},
                               {u"code_challenge_methods_supported"_s, QJsonArray{u"S256"_s}},
                               {u"authorization_response_iss_parameter_supported"_s, true}};
    QCOMPARE(metadata.body, expected);
    const auto prm = requestHttps(connection, u"/.well-known/oauth-protected-resource/mcp"_s, {});
    QCOMPARE(prm.status, 200);
    QCOMPARE(prm.body.value(u"resource"_s).toString(), resource);
    const auto challenge = requestMcp(connection, u"server/discover"_s);
    QCOMPARE(challenge.status, 401);
    QCOMPARE(challenge.wwwAuthenticate,
             "Bearer resource_metadata=\"" + origin.toUtf8() + "/.well-known/oauth-protected-resource/mcp\", scope=\"library:read\"");

    QString createError;
    const auto client = server.createScopedClient(u"Network client"_s, notebookId, createError);
    QVERIFY2(createError.isEmpty(), qPrintable(createError));
    const auto id = client.value(u"id"_s).toString();
    const auto secret = client.value(u"secret"_s).toByteArray();
    const auto bound = requestToken(connection, id, secret, QUrl(resource));
    QCOMPARE(bound.status, 200);
    const auto mcpBearer = bearer(bound).value(Header::Authorization).toByteArray();
    QCOMPARE(requestMcp(connection, u"server/discover"_s, mcpBearer).status, 200);
    const auto plain = requestToken(connection, id, secret);
    QCOMPARE(requestMcp(connection, u"server/discover"_s, bearer(plain).value(Header::Authorization).toByteArray()).status, 401);
    QCOMPARE(requestHttps(connection, u"/v1/notebooks"_s, bearer(bound)).status, 401);
    const auto restTarget = requestToken(connection, id, secret, QUrl(origin + u"/v1"_s));
    QCOMPARE(restTarget.status, 400);
    QVERIFY(restTarget.body == QJsonObject({{u"error"_s, u"invalid_target"_s}}));

    // Read tools see only the grant root, not the notebook or note outside it.
    const auto call = [&](const QString &name, const QJsonObject &arguments) {
        return requestMcp(connection, u"tools/call"_s, mcpBearer, {{u"name"_s, name}, {u"arguments"_s, arguments}});
    };
    const auto itemIds = [](const HttpsResponse &response, bool hits) {
        QSet<QString> ids;
        const auto items = response.body.value(u"result"_s).toObject().value(u"structuredContent"_s).toObject().value(u"items"_s).toArray();
        for (const auto value : items)
            ids.insert((hits ? value.toObject().value(u"item"_s).toObject() : value.toObject()).value(u"id"_s).toString());
        return ids;
    };
    const auto notebooks = call(u"list_notebooks"_s, {});
    QCOMPARE(notebooks.status, 200);
    QCOMPARE(itemIds(notebooks, false), QSet<QString>{notebookId});
    const auto hits = call(u"search_library"_s, {{u"query"_s, u"lighthouse"_s}, {u"field"_s, u"noteBody"_s}});
    QCOMPARE(hits.status, 200);
    QCOMPARE(itemIds(hits, true), QSet<QString>{insideNote});
    for (const auto &response : {notebooks, hits}) {
        QVERIFY(!response.payload.contains(outsideId.toLatin1()));
        QVERIFY(!response.payload.contains(outsideNote.toLatin1()));
        QVERIFY(!response.payload.contains("Outside fixture"));
    }

    const auto ungranted = server.clientCredentials().createClient(u"Ungranted client"_s, createError);
    QVERIFY2(createError.isEmpty(), qPrintable(createError));
    const auto ungrantedToken = requestToken(connection, ungranted.value(u"id"_s).toString(), ungranted.value(u"secret"_s).toByteArray(), QUrl(resource));
    QCOMPARE(ungrantedToken.status, 200);
    QCOMPARE(requestMcp(connection, u"server/discover"_s, bearer(ungrantedToken).value(Header::Authorization).toByteArray()).status, 403);

    const auto replaced = server.createScopedClient(u"Replaced client"_s, notebookId, createError);
    QVERIFY2(createError.isEmpty(), qPrintable(createError));
    const auto replacedId = replaced.value(u"id"_s).toString();
    const auto beforeRotation = bearer(requestToken(connection, replacedId, replaced.value(u"secret"_s).toByteArray(), QUrl(resource)));
    QCOMPARE(requestMcp(connection, u"server/discover"_s, beforeRotation.value(Header::Authorization).toByteArray()).status, 200);
    const auto rotated = server.clientCredentials().rotateClient(replacedId, createError).value(u"secret"_s).toByteArray();
    QVERIFY2(createError.isEmpty(), qPrintable(createError));
    QCOMPARE(requestMcp(connection, u"server/discover"_s, beforeRotation.value(Header::Authorization).toByteArray()).status, 401);
    const auto beforeRevocation = bearer(requestToken(connection, replacedId, rotated, QUrl(resource)));
    QCOMPARE(requestMcp(connection, u"server/discover"_s, beforeRevocation.value(Header::Authorization).toByteArray()).status, 200);
    QVERIFY2(server.clientCredentials().revokeClient(replacedId, createError), qPrintable(createError));
    QCOMPARE(requestMcp(connection, u"server/discover"_s, beforeRevocation.value(Header::Authorization).toByteArray()).status, 401);

    listener.setMcpEnabled(false);
    QVERIFY(listener.mcpUrl().isEmpty());
    QCOMPARE(requestMcp(connection, u"server/discover"_s, mcpBearer).status, 404);
    QCOMPARE(requestHttps(connection, u"/.well-known/oauth-authorization-server"_s, {}).status, 404);
    QCOMPARE(requestHttps(connection, u"/.well-known/oauth-protected-resource/mcp"_s, {}).status, 404);
    QCOMPARE(requestHttps(connection, u"/v1/notebooks"_s, bearer(plain)).status, 200);
}

// A registered client signs in with the authorization code flow on a non-loopback listener.
void FaristolApiServerTest::registeredMcpAuthorizationCode()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto notebookId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    QVERIFY(root.mkpath(u"library"_s));
    QVERIFY(writeFixtureFile(root.filePath(u"library/"_s + notebookId + u".md"_s),
                             u"Registered fixture\n\nid: %1\nparent_id: \ntype_: 2"_s.arg(notebookId).toUtf8()));
    SyncFolderSource source;
    LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
    source.open(root.filePath(u"library"_s), false);
    QTRY_VERIFY(library.apiMetadataReady());
    const auto identity = library.activeSource()->mutationIdentity();
    const auto paths = statePaths(root);
    credentialTime = {};
    FaristolClientCredentials credentials(paths.credentials, [] {
        return credentialTime;
    });
    QString error;
    const auto writer = credentials.createClient(u"Registered writer"_s, {identity, notebookId, true, true}, error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto other = credentials.createClient(u"Other client"_s, {identity, notebookId}, error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto writerId = writer.value(u"id"_s).toString();
    auto writerSecret = writer.value(u"secret"_s).toByteArray();

    const McpOAuthFixture publicClient{u"faristol-network-fixture"_s};
    std::optional<FaristolMcpOAuth::ConsentRequest> asked;
    enum class Owner {
        Approve,
        Deny,
        Abandon
    } owner = Owner::Approve;
    FaristolHttpsListener listener({},
                                   FaristolMcpOAuth::Configuration{
                                       {publicClient.clientId, u"Faristol network fixture"_s, QUrl(publicClient.redirectUri)},
                                       [&](const FaristolMcpOAuth::ConsentRequest &request) {
                                           asked = request;
                                           if (owner == Owner::Abandon) {
                                               // The prompt goes away without a decision: the destroyed promise cancels the future.
                                               QPromise<std::optional<FaristolMcpOAuth::Grant>> promise;
                                               promise.start();
                                               return promise.future();
                                           }
                                           // Any approval counts. The stored grant wins over the returned one.
                                           return QtFuture::makeReadyValueFuture(owner == Owner::Approve
                                                                                     ? std::optional(FaristolMcpOAuth::Grant{"other", {}, false, false})
                                                                                     : std::optional<FaristolMcpOAuth::Grant>());
                                       },
                                       [] {
                                           return credentialTime;
                                       },
                                   });
    listener.isLoopback = [](const QHostAddress &) {
        return false;
    };
    error = listener.start(library, credentials, {}, paths);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto connection = listener.connectionSettings();
    const auto origin = listener.listeningUrl().toString(QUrl::FullyEncoded);
    const auto resource = origin + u"/mcp"_s;

    const auto metadata = requestHttps(connection, u"/.well-known/oauth-authorization-server"_s, {});
    QCOMPARE(metadata.status, 200);
    const QJsonObject expected{{u"issuer"_s, origin},
                               {u"authorization_endpoint"_s, QString(origin + u"/mcp/oauth/authorize"_s)},
                               {u"token_endpoint"_s, QString(origin + u"/mcp/oauth/token"_s)},
                               {u"scopes_supported"_s, QJsonArray{u"library:read"_s, u"notes:write"_s, u"notebooks:write"_s}},
                               {u"response_types_supported"_s, QJsonArray{u"code"_s}},
                               {u"grant_types_supported"_s, QJsonArray{u"authorization_code"_s, u"client_credentials"_s, u"refresh_token"_s}},
                               {u"token_endpoint_auth_methods_supported"_s, QJsonArray{u"client_secret_basic"_s}},
                               {u"code_challenge_methods_supported"_s, QJsonArray{u"S256"_s}},
                               {u"authorization_response_iss_parameter_supported"_s, true}};
    QCOMPARE(metadata.body, expected);

    // The public client stays loopback-only.
    const auto publicAuthorize = publicClient.authorize(connection, resource);
    QCOMPARE(publicAuthorize.status, 400);
    QVERIFY(publicAuthorize.location.isEmpty());
    QCOMPARE(publicClient.exchange(connection, QString(64, u'0'), resource, publicClient.verifier).body.value(u"error"_s).toString(), u"invalid_client"_s);
    QVERIFY(!asked);

    const auto tokenForm = [&](const McpOAuthFixture &client, const QString &code) {
        return QUrlQuery{
            {u"grant_type"_s, u"authorization_code"_s},
            {u"code"_s, code},
            {u"redirect_uri"_s, client.redirectUri},
            {u"code_verifier"_s, QString::fromLatin1(client.verifier)},
            {u"resource"_s, resource},
        };
    };
    const auto postToken = [&](const QUrlQuery &form, const QByteArray &authorization) {
        QHttpHeaders headers;
        headers.append(Header::ContentType, "application/x-www-form-urlencoded");
        headers.append(Header::Authorization, authorization);
        return requestHttps(connection, u"/mcp/oauth/token"_s, headers, form.query(QUrl::FullyEncoded).toLatin1());
    };
    const auto exchange = [&](const McpOAuthFixture &client, const QString &code, const QByteArray &authorization) {
        return postToken(tokenForm(client, code), authorization);
    };
    const auto codeOf = [](const HttpsResponse &response) {
        return QUrlQuery(QUrl::fromEncoded(response.location)).queryItemValue(u"code"_s);
    };

    McpOAuthFixture client{writerId, u"http://localhost:53682/callback"_s};
    for (const auto &redirect : {u"http://192.0.2.1:53682/callback"_s,
                                 u"http://127.0.0.1:53682/callback?x=1"_s,
                                 u"http://127.0.0.1/callback"_s,
                                 u"https://127.0.0.1:53682/callback"_s,
                                 u"http://user@127.0.0.1:53682/callback"_s}) {
        McpOAuthFixture unsafe{writerId, redirect};
        const auto refused = unsafe.authorize(connection, resource);
        QCOMPARE(refused.status, 400);
        QVERIFY(refused.location.isEmpty());
    }
    QCOMPARE(McpOAuthFixture{QString(32, u'c')}.authorize(connection, resource).status, 400);
    const auto unknownScope = client.authorize(connection, resource, u"library:read bogus:scope"_s);
    QCOMPARE(unknownScope.status, 400);
    QCOMPARE(unknownScope.body.value(u"error"_s).toString(), u"invalid_scope"_s);
    QVERIFY(!asked);

    // Every block below stays within the limiter's 10 requests per peer, then moves past its 60 s window.
    credentialTime += std::chrono::seconds(60);
    const auto approved = client.authorize(connection, resource, u"library:read"_s);
    QCOMPARE(approved.status, 303);
    QVERIFY(approved.location.startsWith("http://localhost:53682/callback?code="));
    QCOMPARE(QUrlQuery(QUrl::fromEncoded(approved.location)).queryItemValue(u"state"_s), u"fixture-state"_s);
    QVERIFY(asked && asked->registered && asked->clientId == writerId && asked->name == u"Registered writer"_s && asked->grant);
    QCOMPARE(asked->grant->library, identity);
    QVERIFY(asked->peer.isLoopback());
    const auto code = codeOf(approved);

    const auto wrongSecret = exchange(client, code, basicCredentials(writerId, QByteArray(64, 'f')));
    QCOMPARE(wrongSecret.status, 401);
    QCOMPARE(wrongSecret.wwwAuthenticate, QByteArray("Basic realm=\"Faristol\""));
    const auto crossClient = exchange(client, code, basicCredentials(other.value(u"id"_s).toString(), other.value(u"secret"_s).toByteArray()));
    QCOMPARE(crossClient.body.value(u"error"_s).toString(), u"invalid_grant"_s);
    McpOAuthFixture moved{writerId, u"http://localhost:53683/callback"_s};
    QCOMPARE(exchange(moved, code, basicCredentials(writerId, writerSecret)).body.value(u"error"_s).toString(), u"invalid_grant"_s);
    const auto token = exchange(client, code, basicCredentials(writerId, writerSecret));
    QCOMPARE(token.status, 200);
    QCOMPARE(token.body.value(u"scope"_s).toString(), u"library:read notes:write notebooks:write"_s);
    QCOMPARE(token.body.value(u"refresh_token"_s).toString().size(), 64);
    QCOMPARE(token.cacheControl, QByteArray("no-store"));
    const auto list = requestMcp(connection, u"tools/list"_s, bearer(token).value(Header::Authorization).toByteArray());
    QCOMPARE(list.body.value(u"result"_s).toObject().value(u"tools"_s).toArray().size(), 17);
    QCOMPARE(exchange(client, code, basicCredentials(writerId, writerSecret)).body.value(u"error"_s).toString(), u"invalid_grant"_s);

    credentialTime += std::chrono::seconds(60);
    McpOAuthFixture narrowed{writerId, u"http://[::1]:49153/cb"_s};
    const auto narrowedToken =
        exchange(narrowed, codeOf(narrowed.authorize(connection, resource, u"library:read notes:write"_s)), basicCredentials(writerId, writerSecret));
    QCOMPARE(narrowedToken.body.value(u"scope"_s).toString(), u"library:read notes:write"_s);
    const auto callbackError = [&] {
        return QUrlQuery(QUrl::fromEncoded(client.authorize(connection, resource).location)).queryItemValue(u"error"_s);
    };
    owner = Owner::Deny;
    QCOMPARE(callbackError(), u"access_denied"_s);
    owner = Owner::Abandon;
    QCOMPARE(callbackError(), u"access_denied"_s);
    owner = Owner::Approve;
    const auto beforeRotation = codeOf(client.authorize(connection, resource));
    writerSecret = credentials.rotateClient(writerId, error).value(u"secret"_s).toByteArray();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(exchange(client, beforeRotation, basicCredentials(writerId, writerSecret)).body.value(u"error"_s).toString(), u"invalid_grant"_s);
    QCOMPARE(requestMcp(connection, u"tools/list"_s, bearer(token).value(Header::Authorization).toByteArray()).status, 401);

    QHttpHeaders form;
    form.append(Header::ContentType, "application/x-www-form-urlencoded");
    form.append(Header::Authorization, basicCredentials(writerId, writerSecret));
    const auto clientCredentials =
        requestHttps(connection, u"/mcp/oauth/token"_s, form, "grant_type=client_credentials&resource=" + resource.toUtf8().toPercentEncoding());
    QCOMPARE(clientCredentials.status, 200);
    QCOMPARE(clientCredentials.body.value(u"scope"_s).toString(), u"library:read notes:write notebooks:write"_s);
    QVERIFY(!clientCredentials.body.contains(u"refresh_token"_s));

    // Token requests that must not redeem a live code.
    credentialTime += std::chrono::seconds(60);
    const auto live = codeOf(client.authorize(connection, resource));
    QVERIFY(!live.isEmpty());
    const auto otherId = other.value(u"id"_s).toString();
    const auto otherSecret = other.value(u"secret"_s).toByteArray();
    struct Refusal {
        QString name;
        QByteArray authorization;
        std::function<void(QUrlQuery &)> edit;
        QString expected;
    };
    const std::array refusals{
        Refusal{u"missing verifier"_s,
                basicCredentials(writerId, writerSecret),
                [](QUrlQuery &form) {
                    form.removeQueryItem(u"code_verifier"_s);
                },
                u"400 invalid_grant"_s},
        Refusal{u"wrong verifier"_s,
                basicCredentials(writerId, writerSecret),
                [](QUrlQuery &form) {
                    form.removeQueryItem(u"code_verifier"_s);
                    form.addQueryItem(u"code_verifier"_s, QString(64, u'W'));
                },
                u"400 invalid_grant"_s},
        Refusal{u"public client in Basic"_s, basicCredentials(publicClient.clientId, writerSecret), [](QUrlQuery &) { }, u"401 invalid_client"_s},
        Refusal{u"client_id differs from Basic"_s,
                basicCredentials(writerId, writerSecret),
                [&otherId](QUrlQuery &form) {
                    form.addQueryItem(u"client_id"_s, otherId);
                },
                u"401 invalid_client"_s},
        Refusal{u"client_secret in the form"_s,
                basicCredentials(writerId, writerSecret),
                [&writerSecret](QUrlQuery &form) {
                    form.addQueryItem(u"client_secret"_s, QString::fromLatin1(writerSecret));
                },
                u"400 invalid_request"_s},
    };
    for (const auto &refusal : refusals) {
        auto request = tokenForm(client, live);
        refusal.edit(request);
        const auto response = postToken(request, refusal.authorization);
        QCOMPARE(refusal.name + u' ' + QString::number(response.status) + u' ' + response.body.value(u"error"_s).toString(),
                 refusal.name + u' ' + refusal.expected);
    }
    const auto expiring = codeOf(client.authorize(connection, resource));
    QVERIFY(!expiring.isEmpty());
    credentialTime += std::chrono::minutes(2);
    QCOMPARE(exchange(client, expiring, basicCredentials(writerId, writerSecret)).body.value(u"error"_s).toString(), u"invalid_grant"_s);

    // A registry change between authorize and exchange invalidates the code.
    const McpOAuthFixture otherClient{otherId, u"http://127.0.0.1:53684/cb"_s};
    const auto changedBeforeExchange = [&](const auto &change) {
        const auto pending = codeOf(otherClient.authorize(connection, resource));
        if (pending.isEmpty() || !change())
            return HttpsResponse{};
        return exchange(otherClient, pending, basicCredentials(otherId, otherSecret));
    };
    const auto setOtherGrant = [&](std::optional<FaristolClientCredentials::Grant> grant) {
        return credentials.setGrant(otherId, std::move(grant), error);
    };
    const FaristolClientCredentials::Grant otherGrant{identity, notebookId};
    const auto movedLibrary = changedBeforeExchange([&] {
        return setOtherGrant(FaristolClientCredentials::Grant{"another library", notebookId});
    });
    QCOMPARE(movedLibrary.body.value(u"error"_s).toString(), u"invalid_grant"_s);
    QVERIFY2(setOtherGrant(otherGrant), qPrintable(error));
    const auto removedGrant = changedBeforeExchange([&] {
        return setOtherGrant(std::nullopt);
    });
    QCOMPARE(removedGrant.body.value(u"error"_s).toString(), u"invalid_grant"_s);
    QVERIFY2(setOtherGrant(otherGrant), qPrintable(error));
    // Restoring the grant before the exchange does not revive the code.
    credentialTime += std::chrono::seconds(60);
    const auto removedAndRestored = changedBeforeExchange([&] {
        return setOtherGrant(std::nullopt) && setOtherGrant(otherGrant);
    });
    QCOMPARE(removedAndRestored.body.value(u"error"_s).toString(), u"invalid_grant"_s);
    // A revoked client can no longer authenticate, so the code is refused before it is looked up.
    const auto revoked = changedBeforeExchange([&] {
        return credentials.revokeClient(otherId, error);
    });
    QCOMPARE(revoked.status, 401);
    QCOMPARE(revoked.body.value(u"error"_s).toString(), u"invalid_client"_s);

    // Authorize and token requests from registered clients share the client_credentials limiter.
    credentialTime += std::chrono::seconds(60);
    HttpsResponse limited;
    for (int i = 0; i < 11 && limited.status != 429; ++i)
        limited = McpOAuthFixture{QString(32, u'c')}.authorize(connection, resource);
    QCOMPARE(limited.status, 429);
    QVERIFY(!limited.retryAfter.isEmpty());
    QCOMPARE(exchange(client, QString(64, u'0'), basicCredentials(writerId, writerSecret)).status, 429);
    listener.stop();
}

// The loopback public client renews its access token with rotating refresh tokens.
void FaristolApiServerTest::mcpRefreshPublicClient()
{
    using namespace std::chrono_literals;
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto notebookId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    QVERIFY(root.mkpath(u"library"_s));
    QVERIFY(
        writeFixtureFile(root.filePath(u"library/"_s + notebookId + u".md"_s), u"Refresh fixture\n\nid: %1\nparent_id: \ntype_: 2"_s.arg(notebookId).toUtf8()));
    SyncFolderSource source;
    LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
    source.open(root.filePath(u"library"_s), false);
    QTRY_VERIFY(library.apiMetadataReady());
    const auto identity = library.activeSource()->mutationIdentity();
    const McpOAuthFixture oauth{u"faristol-refresh-fixture"_s};
    credentialTime = {};
    FaristolHttpsListener listener({},
                                   FaristolMcpOAuth::Configuration{
                                       {oauth.clientId, u"Faristol refresh fixture"_s, QUrl(oauth.redirectUri)},
                                       [&](const FaristolMcpOAuth::ConsentRequest &) {
                                           return QtFuture::makeReadyValueFuture(std::optional(FaristolMcpOAuth::Grant{identity, notebookId}));
                                       },
                                       [] {
                                           return credentialTime;
                                       },
                                   });
    FaristolServer server(library, listener, {}, statePaths(root));
    const auto error = server.start();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto connection = listener.connectionSettings();
    const auto origin = listener.listeningUrl().toString(QUrl::FullyEncoded);
    const auto resource = origin + u"/mcp"_s;
    const auto signIn = [&] {
        const auto approved = oauth.authorize(connection, resource);
        return oauth.exchange(connection, QUrlQuery(QUrl::fromEncoded(approved.location)).queryItemValue(u"code"_s), resource, oauth.verifier);
    };
    const auto discover = [&](const HttpsResponse &token) {
        return requestMcp(connection, u"server/discover"_s, bearer(token).value(Header::Authorization).toByteArray()).status;
    };
    const auto refresh = [&](const HttpsResponse &token, const QList<std::pair<QString, QString>> &extra = {}) {
        return oauth.refresh(connection, token, {}, extra);
    };

    // Each refresh rotates the refresh token and replaces the access token.
    const auto token = signIn();
    QCOMPARE(token.status, 200);
    QCOMPARE(token.body.value(u"refresh_token"_s).toString().size(), 64);
    const auto rotated = refresh(token);
    QCOMPARE(rotated.status, 200);
    QCOMPARE(rotated.cacheControl, QByteArray("no-store"));
    QCOMPARE(rotated.body.value(u"token_type"_s).toString(), u"Bearer"_s);
    QCOMPARE(rotated.body.value(u"expires_in"_s).toInt(), 900);
    QCOMPARE(rotated.body.value(u"scope"_s).toString(), u"library:read"_s);
    QCOMPARE(rotated.body.value(u"refresh_token"_s).toString().size(), 64);
    QVERIFY(rotated.body.value(u"refresh_token"_s) != token.body.value(u"refresh_token"_s));
    QVERIFY(rotated.body.value(u"access_token"_s) != token.body.value(u"access_token"_s));
    QCOMPARE(discover(token), 401);
    QCOMPARE(discover(rotated), 200);
    // A replayed refresh token ends the family and its live access token.
    QCOMPARE(oauthError(refresh(token)), u"400 invalid_grant"_s);
    QCOMPARE(discover(rotated), 401);
    QCOMPARE(oauthError(refresh(rotated)), u"400 invalid_grant"_s);

    // Refused requests that do not end the family.
    QString createError;
    const auto registered = server.createScopedClient(u"Registered fixture"_s, notebookId, createError);
    QVERIFY2(createError.isEmpty(), qPrintable(createError));
    const auto registeredBasic = basicCredentials(registered.value(u"id"_s).toString(), registered.value(u"secret"_s).toByteArray());
    const auto bound = signIn();
    QCOMPARE(bound.status, 200);
    HttpsResponse unknown;
    unknown.body.insert(u"refresh_token"_s, QString(64, u'0'));
    HttpsResponse malformed;
    malformed.body.insert(u"refresh_token"_s, u"short"_s);
    QCOMPARE(oauthError(McpOAuthFixture{u"another-client"_s}.refresh(connection, bound)), u"400 invalid_client"_s);
    QCOMPARE(oauthError(oauth.refresh(connection, bound, registeredBasic)), u"400 invalid_grant"_s);
    QCOMPARE(oauthError(oauth.refresh(connection, bound, basicCredentials(oauth.clientId, QByteArray(64, 'f')))), u"401 invalid_client"_s);
    QCOMPARE(oauthError(refresh(bound, {{u"resource"_s, origin + u"/v1"_s}})), u"400 invalid_target"_s);
    QCOMPARE(oauthError(refresh(bound, {{u"scope"_s, u"library:read notes:write"_s}})), u"400 invalid_scope"_s);
    QCOMPARE(oauthError(refresh(bound, {{u"scope"_s, u"bogus:scope"_s}})), u"400 invalid_scope"_s);
    QCOMPARE(oauthError(refresh(unknown)), u"400 invalid_grant"_s);
    QCOMPARE(oauthError(refresh(malformed)), u"400 invalid_grant"_s);
    QCOMPARE(discover(bound), 200);
    const auto stillValid = refresh(bound, {{u"resource"_s, resource}, {u"scope"_s, u"library:read"_s}});
    QCOMPARE(stillValid.status, 200);
    QCOMPARE(stillValid.body.value(u"scope"_s).toString(), u"library:read"_s);

    // The family ends 24 hours after its last use.
    credentialTime += 24h - 1s;
    QCOMPARE(discover(stillValid), 401);
    const auto beforeIdle = refresh(stillValid);
    QCOMPARE(beforeIdle.status, 200);
    QCOMPARE(discover(beforeIdle), 200);
    credentialTime += 24h;
    QCOMPARE(oauthError(refresh(beforeIdle)), u"400 invalid_grant"_s);

    // The family ends 30 days after approval, however often it is used. Public refreshes are not rate limited.
    auto current = signIn();
    QCOMPARE(current.status, 200);
    for (int day = 0; day < 31; ++day) {
        credentialTime += 23h;
        current = refresh(current);
        QCOMPARE(current.status, 200);
    }
    // The access token never outlives the family, even when no OAuth request follows.
    credentialTime += 7h - 5min;
    current = refresh(current);
    QCOMPARE(current.status, 200);
    QCOMPARE(current.body.value(u"expires_in"_s).toInt(), 300);
    credentialTime += 5min - 1s;
    QCOMPARE(discover(current), 200);
    credentialTime += 1s;
    QCOMPARE(discover(current), 401);
    QCOMPARE(oauthError(refresh(current)), u"400 invalid_grant"_s);

    // MCP off ends every family.
    const auto beforeOff = signIn();
    QCOMPARE(beforeOff.status, 200);
    listener.setMcpEnabled(false);
    QCOMPARE(refresh(beforeOff).status, 404);
    listener.setMcpEnabled(true);
    QCOMPARE(oauthError(refresh(beforeOff)), u"400 invalid_grant"_s);

    // A revoked client's family frees its slot. Faristol keeps 32 families and evicts the one with the
    // oldest last use, so the oldest family survives the 33rd sign-in only when the revoked family goes first.
    const auto oldest = signIn();
    QCOMPARE(oldest.status, 200);
    credentialTime += 1s;
    const auto registeredId = registered.value(u"id"_s).toString();
    const McpOAuthFixture registeredClient{registeredId, u"http://127.0.0.1:53684/cb"_s};
    const auto registeredCode = QUrlQuery(QUrl::fromEncoded(registeredClient.authorize(connection, resource).location)).queryItemValue(u"code"_s);
    QCOMPARE(registeredClient.exchange(connection, registeredCode, resource, registeredClient.verifier, registeredBasic).status, 200);
    credentialTime += 1s;
    for (int i = 0; i < 30; ++i)
        QCOMPARE(signIn().status, 200);
    QVERIFY2(server.clientCredentials().revokeClient(registeredId, createError), qPrintable(createError));
    QCOMPARE(signIn().status, 200);
    QCOMPARE(refresh(oldest).status, 200);
    server.stop();
}

// Registered clients refresh on a non-loopback listener. The registry is checked again on every refresh.
void FaristolApiServerTest::mcpRefreshRegisteredClient()
{
    using namespace std::chrono_literals;
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto notebookId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    QVERIFY(root.mkpath(u"library"_s));
    QVERIFY(writeFixtureFile(root.filePath(u"library/"_s + notebookId + u".md"_s),
                             u"Registered refresh fixture\n\nid: %1\nparent_id: \ntype_: 2"_s.arg(notebookId).toUtf8()));
    SyncFolderSource source;
    LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
    source.open(root.filePath(u"library"_s), false);
    QTRY_VERIFY(library.apiMetadataReady());
    const auto identity = library.activeSource()->mutationIdentity();
    const auto paths = statePaths(root);
    credentialTime = {};
    FaristolClientCredentials credentials(paths.credentials, [] {
        return credentialTime;
    });
    QString error;
    const FaristolClientCredentials::Grant writerGrant{identity, notebookId, true, true};
    const auto writer = credentials.createClient(u"Registered writer"_s, writerGrant, error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto other = credentials.createClient(u"Other client"_s, {identity, notebookId}, error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto writerId = writer.value(u"id"_s).toString();
    auto writerBasic = basicCredentials(writerId, writer.value(u"secret"_s).toByteArray());
    const auto otherId = other.value(u"id"_s).toString();
    const auto otherBasic = basicCredentials(otherId, other.value(u"secret"_s).toByteArray());

    const McpOAuthFixture publicClient{u"faristol-network-fixture"_s};
    FaristolHttpsListener listener({},
                                   FaristolMcpOAuth::Configuration{
                                       {publicClient.clientId, u"Faristol network fixture"_s, QUrl(publicClient.redirectUri)},
                                       [](const FaristolMcpOAuth::ConsentRequest &) {
                                           return QtFuture::makeReadyValueFuture(std::optional(FaristolMcpOAuth::Grant{}));
                                       },
                                       [] {
                                           return credentialTime;
                                       },
                                   });
    listener.isLoopback = [](const QHostAddress &) {
        return false;
    };
    error = listener.start(library, credentials, {}, paths);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    auto connection = listener.connectionSettings();
    const auto origin = listener.listeningUrl();
    const auto resource = origin.toString(QUrl::FullyEncoded) + u"/mcp"_s;

    const McpOAuthFixture client{writerId, u"http://localhost:53682/callback"_s};
    const McpOAuthFixture otherClient{otherId, u"http://127.0.0.1:53684/cb"_s};
    // Two rate-limited requests: authorize and exchange.
    const auto signIn = [&](const McpOAuthFixture &who, const QByteArray &authorization, const QString &scope = {}) {
        const auto approved = who.authorize(connection, resource, scope);
        return who.exchange(connection, QUrlQuery(QUrl::fromEncoded(approved.location)).queryItemValue(u"code"_s), resource, who.verifier, authorization);
    };
    const auto tools = [&](const HttpsResponse &token) {
        const auto list = requestMcp(connection, u"tools/list"_s, bearer(token).value(Header::Authorization).toByteArray());
        return list.status == 200 ? list.body.value(u"result"_s).toObject().value(u"tools"_s).toArray().size() : -list.status;
    };
    const auto scopeOf = [](const HttpsResponse &response) {
        return response.body.value(u"scope"_s).toString();
    };

    // Registered requests share 10 per peer in 60 s, so every block starts a new window.
    credentialTime += 60s;
    HttpsResponse unknown;
    unknown.body.insert(u"refresh_token"_s, QString(64, u'0'));
    QCOMPARE(oauthError(publicClient.refresh(connection, unknown)), u"400 invalid_client"_s);
    const auto token = signIn(client, writerBasic, u"library:read notes:write"_s);
    QCOMPARE(token.status, 200);
    QCOMPARE(scopeOf(token), u"library:read notes:write"_s);
    QCOMPARE(token.body.value(u"refresh_token"_s).toString().size(), 64);
    const auto rotated = client.refresh(connection, token, writerBasic);
    QCOMPARE(rotated.status, 200);
    QCOMPARE(scopeOf(rotated), u"library:read notes:write"_s);
    QVERIFY(rotated.body.value(u"refresh_token"_s) != token.body.value(u"refresh_token"_s));
    QCOMPARE(tools(token), -401);
    const auto notesTools = tools(rotated);
    QVERIFY(notesTools > 7);
    // A refresh never gets more than the approval. A refused scope consumes nothing.
    for (const auto &widened : {u"library:read notes:write notebooks:write"_s, u"library:read notebooks:write"_s}) {
        QCOMPARE(oauthError(client.refresh(connection, rotated, writerBasic, {{u"scope"_s, widened}})), u"400 invalid_scope"_s);
    }
    // Unlike authorize, an explicit scope gets exactly that subset: library:read alone is read-only.
    const auto readOnly = client.refresh(connection, rotated, writerBasic, {{u"scope"_s, u"library:read"_s}});
    QCOMPARE(scopeOf(readOnly), u"library:read"_s);
    QCOMPARE(tools(readOnly), 7);
    // Another client, a wrong secret or another audience is refused without ending the family.
    QCOMPARE(oauthError(client.refresh(connection, readOnly, otherBasic)), u"400 invalid_grant"_s);
    QCOMPARE(oauthError(client.refresh(connection, readOnly, basicCredentials(writerId, QByteArray(64, 'f')))), u"401 invalid_client"_s);
    QCOMPARE(oauthError(client.refresh(connection, readOnly, writerBasic, {{u"resource"_s, origin.toString(QUrl::FullyEncoded) + u"/v1"_s}})),
             u"400 invalid_target"_s);
    // Without scope, the refresh gets the approved scope again: the family keeps it.
    const auto survived = client.refresh(connection, readOnly, writerBasic, {{u"resource"_s, resource}});
    QCOMPARE(survived.status, 200);
    QCOMPARE(scopeOf(survived), u"library:read notes:write"_s);
    QCOMPARE(tools(survived), notesTools);

    // A replayed refresh token ends the family and its live access token.
    credentialTime += 60s;
    QCOMPARE(oauthError(client.refresh(connection, readOnly, writerBasic)), u"400 invalid_grant"_s);
    QCOMPARE(tools(survived), -401);
    QCOMPARE(oauthError(client.refresh(connection, survived, writerBasic)), u"400 invalid_grant"_s);
    // A same-library grant reduction narrows the refreshed token and keeps the family.
    const auto full = signIn(client, writerBasic);
    QCOMPARE(scopeOf(full), u"library:read notes:write notebooks:write"_s);
    QVERIFY2(credentials.setGrant(writerId, FaristolClientCredentials::Grant{identity, notebookId}, error), qPrintable(error));
    QCOMPARE(tools(full), 7);
    const auto narrowed = client.refresh(connection, full, writerBasic);
    QCOMPARE(scopeOf(narrowed), u"library:read"_s);
    QCOMPARE(tools(narrowed), 7);
    QVERIFY2(credentials.setGrant(writerId, writerGrant, error), qPrintable(error));
    const auto widenedAgain = client.refresh(connection, narrowed, writerBasic);
    QCOMPARE(scopeOf(widenedAgain), u"library:read notes:write notebooks:write"_s);
    QCOMPARE(tools(widenedAgain), 17);
    // A refresh can ask for less than the approval.
    const auto fewer = client.refresh(connection, widenedAgain, writerBasic, {{u"scope"_s, u"library:read notes:write"_s}});
    QCOMPARE(scopeOf(fewer), u"library:read notes:write"_s);
    QCOMPARE(tools(fewer), notesTools);

    // A secret rotation ends the family: the old secret no longer authenticates and the new one gets invalid_grant.
    credentialTime += 60s;
    const auto beforeRotation = signIn(client, writerBasic);
    QCOMPARE(beforeRotation.status, 200);
    writerBasic = basicCredentials(writerId, credentials.rotateClient(writerId, error).value(u"secret"_s).toByteArray());
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(oauthError(client.refresh(connection, beforeRotation, basicCredentials(writerId, writer.value(u"secret"_s).toByteArray()))),
             u"401 invalid_client"_s);
    QCOMPARE(oauthError(client.refresh(connection, beforeRotation, writerBasic)), u"400 invalid_grant"_s);
    QCOMPARE(tools(beforeRotation), -401);
    // A removed grant ends the family, so restoring the grant does not bring it back.
    credentialTime += 60s;
    const FaristolClientCredentials::Grant otherGrant{identity, notebookId};
    const auto beforeRemoval = signIn(otherClient, otherBasic);
    QCOMPARE(beforeRemoval.status, 200);
    QVERIFY2(credentials.setGrant(otherId, std::nullopt, error), qPrintable(error));
    QCOMPARE(oauthError(otherClient.refresh(connection, beforeRemoval, otherBasic)), u"400 invalid_grant"_s);
    QVERIFY2(credentials.setGrant(otherId, otherGrant, error), qPrintable(error));
    QCOMPARE(oauthError(otherClient.refresh(connection, beforeRemoval, otherBasic)), u"400 invalid_grant"_s);
    QCOMPARE(tools(beforeRemoval), -401);
    // This holds when the grant comes back before the next refresh too.
    const auto removedAndRestored = signIn(otherClient, otherBasic);
    QCOMPARE(removedAndRestored.status, 200);
    QVERIFY2(credentials.setGrant(otherId, std::nullopt, error), qPrintable(error));
    QVERIFY2(credentials.setGrant(otherId, otherGrant, error), qPrintable(error));
    QCOMPARE(tools(removedAndRestored), -401);
    QCOMPARE(oauthError(otherClient.refresh(connection, removedAndRestored, otherBasic)), u"400 invalid_grant"_s);

    // A move to another library ends the family the same way.
    credentialTime += 60s;
    const auto beforeMove = signIn(otherClient, otherBasic);
    QCOMPARE(beforeMove.status, 200);
    QVERIFY2(credentials.setGrant(otherId, FaristolClientCredentials::Grant{"another library", notebookId}, error), qPrintable(error));
    QCOMPARE(oauthError(otherClient.refresh(connection, beforeMove, otherBasic)), u"400 invalid_grant"_s);
    QVERIFY2(credentials.setGrant(otherId, otherGrant, error), qPrintable(error));
    QCOMPARE(oauthError(otherClient.refresh(connection, beforeMove, otherBasic)), u"400 invalid_grant"_s);
    QCOMPARE(tools(beforeMove), -401);
    const auto movedAndBack = signIn(otherClient, otherBasic);
    QCOMPARE(movedAndBack.status, 200);
    QVERIFY2(credentials.setGrant(otherId, FaristolClientCredentials::Grant{"another library", notebookId}, error), qPrintable(error));
    QVERIFY2(credentials.setGrant(otherId, otherGrant, error), qPrintable(error));
    QCOMPARE(tools(movedAndBack), -401);
    QCOMPARE(oauthError(otherClient.refresh(connection, movedAndBack, otherBasic)), u"400 invalid_grant"_s);

    // A revoked client no longer authenticates.
    credentialTime += 60s;
    const auto beforeRevocation = signIn(otherClient, otherBasic);
    QCOMPARE(beforeRevocation.status, 200);
    QVERIFY2(credentials.revokeClient(otherId, error), qPrintable(error));
    QCOMPARE(oauthError(otherClient.refresh(connection, beforeRevocation, otherBasic)), u"401 invalid_client"_s);

    // Refreshes share the per-peer budget with authorize and code exchange. A limited request consumes nothing.
    credentialTime += 60s;
    auto current = signIn(client, writerBasic);
    QCOMPARE(current.status, 200);
    for (int i = 0; i < 8; ++i) {
        current = client.refresh(connection, current, writerBasic);
        QCOMPARE(current.status, 200);
    }
    const auto limited = client.refresh(connection, current, writerBasic);
    QCOMPARE(limited.status, 429);
    QVERIFY(!limited.retryAfter.isEmpty());
    QCOMPARE(client.authorize(connection, resource).status, 429);
    credentialTime += 60s;
    current = client.refresh(connection, current, writerBasic);
    QCOMPARE(current.status, 200);

    // The access token never outlives the family's 30 days, even when no OAuth request follows.
    // Each refresh is in a new rate limit window and within the idle timeout.
    auto lasting = signIn(client, writerBasic);
    QCOMPARE(lasting.status, 200);
    for (int day = 0; day < 31; ++day) {
        credentialTime += 23h;
        lasting = client.refresh(connection, lasting, writerBasic);
        QCOMPARE(lasting.status, 200);
    }
    credentialTime += 7h - 5min;
    lasting = client.refresh(connection, lasting, writerBasic);
    QCOMPARE(lasting.status, 200);
    QCOMPARE(lasting.body.value(u"expires_in"_s).toInt(), 300);
    credentialTime += 5min - 1s;
    QCOMPARE(tools(lasting), 17);
    credentialTime += 1s;
    QCOMPARE(tools(lasting), -401);
    QCOMPARE(oauthError(client.refresh(connection, lasting, writerBasic)), u"400 invalid_grant"_s);

    // MCP off ends every family.
    credentialTime += 60s;
    const auto beforeOff = signIn(client, writerBasic);
    QCOMPARE(beforeOff.status, 200);
    listener.setMcpEnabled(false);
    QCOMPARE(client.refresh(connection, beforeOff, writerBasic).status, 404);
    listener.setMcpEnabled(true);
    QCOMPARE(oauthError(client.refresh(connection, beforeOff, writerBasic)), u"400 invalid_grant"_s);
    QCOMPARE(tools(beforeOff), -401);

    // A server stop ends every family, even when the listener comes back at the same origin.
    credentialTime += 60s;
    const auto beforeStop = signIn(client, writerBasic);
    QCOMPARE(beforeStop.status, 200);
    QCOMPARE(tools(beforeStop), 17);
    listener.stop();
    error = listener.start(library, credentials, {QHostAddress::LocalHost, quint16(origin.port())}, paths);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(listener.listeningUrl(), origin);
    connection = listener.connectionSettings();
    QCOMPARE(oauthError(client.refresh(connection, beforeStop, writerBasic)), u"400 invalid_grant"_s);
    QCOMPARE(tools(beforeStop), -401);
    listener.stop();
}

// The canonical /mcp URL keeps the IPv6 brackets in the token audience and the metadata.
void FaristolApiServerTest::ipv6LoopbackMcpResource()
{
    {
        QTcpServer probe;
        if (!probe.listen(QHostAddress::LocalHostIPv6))
            QSKIP("IPv6 loopback is unavailable.");
    }
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto notebookId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    QVERIFY(root.mkpath(u"library"_s));
    QVERIFY(
        writeFixtureFile(root.filePath(u"library/"_s + notebookId + u".md"_s), u"IPv6 fixture\n\nid: %1\nparent_id: \ntype_: 2"_s.arg(notebookId).toUtf8()));
    SyncFolderSource source;
    LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
    source.open(root.filePath(u"library"_s), false);
    QTRY_VERIFY(library.apiMetadataReady());
    const McpOAuthFixture oauth{u"faristol-ipv6-fixture"_s};
    FaristolHttpsListener listener({},
                                   FaristolMcpOAuth::Configuration{
                                       {oauth.clientId, u"Faristol IPv6 fixture"_s, QUrl(oauth.redirectUri)},
                                       [](const FaristolMcpOAuth::ConsentRequest &) {
                                           return QtFuture::makeReadyValueFuture(std::optional<FaristolMcpOAuth::Grant>());
                                       },
                                   });
    FaristolServer server(library, listener, {QHostAddress::LocalHostIPv6}, statePaths(root));
    const auto error = server.start();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(listener.mcpOAuth);
    const auto connection = listener.connectionSettings();
    const auto port = listener.listeningUrl().port();
    QVERIFY(port > 0);
    const auto resource = u"https://[::1]:%1/mcp"_s.arg(port);
    QCOMPARE(listener.mcpUrl(), QUrl(resource));
    const auto prm = requestHttps(connection, u"/.well-known/oauth-protected-resource/mcp"_s, {});
    QCOMPARE(prm.status, 200);
    QCOMPARE(prm.body.value(u"resource"_s).toString(), resource);

    QString createError;
    const auto client = server.createScopedClient(u"IPv6 client"_s, notebookId, createError);
    QVERIFY2(createError.isEmpty(), qPrintable(createError));
    const auto bound = requestToken(connection, client.value(u"id"_s).toString(), client.value(u"secret"_s).toByteArray(), QUrl(resource));
    QCOMPARE(bound.status, 200);
    QCOMPARE(requestMcp(connection, u"server/discover"_s, bearer(bound).value(Header::Authorization).toByteArray()).status, 200);
}

void FaristolApiServerTest::guardedMcpReadTools_data()
{
    QTest::addColumn<bool>("remote");
    QTest::newRow("sync folder") << false;
    QTest::newRow("Web Clipper") << true;
}

void FaristolApiServerTest::guardedMcpReadTools()
{
    QFETCH(bool, remote);
    const auto &grantRoot = FaristolTest::ClipperFixture::folderId;
    const auto itemKey = u"id"_s;
    const auto parentKey = u"parent_id"_s;
    const auto titleKey = u"title"_s;
    const auto bodyKey = u"body"_s;
    const auto outside = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
    const auto child = u"cccccccccccccccccccccccccccccccc"_s;
    const auto firstNote = u"11111111111111111111111111111111"_s;
    const auto secondNote = u"22222222222222222222222222222222"_s;
    const auto hiddenNote = u"33333333333333333333333333333333"_s;
    const auto restrictedNote = u"44444444444444444444444444444444"_s;
    const auto needle = u"orchard+fixture"_s;
    const auto matchBody = u"This orchard+fixture report has visible context."_s;
    const auto hiddenBody = u"Outside orchard+fixture confidential fixture sentence."_s;

    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    QVERIFY(root.mkpath(u"library"_s));
    const QDir files(root.filePath(u"library"_s));
    Api api;
    SyncFolderSource sync;
    FaristolTest::ClipperFixture clipper;
    LibrarySource &source = remote ? static_cast<LibrarySource &>(api) : static_cast<LibrarySource &>(sync);
    LibraryOperations library(source, root.filePath(u"search"_s), u"mcp-tools-fixture"_s, remote ? &api : nullptr);
    // The write core accepts only 32-character hex client IDs, so the write clients use them.
    struct FixtureClient {
        QByteArray authorization;
        QString id;
        bool notesWrite;
        bool notebooksWrite;
    };
    const QList<FixtureClient> fixtureClients{{"Bearer mcp-fixture-1", u"1"_s, false, false},
                                              {"Bearer mcp-fixture-2", u"2"_s, false, false},
                                              {"Bearer mcp-fixture-notes", QString(32, u'd'), true, false},
                                              {"Bearer mcp-fixture-notebooks", QString(32, u'e'), false, true},
                                              {"Bearer mcp-fixture-writer", QString(32, u'f'), true, true}};
    QList<FaristolApiMutation> mutations;
    FaristolHttpsListener listener(
        [&mutations](const FaristolApiMutation &mutation) {
            mutations.append(mutation);
        },
        [&](const QHttpHeaders &headers) -> std::optional<FaristolClientCredentials::Client> {
            const auto token = headers.value(QHttpHeaders::WellKnownHeader::Authorization);
            for (const auto &client : fixtureClients) {
                if (client.authorization == token)
                    return FaristolClientCredentials::Client{
                        client.id,
                        FaristolClientCredentials::Grant{source.mutationIdentity(), grantRoot, client.notesWrite, client.notebooksWrite}};
            }
            return std::nullopt;
        });
    FaristolServer server(library, listener, {}, statePaths(root));
    if (remote)
        QVERIFY(clipper.start(server.clientCredentials()));
    else
        QVERIFY(writeFixtureFile(files.filePath(u"info.json"_s), R"({"version":3})"));
    for (const auto &[id, parent, title] : {std::tuple{outside, QString(), u"Outside fixture notebook"_s},
                                            std::tuple{grantRoot, outside, u"Granted notebook"_s},
                                            std::tuple{child, grantRoot, u"Child notebook"_s}}) {
        if (remote)
            clipper.seedItem(u"folders"_s, id, {{parentKey, parent}, {titleKey, title}});
        else
            QVERIFY(writeFixtureFile(files.filePath(id + u".md"_s), u"%1\n\nid: %2\nparent_id: %3\ntype_: 2"_s.arg(title, id, parent).toUtf8()));
    }
    for (const auto &[id, parent, title, body] : {std::tuple{firstNote, grantRoot, u"First report"_s, matchBody},
                                                  std::tuple{secondNote, child, u"Second report"_s, matchBody},
                                                  std::tuple{hiddenNote, outside, u"Hidden report"_s, hiddenBody},
                                                  std::tuple{restrictedNote, grantRoot, u"Restricted report"_s, hiddenBody}}) {
        if (remote) {
            clipper.seedItem(u"notes"_s, id, {{parentKey, parent}, {titleKey, title}, {bodyKey, body}});
            if (id == restrictedNote)
                clipper.notes[id].insert(u"encryption_applied"_s, 1);
        } else
            QVERIFY(writeFixtureFile(
                files.filePath(id + u".md"_s),
                u"%1\n\n%2\n\nid: %3\nparent_id: %4\nupdated_time: 2023-11-14T22:13:20.000Z\nmarkup_language: 1\nencryption_applied: %5\ntype_: 1"_s
                    .arg(title, body, id, parent, id == restrictedNote ? u"1"_s : u"0"_s)
                    .toUtf8()));
    }
    if (remote)
        api.connectLibrary(u"loopback-https-fixture"_s, clipper.port());
    else
        sync.open(files.path(), true);
    QTRY_VERIFY(library.apiMetadataReady());
    const auto startup = server.start();
    QVERIFY2(startup.isEmpty(), qPrintable(startup));
    const auto connection = listener.connectionSettings();
    const QByteArray firstClient("Bearer mcp-fixture-1");
    const QByteArray secondClient("Bearer mcp-fixture-2");
    const auto rpc = [&](const QString &method, const QJsonObject &params = {}, const QByteArray &authorization = {}) {
        return requestMcp(connection, method, authorization.isEmpty() ? firstClient : authorization, params);
    };
    const auto call = [&](const QString &name, const QJsonObject &args = {}, const QByteArray &authorization = {}) {
        return rpc(u"tools/call"_s, {{u"name"_s, name}, {u"arguments"_s, args}}, authorization);
    };
    const auto structuredResult = [](const HttpsResponse &response) {
        return response.body.value(u"result"_s).toObject().value(u"structuredContent"_s).toObject();
    };
    const auto toolError = [](const HttpsResponse &response) {
        return response.status == 200 && response.body.value(u"result"_s).toObject().value(u"isError"_s).toBool()
            && !response.body.value(u"result"_s).toObject().contains(u"structuredContent"_s);
    };
    const auto showIds = [&itemKey](const QJsonObject &page, bool hits = false) {
        QSet<QString> ids;
        for (const auto value : page.value(u"items"_s).toArray()) {
            const auto row = hits ? value.toObject().value(u"item"_s).toObject() : value.toObject();
            ids.insert(row.value(itemKey).toString());
        }
        return ids;
    };
    const auto noLeak = [&](const HttpsResponse &response) {
        return !response.payload.contains(outside.toLatin1()) && !response.payload.contains(hiddenNote.toLatin1()) && !response.payload.contains("confidential")
            && !response.payload.contains("Outside fixture notebook") && !response.payload.contains("Hidden report");
    };

    const auto discovery = rpc(u"server/discover"_s);
    QCOMPARE(discovery.status, 200);
    QVERIFY(discovery.body.value(u"result"_s).toObject().value(u"capabilities"_s).toObject().contains(u"tools"_s));

    const QSet<QString> readTools{u"list_notebooks"_s,
                                  u"list_notebook_contents"_s,
                                  u"read_note"_s,
                                  u"read_notebook"_s,
                                  u"search_library"_s,
                                  u"list_attachments"_s,
                                  u"read_attachment"_s};
    const QSet<QString> noteTools{u"create_note"_s, u"update_note"_s, u"move_note"_s, u"trash_note"_s, u"create_attachment_upload"_s, u"unlink_attachment"_s};
    const QSet<QString> notebookTools{u"create_notebook"_s, u"rename_notebook"_s, u"move_notebook"_s, u"trash_notebook"_s};
    for (const auto &[authorization, expected, size] : {std::tuple{firstClient, readTools, 7},
                                                        std::tuple{QByteArray("Bearer mcp-fixture-notes"), readTools + noteTools, 13},
                                                        std::tuple{QByteArray("Bearer mcp-fixture-notebooks"), readTools + notebookTools, 11},
                                                        std::tuple{QByteArray("Bearer mcp-fixture-writer"), readTools + noteTools + notebookTools, 17}}) {
        const auto list = rpc(u"tools/list"_s, {}, authorization);
        QCOMPARE(list.status, 200);
        QSet<QString> toolNames;
        const auto catalog = list.body.value(u"result"_s).toObject().value(u"tools"_s).toArray();
        QCOMPARE(catalog.size(), size);
        for (const auto &value : catalog) {
            const auto tool = value.toObject();
            toolNames.insert(tool.value(u"name"_s).toString());
            QCOMPARE(tool.value(u"annotations"_s).toObject().value(u"readOnlyHint"_s).toBool(), readTools.contains(tool.value(u"name"_s).toString()));
        }
        QCOMPARE(toolNames, expected);
    }

    const auto roots = call(u"list_notebooks"_s);
    QCOMPARE(roots.status, 200);
    QCOMPARE(showIds(structuredResult(roots)), QSet<QString>{grantRoot});
    QVERIFY(noLeak(roots));
    const auto scopedPath = structuredResult(roots).value(u"items"_s).toArray().first().toObject().value(u"path"_s).toObject();
    QVERIFY(!scopedPath.value(u"complete"_s).toBool(true));
    QCOMPARE(scopedPath.value(u"entries"_s).toArray().size(), 1);
    const auto contentsTool = u"list_notebook_contents"_s;
    auto contentArgs = QJsonObject{{u"notebookId"_s, grantRoot}, {u"limit"_s, 1}};
    const auto first = call(contentsTool, contentArgs);
    const auto firstPage = structuredResult(first);
    QCOMPARE(firstPage.value(u"items"_s).toArray().size(), 1);
    const auto cursor = firstPage.value(u"nextCursor"_s).toString();
    QVERIFY(!cursor.isEmpty());
    QVERIFY(noLeak(first));
    QVERIFY(!QByteArray::fromBase64(cursor.toLatin1(), QByteArray::Base64UrlEncoding).contains(outside.toLatin1()));
    contentArgs.insert(u"cursor"_s, cursor);
    const auto second = call(contentsTool, contentArgs);
    const auto secondPage = structuredResult(second);
    QCOMPARE(secondPage.value(u"items"_s).toArray().size(), 1);
    QVERIFY(noLeak(second));
    QCOMPARE(showIds(firstPage) + showIds(secondPage), (QSet<QString>{firstNote, restrictedNote}));
    contentArgs.insert(u"cursor"_s, secondPage.value(u"nextCursor"_s));
    const auto third = call(contentsTool, contentArgs);
    QCOMPARE(showIds(structuredResult(third)), QSet<QString>{child});
    QVERIFY(structuredResult(third).value(u"nextCursor"_s).isNull());
    QVERIFY(noLeak(third));
    QVERIFY(toolError(call(contentsTool, contentArgs, secondClient)));
    const auto outsideContents = call(contentsTool, {{u"notebookId"_s, outside}});
    QVERIFY(toolError(outsideContents));
    QVERIFY(noLeak(outsideContents));

    const auto readTool = u"read_note"_s;
    const auto read = call(readTool, {{u"noteId"_s, firstNote}});
    QCOMPARE(structuredResult(read).value(itemKey).toString(), firstNote);
    QCOMPARE(structuredResult(read).value(bodyKey).toString(), matchBody);
    const QRegularExpression revisionPattern(uR"(\A"[A-Za-z0-9_-]+"\z)"_s);
    QVERIFY(revisionPattern.match(structuredResult(read).value(u"revision"_s).toString()).hasMatch());
    const auto notebookRead = structuredResult(call(u"read_notebook"_s, {{u"notebookId"_s, grantRoot}}));
    QCOMPARE(notebookRead.value(itemKey).toString(), grantRoot);
    QVERIFY(revisionPattern.match(notebookRead.value(u"revision"_s).toString()).hasMatch());
    QVERIFY(toolError(call(u"read_notebook"_s, {{u"notebookId"_s, outside}})));
    QVERIFY(toolError(call(u"create_note"_s, {{u"title"_s, u"Refused"_s}, {u"notebookId"_s, grantRoot}, {u"body"_s, QString()}})));
    QVERIFY(noLeak(read));
    const auto hidden = call(readTool, {{u"noteId"_s, hiddenNote}});
    const auto missing = call(readTool, {{u"noteId"_s, u"55555555555555555555555555555555"_s}});
    QVERIFY(toolError(hidden));
    QVERIFY(noLeak(hidden));
    QVERIFY(toolError(missing));
    QCOMPARE(hidden.body, missing.body);
    const auto restricted = call(readTool, {{u"noteId"_s, restrictedNote}});
    QVERIFY(toolError(restricted));
    QVERIFY(noLeak(restricted));

    auto searchArgs = QJsonObject{{u"query"_s, needle}, {u"field"_s, u"noteBody"_s}, {u"limit"_s, 1}};
    const auto hits = call(u"search_library"_s, searchArgs);
    const auto hit = structuredResult(hits);
    const auto hitCursor = hit.value(u"nextCursor"_s).toString();
    QVERIFY(!hitCursor.isEmpty());
    QCOMPARE(hit.value(u"items"_s).toArray().size(), 1);
    QVERIFY(hits.payload.contains(needle.toUtf8()));
    QVERIFY(noLeak(hits));
    searchArgs.insert(u"cursor"_s, hitCursor);
    const auto moreHits = call(u"search_library"_s, searchArgs);
    QCOMPARE(showIds(hit, true) + showIds(structuredResult(moreHits), true), (QSet<QString>{firstNote, secondNote}));
    QVERIFY(structuredResult(moreHits).value(u"nextCursor"_s).isNull());
    QVERIFY(noLeak(moreHits));
    searchArgs.insert(u"query"_s, u"different fixture phrase"_s);
    QVERIFY(toolError(call(u"search_library"_s, searchArgs)));
    QVERIFY(toolError(call(u"list_notebooks"_s, {{u"limit"_s, 101}})));

    // MCP writes run the REST write core inside the granted subtree.
    const QByteArray writer("Bearer mcp-fixture-writer");
    const auto revisionKey = u"revision"_s;
    const auto noteKey = u"noteId"_s;
    const auto notebookKey = u"notebookId"_s;
    const auto errorText = [&toolError](const HttpsResponse &response) {
        const auto content = response.body.value(u"result"_s).toObject().value(u"content"_s).toArray();
        return toolError(response) ? content.at(0).toObject().value(u"text"_s).toString() : QString();
    };
    const auto write = [&](const QString &name, const QJsonObject &args, const QByteArray &authorization = {}) {
        // The write budget admits 8 calls per second. Retry a refused call, as a client would.
        auto response = call(name, args, authorization.isEmpty() ? writer : authorization);
        for (int attempt = 0; attempt < 30 && errorText(response) == u"The library is busy. Retry shortly."_s; ++attempt) {
            QTest::qWait(100);
            response = call(name, args, authorization.isEmpty() ? writer : authorization);
        }
        return response;
    };
    const auto stored = [&](bool notebook, const QString &id) {
        if (remote)
            return (notebook ? clipper.folders : clipper.notes).value(id).toVariantMap();
        // A sync file holds the title, the body and then one property per line.
        QVariantMap fields;
        auto lines = QString::fromUtf8(readFile(files.filePath(id + u".md"_s))).trimmed().split(u'\n');
        static const QRegularExpression property(uR"(\A([a-z_]+): ?(.*)\z)"_s);
        while (lines.size() > 1) {
            const auto match = property.match(lines.constLast());
            if (!match.hasMatch())
                break;
            fields.insert(match.captured(1), match.captured(2));
            lines.removeLast();
        }
        fields.insert(titleKey, lines.takeFirst());
        fields.insert(bodyKey, lines.join(u'\n').trimmed());
        return fields;
    };
    const auto trashed = [&](bool notebook, const QString &id) {
        const auto deleted = stored(notebook, id).value(u"deleted_time"_s).toString();
        return !deleted.isEmpty() && deleted != u"0"_s;
    };
    const auto insufficient = u"insufficient_scope: The token does not grant this tool."_s;
    QCOMPARE(errorText(call(u"create_note"_s, {{titleKey, u"Refused"_s}, {notebookKey, grantRoot}, {bodyKey, QString()}}, "Bearer mcp-fixture-notebooks")),
             insufficient);
    QCOMPARE(errorText(call(u"create_notebook"_s, {{titleKey, u"Refused"_s}, {u"parentId"_s, grantRoot}}, "Bearer mcp-fixture-notes")), insufficient);
    const auto outsideCreate = write(u"create_note"_s, {{titleKey, u"Outside note"_s}, {notebookKey, outside}, {bodyKey, QString()}});
    QVERIFY(toolError(outsideCreate));
    QVERIFY(noLeak(outsideCreate));

    const auto createdNote = write(u"create_note"_s, {{titleKey, u"MCP note"_s}, {notebookKey, grantRoot}, {bodyKey, u"MCP body"_s}});
    const auto newNote = structuredResult(createdNote);
    const auto newNoteId = newNote.value(itemKey).toString();
    QVERIFY2(LibrarySource::validResourceId(newNoteId), createdNote.payload.constData());
    QCOMPARE(newNote.value(titleKey).toString(), u"MCP note"_s);
    QCOMPARE(newNote.value(notebookKey).toString(), grantRoot);
    QCOMPARE(newNote.value(bodyKey).toString(), u"MCP body"_s);
    QVERIFY(revisionPattern.match(newNote.value(revisionKey).toString()).hasMatch());
    QCOMPARE(stored(false, newNoteId).value(parentKey).toString(), grantRoot);
    QCOMPARE(stored(false, newNoteId).value(bodyKey).toString(), u"MCP body"_s);
    QCOMPARE(structuredResult(call(readTool, {{noteKey, newNoteId}}, writer)).value(revisionKey), newNote.value(revisionKey));
    const auto stale = write(u"update_note"_s, {{noteKey, newNoteId}, {revisionKey, u"\"stale\""_s}, {titleKey, u"Stale title"_s}});
    QCOMPARE(errorText(stale), u"stale_revision: Read the note again before making changes."_s);
    QCOMPARE(stored(false, newNoteId).value(titleKey).toString(), u"MCP note"_s);

    const auto updatedNote = structuredResult(
        write(u"update_note"_s, {{noteKey, newNoteId}, {revisionKey, newNote.value(revisionKey)}, {titleKey, u"Edited note"_s}, {bodyKey, u"Edited body"_s}}));
    QCOMPARE(updatedNote.value(titleKey).toString(), u"Edited note"_s);
    QCOMPARE(updatedNote.value(bodyKey).toString(), u"Edited body"_s);
    QVERIFY(revisionPattern.match(updatedNote.value(revisionKey).toString()).hasMatch());
    QVERIFY(updatedNote.value(revisionKey) != newNote.value(revisionKey));
    QCOMPARE(stored(false, newNoteId).value(titleKey).toString(), u"Edited note"_s);
    QCOMPARE(stored(false, newNoteId).value(bodyKey).toString(), u"Edited body"_s);
    const auto movedNote = structuredResult(write(u"move_note"_s, {{noteKey, newNoteId}, {revisionKey, updatedNote.value(revisionKey)}, {notebookKey, child}}));
    QCOMPARE(movedNote.value(notebookKey).toString(), child);
    QCOMPARE(stored(false, newNoteId).value(parentKey).toString(), child);
    const auto trashedNote = structuredResult(write(u"trash_note"_s, {{noteKey, newNoteId}, {revisionKey, movedNote.value(revisionKey)}}));
    QCOMPARE(trashedNote.value(u"kind"_s).toString(), u"note"_s);
    QCOMPARE(trashedNote.value(itemKey).toString(), newNoteId);
    QCOMPARE(trashedNote.value(u"state"_s).toString(), u"trashed"_s);
    QCOMPARE(trashedNote.value(u"parentId"_s).toString(), child);
    QCOMPARE(trashedNote.value(u"changedCount"_s).toInt(), 1);
    QVERIFY(revisionPattern.match(trashedNote.value(revisionKey).toString()).hasMatch());
    QVERIFY(trashed(false, newNoteId));
    QVERIFY(toolError(call(readTool, {{noteKey, newNoteId}}, writer)));

    const auto newNotebook = structuredResult(write(u"create_notebook"_s, {{titleKey, u"MCP notebook"_s}, {u"parentId"_s, grantRoot}}));
    const auto newNotebookId = newNotebook.value(itemKey).toString();
    QVERIFY(LibrarySource::validResourceId(newNotebookId));
    QCOMPARE(newNotebook.value(titleKey).toString(), u"MCP notebook"_s);
    QCOMPARE(newNotebook.value(u"parentId"_s).toString(), grantRoot);
    QVERIFY(revisionPattern.match(newNotebook.value(revisionKey).toString()).hasMatch());
    QCOMPARE(stored(true, newNotebookId).value(titleKey).toString(), u"MCP notebook"_s);
    QCOMPARE(stored(true, newNotebookId).value(parentKey).toString(), grantRoot);
    QCOMPARE(structuredResult(call(u"read_notebook"_s, {{notebookKey, newNotebookId}}, writer)).value(revisionKey), newNotebook.value(revisionKey));
    const auto renamedNotebook = structuredResult(
        write(u"rename_notebook"_s, {{notebookKey, newNotebookId}, {revisionKey, newNotebook.value(revisionKey)}, {titleKey, u"Renamed notebook"_s}}));
    QCOMPARE(renamedNotebook.value(titleKey).toString(), u"Renamed notebook"_s);
    QCOMPARE(stored(true, newNotebookId).value(titleKey).toString(), u"Renamed notebook"_s);
    const auto movedNotebook =
        structuredResult(write(u"move_notebook"_s, {{notebookKey, newNotebookId}, {revisionKey, renamedNotebook.value(revisionKey)}, {u"parentId"_s, child}}));
    QCOMPARE(movedNotebook.value(u"parentId"_s).toString(), child);
    QCOMPARE(stored(true, newNotebookId).value(parentKey).toString(), child);
    const auto notebookTrash = write(u"trash_notebook"_s, {{notebookKey, newNotebookId}, {revisionKey, movedNotebook.value(revisionKey)}});
    if (remote) {
        // REST refuses notebook trash on Web Clipper libraries too.
        QCOMPARE(errorText(notebookTrash), u"permission_denied: The client cannot write to this item."_s);
        QVERIFY(!trashed(true, newNotebookId));
    } else {
        const auto change = structuredResult(notebookTrash);
        QCOMPARE(change.value(u"kind"_s).toString(), u"notebook"_s);
        QCOMPARE(change.value(itemKey).toString(), newNotebookId);
        QCOMPARE(change.value(u"state"_s).toString(), u"trashed"_s);
        QCOMPARE(change.value(u"parentId"_s).toString(), child);
        QCOMPARE(change.value(u"changedCount"_s).toInt(), 1);
        QVERIFY(revisionPattern.match(change.value(revisionKey).toString()).hasMatch());
        QVERIFY(trashed(true, newNotebookId));
    }

    // Every write above reached the mutation sink under the MCP client's ID.
    using Mutation = FaristolApiMutation;
    const auto recorded = [&mutations](Mutation::Operation operation, const QString &id, Mutation::Outcome outcome) {
        return std::any_of(mutations.cbegin(), mutations.cend(), [&](const Mutation &mutation) {
            return mutation.operation == operation && mutation.itemId == id && mutation.outcome == outcome;
        });
    };
    QVERIFY(!mutations.isEmpty());
    QVERIFY(std::all_of(mutations.cbegin(), mutations.cend(), [](const Mutation &mutation) {
        return mutation.clientId == QString(32, u'f');
    }));
    QVERIFY(recorded(Mutation::Operation::CreateNote, newNoteId, Mutation::Outcome::Succeeded));
    QVERIFY(recorded(Mutation::Operation::UpdateNote, newNoteId, Mutation::Outcome::Conflict));
    QVERIFY(recorded(Mutation::Operation::TrashNote, newNoteId, Mutation::Outcome::Succeeded));
    QVERIFY(recorded(Mutation::Operation::CreateNotebook, newNotebookId, Mutation::Outcome::Succeeded));
    QVERIFY(recorded(Mutation::Operation::TrashNotebook, newNotebookId, remote ? Mutation::Outcome::Denied : Mutation::Outcome::Succeeded));
}

void FaristolApiServerTest::mcpAttachmentTools_data()
{
    QTest::addColumn<bool>("remote");
    QTest::newRow("sync folder") << false;
    QTest::newRow("Web Clipper") << true;
}

// The MCP attachment tools use the REST attachment cores. An unlink removes the links of one note only and
// keeps the resource. read_attachment and create_attachment_upload issue transfer tickets that bind the caller.
void FaristolApiServerTest::mcpAttachmentTools()
{
    QFETCH(bool, remote);
    const auto &grantRoot = FaristolTest::ClipperFixture::folderId;
    const auto itemKey = u"id"_s;
    const auto parentKey = u"parent_id"_s;
    const auto titleKey = u"title"_s;
    const auto bodyKey = u"body"_s;
    const auto noteKey = u"noteId"_s;
    const auto resourceKey = u"resourceId"_s;
    const auto revisionKey = u"revision"_s;
    const auto outside = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
    const auto firstNote = u"11111111111111111111111111111111"_s;
    const auto peerNote = u"22222222222222222222222222222222"_s;
    const auto hiddenNote = u"33333333333333333333333333333333"_s;
    const auto galleryNote = u"44444444444444444444444444444444"_s;
    const auto report = u"0123456789abcdef0123456789abcdef"_s;
    const auto photo = u"fedcba9876543210fedcba9876543210"_s;
    const auto largestImage = u"5555555555555555555555555555555a"_s;
    const auto oversizedImage = u"5555555555555555555555555555555b"_s;
    const QByteArray reportBytes("Faristol\nreport\0bytes\r\n", 23);
    const QByteArray pngSignature = QByteArray::fromHex("89504e470d0a1a0a");
    const QByteArray photoBytes = pngSignature + "fixture";
    // read_attachment returns an image of 1 MiB or less inline.
    constexpr qsizetype inlineLimit = 1024 * 1024;
    const QByteArray largestBytes = pngSignature + QByteArray(inlineLimit - pngSignature.size(), 'L');
    const QByteArray oversizedBytes = largestBytes + 'O';
    const auto link = [](const QString &title, const QString &id) {
        return u"[%1](:/%2)"_s.arg(title, id);
    };
    const QString photoLink = u"!"_s + link(u"photo.png"_s, photo);
    const QString firstBody = u"Field notes\n\n"_s + link(u"report.txt"_s, report) + u"\n\n"_s + photoLink;
    const auto sharedBody = link(u"report.txt"_s, report);
    const QString galleryBody = u"!"_s + link(u"largest.png"_s, largestImage) + u"\n\n!"_s + link(u"oversized.png"_s, oversizedImage);

    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    QVERIFY(root.mkpath(u"library/.resource"_s));
    const QDir files(root.filePath(u"library"_s));
    Api api;
    SyncFolderSource sync;
    FaristolTest::ClipperFixture clipper;
    LibrarySource &source = remote ? static_cast<LibrarySource &>(api) : static_cast<LibrarySource &>(sync);
    LibraryOperations library(source, root.filePath(u"search"_s), u"mcp-attachments-fixture"_s, remote ? &api : nullptr);
    const QByteArray reader("Bearer mcp-reader");
    const QByteArray writer("Bearer mcp-writer");
    // The write core accepts only 32-character hex client IDs.
    const QString readerId(32, u'e');
    const QString writerId(32, u'f');
    QList<FaristolApiMutation> mutations;
    FaristolHttpsListener listener(
        [&mutations](const FaristolApiMutation &mutation) {
            mutations.append(mutation);
        },
        [&](const QHttpHeaders &headers) -> std::optional<FaristolClientCredentials::Client> {
            const auto token = headers.value(QHttpHeaders::WellKnownHeader::Authorization);
            if (token != reader && token != writer)
                return std::nullopt;
            const bool writes = token == writer;
            return FaristolClientCredentials::Client{writes ? writerId : readerId,
                                                     FaristolClientCredentials::Grant{source.mutationIdentity(), grantRoot, writes, false}};
        });
    FaristolServer server(library, listener, {}, statePaths(root));
    if (remote)
        QVERIFY(clipper.start(server.clientCredentials()));
    else
        QVERIFY(writeFixtureFile(files.filePath(u"info.json"_s), R"({"version":3})"));
    for (const auto &[id, title] : {std::pair{grantRoot, u"Granted notebook"_s}, std::pair{outside, u"Outside notebook"_s}}) {
        if (remote)
            clipper.seedItem(u"folders"_s, id, {{parentKey, QString()}, {titleKey, title}});
        else
            QVERIFY(writeFixtureFile(files.filePath(id + u".md"_s), u"%1\n\nid: %2\nparent_id: \ntype_: 2"_s.arg(title, id).toUtf8()));
    }
    for (const auto &[id, parent, title, body] : {std::tuple{firstNote, grantRoot, u"Field report"_s, firstBody},
                                                  std::tuple{peerNote, grantRoot, u"Peer report"_s, sharedBody},
                                                  std::tuple{hiddenNote, outside, u"Hidden report"_s, sharedBody},
                                                  std::tuple{galleryNote, grantRoot, u"Gallery"_s, galleryBody}}) {
        if (remote)
            clipper.seedItem(u"notes"_s, id, {{parentKey, parent}, {titleKey, title}, {bodyKey, body}});
        else
            QVERIFY(writeFixtureFile(
                files.filePath(id + u".md"_s),
                u"%1\n\n%2\n\nid: %3\nparent_id: %4\nupdated_time: 2023-11-14T22:13:20.000Z\nmarkup_language: 1\nencryption_applied: 0\ntype_: 1"_s
                    .arg(title, body, id, parent)
                    .toUtf8()));
    }
    for (const auto &[id, title, mime, bytes] : {std::tuple{report, u"report.txt"_s, u"text/plain"_s, reportBytes},
                                                 std::tuple{photo, u"photo.png"_s, u"image/png"_s, photoBytes},
                                                 std::tuple{largestImage, u"largest.png"_s, u"image/png"_s, largestBytes},
                                                 std::tuple{oversizedImage, u"oversized.png"_s, u"image/png"_s, oversizedBytes}}) {
        if (remote) {
            clipper.seedItem(u"resources"_s, id, {{titleKey, title}, {u"mime"_s, mime}, {u"size"_s, qint64(bytes.size())}});
            clipper.blobs.insert(id, bytes);
        } else {
            QVERIFY(writeFixtureFile(files.filePath(id + u".md"_s),
                                     u"%1\n\nid: %2\nmime: %3\nfile_extension: %4\ntype_: 4"_s.arg(title, id, mime, QFileInfo(title).suffix()).toUtf8()));
            QVERIFY(writeFixtureFile(files.filePath(u".resource/"_s + id), bytes));
        }
    }
    if (remote)
        api.connectLibrary(u"loopback-https-fixture"_s, clipper.port());
    else
        sync.open(files.path(), true);
    QTRY_VERIFY(library.apiMetadataReady());
    const auto startup = server.start();
    QVERIFY2(startup.isEmpty(), qPrintable(startup));
    const auto connection = listener.connectionSettings();

    const auto structured = [](const HttpsResponse &response) {
        return response.body.value(u"result"_s).toObject().value(u"structuredContent"_s).toObject();
    };
    // The text of a tool error, or an empty string for any other response.
    const auto errorText = [](const HttpsResponse &response) {
        const auto result = response.body.value(u"result"_s).toObject();
        if (response.status != 200 || !result.value(u"isError"_s).toBool() || result.contains(u"structuredContent"_s))
            return QString();
        return result.value(u"content"_s).toArray().at(0).toObject().value(u"text"_s).toString();
    };
    const auto call = [&](const QString &name, const QJsonObject &args, const QByteArray &authorization) {
        const QJsonObject params{{u"name"_s, name}, {u"arguments"_s, args}};
        // The MCP budgets admit a few calls each second. Retry a refused call, as a client would.
        auto response = requestMcp(connection, u"tools/call"_s, authorization, params);
        for (int attempt = 0; attempt < 30 && errorText(response) == u"The library is busy. Retry shortly."_s; ++attempt) {
            QTest::qWait(100);
            response = requestMcp(connection, u"tools/call"_s, authorization, params);
        }
        return response;
    };
    const auto toolNames = [&](const QByteArray &authorization) {
        QSet<QString> names;
        for (const auto value : requestMcp(connection, u"tools/list"_s, authorization).body.value(u"result"_s).toObject().value(u"tools"_s).toArray())
            names.insert(value.toObject().value(u"name"_s).toString());
        return names;
    };
    const auto ids = [&itemKey](const QJsonObject &page) {
        QSet<QString> found;
        for (const auto value : page.value(u"items"_s).toArray())
            found.insert(value.toObject().value(itemKey).toString());
        return found;
    };
    const auto insufficient = u"insufficient_scope: The token does not grant this tool."_s;
    const auto notFound = u"not_found: The item is unavailable."_s;
    const auto invalid = u"The tool arguments are invalid."_s;

    // The write tools need notes:write.
    const QSet<QString> readTools{u"list_attachments"_s, u"read_attachment"_s};
    const QSet<QString> writeTools{u"create_attachment_upload"_s, u"unlink_attachment"_s};
    QVERIFY(toolNames(reader).contains(readTools));
    QVERIFY(!toolNames(reader).intersects(writeTools));
    QVERIFY(toolNames(writer).contains(readTools + writeTools));

    // list_attachments pages through the resources that the note links, with a cursor for that note only.
    const auto listed = structured(call(u"list_attachments"_s, {{noteKey, firstNote}}, reader));
    QCOMPARE(ids(listed), (QSet<QString>{report, photo}));
    QVERIFY(listed.value(u"nextCursor"_s).isNull());
    const auto records = listed.value(u"items"_s).toArray();
    const auto reportRecord = std::find_if(records.cbegin(), records.cend(), [&](const QJsonValue &value) {
        return value.toObject().value(itemKey).toString() == report;
    });
    QVERIFY(reportRecord != records.cend());
    QCOMPARE(reportRecord->toObject(),
             (QJsonObject{{itemKey, report},
                          {titleKey, u"report.txt"_s},
                          {u"mediaType"_s, u"text/plain"_s},
                          {u"sizeBytes"_s, qint64(reportBytes.size())},
                          {u"downloadPath"_s, QString(u"/v1/notes/"_s + firstNote + u"/attachments/"_s + report)}}));
    QJsonObject pageArgs{{noteKey, firstNote}, {u"limit"_s, 1}};
    const auto firstPage = structured(call(u"list_attachments"_s, pageArgs, reader));
    QCOMPARE(firstPage.value(u"items"_s).toArray().size(), 1);
    pageArgs.insert(u"cursor"_s, firstPage.value(u"nextCursor"_s));
    const auto lastPage = structured(call(u"list_attachments"_s, pageArgs, reader));
    QCOMPARE(ids(firstPage) + ids(lastPage), (QSet<QString>{report, photo}));
    QVERIFY(lastPage.value(u"nextCursor"_s).isNull());
    pageArgs.insert(noteKey, peerNote);
    QCOMPARE(errorText(call(u"list_attachments"_s, pageArgs, reader)), u"invalid_cursor: Start again from the first page."_s);
    QCOMPARE(errorText(call(u"list_attachments"_s, {{noteKey, hiddenNote}}, reader)), notFound);
    QCOMPARE(errorText(call(u"list_attachments"_s, {{noteKey, firstNote}, {resourceKey, report}}, reader)), invalid);

    // read_attachment returns a PNG, JPEG, GIF or WebP image of 1 MiB or less as image content after the text
    // block. The attachment record stays in structuredContent and in the text.
    const auto content = [](const HttpsResponse &response) {
        return response.body.value(u"result"_s).toObject().value(u"content"_s).toArray();
    };
    const auto readAttachment = [&](const QString &note, const QString &resource) {
        return call(u"read_attachment"_s, {{noteKey, note}, {resourceKey, resource}}, reader);
    };
    const auto imageRecord = [&](const QString &note, const QString &id, const QString &title, qint64 size) {
        return QJsonObject{{itemKey, id},
                           {titleKey, title},
                           {u"mediaType"_s, u"image/png"_s},
                           {u"sizeBytes"_s, size},
                           {u"downloadPath"_s, QString(u"/v1/notes/"_s + note + u"/attachments/"_s + id)}};
    };
    const auto inlined = [](const QJsonObject &record, const QByteArray &bytes) {
        return QJsonArray{QJsonObject{{u"type"_s, u"text"_s}, {u"text"_s, QString::fromUtf8(QJsonDocument(record).toJson(QJsonDocument::Compact))}},
                          QJsonObject{{u"type"_s, u"image"_s}, {u"data"_s, QString::fromLatin1(bytes.toBase64())}, {u"mimeType"_s, u"image/png"_s}}};
    };
    const auto photoRecord = imageRecord(firstNote, photo, u"photo.png"_s, photoBytes.size());
    const auto photoRead = readAttachment(firstNote, photo);
    QCOMPARE(structured(photoRead), photoRecord);
    QCOMPARE(content(photoRead), inlined(photoRecord, photoBytes));
    const auto largestRead = readAttachment(galleryNote, largestImage);
    const auto largestRecord = imageRecord(galleryNote, largestImage, u"largest.png"_s, largestBytes.size());
    QCOMPARE(structured(largestRead), largestRecord);
    // QVERIFY, because QCOMPARE would print the 1 MiB image on a failure.
    QVERIFY(content(largestRead) == inlined(largestRecord, largestBytes));

    // Any other file comes with a single-use download ticket, for every library:read client. The ticket goes in
    // its header to GET /transfers/download on the listener origin, and binds the note and the resource.
    const auto origin = connection.value(u"url"_s).toString();
    const auto tickets = listener.transferTickets;
    QVERIFY(tickets);
    const auto expiresSoon = [](const QJsonObject &result) {
        const auto text = result.value(u"expiresAt"_s).toString();
        const auto remaining = QDateTime::currentDateTimeUtc().secsTo(QDateTime::fromString(text, Qt::ISODateWithMs));
        return text.endsWith(u'Z') && remaining > 4 * 60 && remaining <= 5 * 60;
    };
    for (const auto &[note, resource, record] :
         {std::tuple{firstNote, report, reportRecord->toObject()},
          std::tuple{galleryNote, oversizedImage, imageRecord(galleryNote, oversizedImage, u"oversized.png"_s, oversizedBytes.size())}}) {
        const auto response = readAttachment(note, resource);
        QCOMPARE(content(response).size(), 1);
        auto result = structured(response);
        QCOMPARE(result.value(u"downloadUrl"_s).toString(), origin + u"/transfers/download"_s);
        QCOMPARE(result.value(u"ticketHeader"_s).toString(), u"Faristol-Transfer-Ticket"_s);
        QVERIFY(expiresSoon(result));
        const auto ticket = result.value(u"ticket"_s).toString().toLatin1();
        for (const auto &key : {u"downloadUrl"_s, u"ticket"_s, u"ticketHeader"_s, u"expiresAt"_s})
            result.remove(key);
        QCOMPARE(result, record);
        const auto download = tickets->consumeDownload(ticket);
        QVERIFY(download);
        QCOMPARE(download->clientId, readerId);
        QCOMPARE(download->target.noteId, note);
        QCOMPARE(download->target.resourceId, resource);
        QVERIFY(!tickets->consumeDownload(ticket));
    }
    // A resource that the note does not link, and a note outside the grant, fail with the REST code.
    QCOMPARE(errorText(readAttachment(peerNote, photo)), notFound);
    QCOMPARE(errorText(readAttachment(hiddenNote, report)), notFound);

    // unlink_attachment refuses a missing scope, a stale revision, a note outside the grant and a resource that
    // the note does not link, with the REST codes.
    const auto readNote = [&](const QString &id) {
        return structured(call(u"read_note"_s, {{noteKey, id}}, writer));
    };
    const auto revision = readNote(firstNote).value(revisionKey).toString();
    const auto peerRevision = readNote(peerNote).value(revisionKey).toString();
    QVERIFY(!revision.isEmpty() && !peerRevision.isEmpty());
    const auto unlink = [&](const QString &note, const QString &noteRevision, const QString &resource, const QByteArray &authorization) {
        return call(u"unlink_attachment"_s, {{noteKey, note}, {revisionKey, noteRevision}, {resourceKey, resource}}, authorization);
    };
    QCOMPARE(errorText(unlink(firstNote, revision, report, reader)), insufficient);
    QCOMPARE(errorText(unlink(firstNote, u"\"stale\""_s, report, writer)), u"stale_revision: Read the note again before making changes."_s);
    QCOMPARE(errorText(unlink(hiddenNote, revision, report, writer)), notFound);
    QCOMPARE(errorText(unlink(peerNote, peerRevision, photo, writer)), notFound);
    QCOMPARE(errorText(unlink(firstNote, revision, u"not-a-resource"_s, writer)), invalid);
    QCOMPARE(readNote(firstNote).value(revisionKey).toString(), revision);

    // An unlink saves the note with the link text and a new revision. The same key replays the saved result.
    const QJsonObject unlinkArgs{{noteKey, firstNote}, {revisionKey, revision}, {resourceKey, report}, {u"idempotencyKey"_s, u"unlink-report"_s}};
    const auto saved = structured(call(u"unlink_attachment"_s, unlinkArgs, writer));
    const auto savedKeys = saved.keys();
    QCOMPARE(QSet<QString>(savedKeys.cbegin(), savedKeys.cend()),
             (QSet<QString>{u"kind"_s, itemKey, titleKey, u"notebookId"_s, u"notebookPath"_s, u"updatedAt"_s, bodyKey, revisionKey}));
    QCOMPARE(saved.value(itemKey).toString(), firstNote);
    QCOMPARE(saved.value(u"notebookId"_s).toString(), grantRoot);
    QCOMPARE(saved.value(bodyKey).toString(), u"Field notes\n\nreport.txt\n\n"_s + photoLink);
    const auto newRevision = saved.value(revisionKey).toString();
    QVERIFY(!newRevision.isEmpty() && newRevision != revision);
    QCOMPARE(readNote(firstNote).value(revisionKey).toString(), newRevision);
    QCOMPARE(structured(call(u"unlink_attachment"_s, unlinkArgs, writer)).value(revisionKey).toString(), newRevision);
    QCOMPARE(ids(structured(call(u"list_attachments"_s, {{noteKey, firstNote}}, reader))), QSet<QString>{photo});

    // Other notes keep their links, and the resource keeps its bytes.
    QCOMPARE(readNote(peerNote).value(bodyKey).toString(), sharedBody);
    QCOMPARE(ids(structured(call(u"list_attachments"_s, {{noteKey, peerNote}}, reader))), QSet<QString>{report});
    if (remote) {
        QCOMPARE(clipper.notes.value(hiddenNote).value(bodyKey).toString(), sharedBody);
        QVERIFY(clipper.resources.contains(report));
        QCOMPARE(clipper.blobs.value(report), reportBytes);
    } else {
        QVERIFY(readFile(files.filePath(hiddenNote + u".md"_s)).contains(sharedBody.toUtf8()));
        QVERIFY(QFileInfo::exists(files.filePath(report + u".md"_s)));
        QCOMPARE(readFile(files.filePath(u".resource/"_s + report)), reportBytes);
    }

    // create_attachment_upload checks its arguments before the call runs.
    const QJsonObject upload{{noteKey, firstNote},
                             {revisionKey, newRevision},
                             {u"filename"_s, u"notes.txt"_s},
                             {u"mediaType"_s, u"text/plain; charset=utf-8"_s},
                             {u"size"_s, 33554432}};
    QCOMPARE(errorText(call(u"create_attachment_upload"_s, upload, reader)), insufficient);
    const QList<std::pair<QString, QJsonValue>> invalidUploads{{u"size"_s, 0},
                                                               {u"size"_s, 1e19},
                                                               {u"size"_s, 1.5},
                                                               {u"size"_s, u"12"_s},
                                                               {u"size"_s, QJsonValue::Undefined},
                                                               {u"filename"_s, QString()},
                                                               {u"filename"_s, u"two\nlines.txt"_s},
                                                               {u"filename"_s, u"reports/"_s},
                                                               {u"filename"_s, u"reports\\.."_s},
                                                               {u"mediaType"_s, u"text"_s},
                                                               {u"mediaType"_s, u"text/plain\r\nX-Injected: 1"_s},
                                                               {resourceKey, report}};
    for (const auto &[key, value] : invalidUploads) {
        auto args = upload;
        if (value.isUndefined())
            args.remove(key);
        else
            args.insert(key, value);
        QVERIFY2(errorText(call(u"create_attachment_upload"_s, args, writer)) == invalid, qPrintable(key));
    }
    // A whole size over 32 MiB gets the REST size-limit code.
    for (const qint64 size : {qint64(33554433), std::numeric_limits<qint64>::max()}) {
        auto args = upload;
        args.insert(u"size"_s, size);
        QCOMPARE(errorText(call(u"create_attachment_upload"_s, args, writer)), u"attachment_too_large: The attachment exceeds the operation's size limit."_s);
    }
    QCOMPARE(errorText(call(u"read_attachment"_s, {{noteKey, firstNote}}, reader)), invalid);

    // create_attachment_upload checks the grant and the revision, then issues an upload ticket for PUT
    // /transfers/upload. The ticket binds the declared file and the idempotency key. Faristol makes a key when
    // the client sends none.
    const auto uploadTicket = [&](const QJsonObject &args, const QByteArray &authorization) {
        return structured(call(u"create_attachment_upload"_s, args, authorization));
    };
    const auto issued = uploadTicket(upload, writer);
    const auto issuedKeys = issued.keys();
    QCOMPARE(QSet<QString>(issuedKeys.cbegin(), issuedKeys.cend()),
             (QSet<QString>{u"uploadUrl"_s, u"method"_s, u"ticket"_s, u"ticketHeader"_s, u"expiresAt"_s, u"idempotencyKey"_s}));
    QCOMPARE(issued.value(u"uploadUrl"_s).toString(), origin + u"/transfers/upload"_s);
    QCOMPARE(issued.value(u"method"_s).toString(), u"PUT"_s);
    QCOMPARE(issued.value(u"ticketHeader"_s).toString(), u"Faristol-Transfer-Ticket"_s);
    QVERIFY(expiresSoon(issued));
    const auto generatedKey = issued.value(u"idempotencyKey"_s).toString();
    QVERIFY(QRegularExpression(u"\\A[A-Za-z0-9._~-]{1,128}\\z"_s).match(generatedKey).hasMatch());
    const auto uploaded = tickets->consumeUpload(issued.value(u"ticket"_s).toString().toLatin1());
    QVERIFY(uploaded);
    QCOMPARE(uploaded->clientId, writerId);
    QCOMPARE(uploaded->target.noteId, firstNote);
    QCOMPARE(uploaded->target.revision, newRevision.toLatin1());
    QCOMPARE(uploaded->target.size, qint64(33554432));
    QCOMPARE(uploaded->target.mediaType, u"text/plain; charset=utf-8"_s);
    QCOMPARE(uploaded->target.filename, u"notes.txt"_s);
    QCOMPARE(uploaded->target.idempotencyKey, generatedKey.toLatin1());
    QVERIFY(!tickets->consumeUpload(issued.value(u"ticket"_s).toString().toLatin1()));
    auto keyed = upload;
    keyed.insert(u"idempotencyKey"_s, u"upload-notes"_s);
    const auto keyedTicket = uploadTicket(keyed, writer);
    QCOMPARE(keyedTicket.value(u"idempotencyKey"_s).toString(), u"upload-notes"_s);
    const auto keyedUpload = tickets->consumeUpload(keyedTicket.value(u"ticket"_s).toString().toLatin1());
    QVERIFY(keyedUpload);
    QCOMPARE(keyedUpload->target.idempotencyKey, QByteArray("upload-notes"));

    // A stale revision and a note outside the grant fail with the REST codes. A missing scope fails above.
    auto stale = upload;
    stale.insert(revisionKey, revision);
    QCOMPARE(errorText(call(u"create_attachment_upload"_s, stale, writer)), u"stale_revision: Read the note again before making changes."_s);
    auto hidden = upload;
    hidden.insert(noteKey, hiddenNote);
    QCOMPARE(errorText(call(u"create_attachment_upload"_s, hidden, writer)), notFound);

    // A registered client gets a ticket that follows its registry entry, so revoking the client ends the ticket.
    QString error;
    auto &credentials = server.clientCredentials();
    const auto registered = credentials.createClient(u"Registered uploader"_s, {source.mutationIdentity(), grantRoot, true, false}, error);
    QVERIFY2(!registered.isEmpty(), qPrintable(error));
    const auto registeredId = registered.value(u"id"_s).toString();
    const auto registeredToken = requestToken(connection, registeredId, registered.value(u"secret"_s).toByteArray(), listener.mcpUrl(), {});
    QCOMPARE(registeredToken.status, 200);
    const auto registeredWriter = bearer(registeredToken).value(Header::Authorization).toByteArray();
    const auto registeredTicket = [&] {
        return uploadTicket(upload, registeredWriter).value(u"ticket"_s).toString().toLatin1();
    };
    const auto registeredUpload = tickets->consumeUpload(registeredTicket());
    QVERIFY(registeredUpload);
    QCOMPARE(registeredUpload->clientId, registeredId);
    const auto beforeRevoke = registeredTicket();
    QVERIFY(!beforeRevoke.isEmpty());
    QVERIFY2(credentials.revokeClient(registeredId, error), qPrintable(error));
    QVERIFY(!tickets->consumeUpload(beforeRevoke));

    // The mutation sink saw the refused and the saved unlinks under the writer's ID.
    using Mutation = FaristolApiMutation;
    QVERIFY(std::all_of(mutations.cbegin(), mutations.cend(), [&writerId](const Mutation &mutation) {
        return mutation.clientId == writerId && mutation.operation == Mutation::Operation::DeleteAttachment;
    }));
    QVERIFY(std::any_of(mutations.cbegin(), mutations.cend(), [&firstNote](const Mutation &mutation) {
        return mutation.itemId == firstNote && mutation.outcome == Mutation::Outcome::Conflict;
    }));
    QVERIFY(std::any_of(mutations.cbegin(), mutations.cend(), [&firstNote](const Mutation &mutation) {
        return mutation.itemId == firstNote && mutation.outcome == Mutation::Outcome::Succeeded;
    }));

    // PUT /transfers/upload takes the file as the raw body, with the ticket in its header. The ingress consumes
    // the ticket before it reads the body, and asks for the body with 100 Continue only after the ticket passed.
    // A response is the same as a REST upload's.
    const QByteArray notes("Transfer\nnotes\0bytes\r\n", 22);
    const auto notesLength = "Content-Length: " + QByteArray::number(notes.size()) + "\r\n";
    const auto continued = QByteArray("Expect: 100-continue\r\n");
    const auto chunkedFraming = "Transfer-Encoding: chunked\r\n" + continued;
    // The create_attachment_upload arguments for notes.txt at the note's current revision.
    const auto notesArgs = [&](const QString &key, qint64 size = 22) {
        auto args = upload;
        args.insert(revisionKey, readNote(firstNote).value(revisionKey));
        args.insert(u"mediaType"_s, u"text/plain"_s);
        args.insert(u"size"_s, size);
        args.insert(u"idempotencyKey"_s, key);
        return args;
    };
    // The fixture writer asks for the ticket unless authorization is set.
    const auto ticketFor = [&](const QJsonObject &args, const QByteArray &authorization = {}) {
        return uploadTicket(args, authorization.isEmpty() ? writer : authorization).value(u"ticket"_s).toString().toLatin1();
    };
    const auto notesTicket = [&](const QString &key, qint64 size = 22, const QByteArray &authorization = {}) {
        return ticketFor(notesArgs(key, size), authorization);
    };
    // headers replaces the Content-Length of bytes.
    const auto put = [&](const QByteArray &ticket, const QByteArray &bytes, const QByteArray &headers = {}) {
        QByteArray head = "PUT /transfers/upload HTTP/1.1\r\n";
        if (!ticket.isEmpty())
            head += "Faristol-Transfer-Ticket: " + ticket + "\r\n";
        head += headers.isNull() ? "Content-Length: " + QByteArray::number(bytes.size()) + "\r\n" : headers;
        return rawHttps(connection, head, bytes);
    };
    const auto get = [&](const QByteArray &ticket, const QByteArray &authorization = {}) {
        QByteArray head = "GET /transfers/download HTTP/1.1\r\n";
        if (!ticket.isEmpty())
            head += "Faristol-Transfer-Ticket: " + ticket + "\r\n";
        if (!authorization.isEmpty())
            head += "Authorization: " + authorization + "\r\n";
        return rawHttps(connection, head);
    };
    const auto json = [](const RawResponse &response) {
        return QJsonDocument::fromJson(response.body).object();
    };
    const auto refused = [&json](const RawResponse &response, int status, const QString &code) {
        return response.status == status && json(response).value(u"code"_s).toString() == code;
    };
    const auto header = [](const RawResponse &response, const auto &name) {
        return response.headers.value(name).toByteArray();
    };

    // Two tickets at the current revision, each with its own idempotency key.
    const auto before = readNote(firstNote);
    const auto originalArgs = notesArgs(u"transfer-notes"_s);
    const auto firstTicket = ticketFor(originalArgs);
    const auto lateTicket = notesTicket(u"transfer-late"_s);
    QVERIFY(!firstTicket.isEmpty() && !lateTicket.isEmpty());

    // Qt's request debug output is on for this upload, and it still never shows the ticket: Qt never sees it.
    QLoggingCategory::setFilterRules(u"qt.httpserver*.debug=true"_s);
    listenerLogFilter = QLoggingCategory::installFilter(showHttpLogs);
    capturedLogs.clear();
    auto previousHandler = qInstallMessageHandler(captureLog);
    const auto stored = put(firstTicket, chunked(notes, 8), chunkedFraming);
    qInstallMessageHandler(previousHandler);
    QLoggingCategory::installFilter(listenerLogFilter);
    QLoggingCategory::setFilterRules({});
    const auto uploadLogs = capturedLogs.join(u'\n');
    QVERIFY(uploadLogs.contains(u"/transfers/upload"_s));
    QVERIFY(!uploadLogs.contains(QString::fromLatin1(firstTicket)));

    QVERIFY(stored.continued);
    QCOMPARE(stored.status, 201);
    const auto record = json(stored);
    const auto notesId = record.value(itemKey).toString();
    QVERIFY(LibrarySource::validResourceId(notesId));
    const QString notesPath = u"/v1/notes/"_s + firstNote + u"/attachments/"_s + notesId;
    QCOMPARE(record,
             (QJsonObject{{itemKey, notesId},
                          {titleKey, u"notes.txt"_s},
                          {u"mediaType"_s, u"text/plain"_s},
                          {u"sizeBytes"_s, qint64(notes.size())},
                          {u"downloadPath"_s, notesPath}}));
    QCOMPARE(header(stored, Header::Location), notesPath.toLatin1());
    QCOMPARE(header(stored, Header::ContentType), QByteArray("application/json"));
    QCOMPARE(header(stored, Header::CacheControl), QByteArray("no-store"));
    QVERIFY(!header(stored, "X-Request-ID").isEmpty());
    const auto noteEtag = header(stored, "Faristol-Note-ETag");
    // The note links the file, and the response gives its new revision.
    const auto linked = readNote(firstNote);
    QCOMPARE(linked.value(bodyKey).toString(), before.value(bodyKey).toString() + u"\n\n[notes.txt](:/"_s + notesId + u')');
    QCOMPARE(linked.value(revisionKey).toString().toLatin1(), noteEtag);

    // A used ticket is refused before the body is read: no 100 Continue, and the connection closes.
    const auto reused = put(firstTicket, notes, notesLength + continued);
    QVERIFY(!reused.continued);
    QVERIFY(refused(reused, 403, u"invalid_ticket"_s));
    QCOMPARE(header(reused, Header::Connection), QByteArray("close"));
    // To retry after a lost response, the client asks again with the same key and the original arguments. The
    // note has a new revision, but the journal holds the key's upload, so the tool issues a ticket. The PUT with
    // the same bytes replays the saved 201 and does not link the file again. Other bytes are another upload.
    const auto retryTicket = ticketFor(originalArgs);
    QVERIFY(!retryTicket.isEmpty());
    const auto replay = put(retryTicket, notes);
    QCOMPARE(replay.status, 201);
    QCOMPARE(json(replay), record);
    QCOMPARE(header(replay, Header::Location), notesPath.toLatin1());
    QCOMPARE(header(replay, "Faristol-Note-ETag"), noteEtag);
    QCOMPARE(readNote(firstNote).value(bodyKey).toString(), linked.value(bodyKey).toString());
    // Sharing makes the note read-only. The journal holds the key, so the retry still gets a ticket and the PUT
    // replays the saved 201. A key that the journal does not hold gets content_restricted.
    const auto notePath = files.filePath(firstNote + u".md"_s);
    const auto unsharedFile = remote ? QByteArray() : readFile(notePath);
    const auto setShared = [&](bool shared) {
        if (remote) {
            clipper.notes[firstNote].insert(u"share_id"_s, shared ? u"fixture-share"_s : QString());
            return true;
        }
        const QByteArray separator = unsharedFile.endsWith('\n') ? "" : "\n";
        return writeFixtureFile(notePath, shared ? unsharedFile + separator + "share_id: fixture-share" : unsharedFile);
    };
    QVERIFY(setShared(true));
    const auto sharedRetry = ticketFor(originalArgs);
    QVERIFY(!sharedRetry.isEmpty());
    const auto sharedReplay = put(sharedRetry, notes);
    QCOMPARE(sharedReplay.status, 201);
    QCOMPARE(json(sharedReplay), record);
    QCOMPARE(header(sharedReplay, "Faristol-Note-ETag"), noteEtag);
    QCOMPARE(errorText(call(u"create_attachment_upload"_s, notesArgs(u"transfer-shared"_s), writer)),
             u"content_restricted: The library restricts changes to this item."_s);
    QVERIFY(setShared(false));
    QCOMPARE(readNote(firstNote).value(revisionKey).toString().toLatin1(), noteEtag);
    const auto otherBytesTicket = ticketFor(originalArgs);
    QVERIFY(!otherBytesTicket.isEmpty());
    QVERIFY(refused(put(otherBytesTicket, QByteArray(notes.size(), 'x')), 409, u"idempotency_key_reused"_s));
    // A key that the journal does not hold gets no ticket for an old revision. A ticket issued before the note
    // changed is refused at the PUT.
    auto newKeyArgs = originalArgs;
    newKeyArgs.insert(u"idempotencyKey"_s, u"transfer-new"_s);
    QCOMPARE(errorText(call(u"create_attachment_upload"_s, newKeyArgs, writer)), u"stale_revision: Read the note again before making changes."_s);
    QVERIFY(refused(put(lateTicket, notes), 412, u"stale_revision"_s));
    QCOMPARE(readNote(firstNote).value(bodyKey).toString(), linked.value(bodyKey).toString());

    // The body needs Content-Length or chunked framing. A body over the ticket's size is refused at once when its
    // Content-Length declares it, and while it is read when its chunks bring it.
    const auto declared = put(notesTicket(u"transfer-declared"_s, notes.size() - 1), notes, notesLength + continued);
    QVERIFY(!declared.continued);
    QVERIFY(refused(declared, 413, u"attachment_too_large"_s));
    QCOMPARE(header(declared, Header::Connection), QByteArray("close"));
    const auto overflow = put(notesTicket(u"transfer-overflow"_s, notes.size() - 1), chunked(notes, 8), chunkedFraming);
    QVERIFY(overflow.continued);
    QVERIFY(refused(overflow, 413, u"attachment_too_large"_s));
    QVERIFY(refused(put(notesTicket(u"transfer-unframed"_s), {}, ""), 411, u"length_required"_s));
    QCOMPARE(readNote(firstNote).value(revisionKey).toString().toLatin1(), noteEtag);

    // A ticket binds its note. A note outside the client's grant, and a resource that the note does not link, fail
    // with the REST codes.
    const auto grant = [&](bool notesWrite) {
        return FaristolClientCredentials::Grant{source.mutationIdentity(), grantRoot, notesWrite, false};
    };
    const auto hiddenUpload = tickets->issueUpload({{writerId, grant(true)}, false}, {hiddenNote, noteEtag, 22, u"text/plain"_s, u"notes.txt"_s, "hidden"});
    QVERIFY(hiddenUpload);
    QVERIFY(refused(put(hiddenUpload->value, notes), 404, u"not_found"_s));
    const auto unlinkedDownload = tickets->issueDownload({{readerId, grant(false)}, false}, {peerNote, photo});
    QVERIFY(unlinkedDownload);
    QVERIFY(refused(get(unlinkedDownload->value), 404, u"not_found"_s));

    // A ticket of the other kind is refused, and the attempt uses it up. A bearer token authorizes no transfer.
    const auto downloadTicket = [&] {
        return structured(readAttachment(firstNote, notesId)).value(u"ticket"_s).toString().toLatin1();
    };
    const auto wrongUpload = downloadTicket();
    QVERIFY(refused(put(wrongUpload, notes), 403, u"invalid_ticket"_s));
    QVERIFY(refused(get(wrongUpload), 403, u"invalid_ticket"_s));
    const auto wrongDownload = notesTicket(u"transfer-kind"_s);
    QVERIFY(refused(get(wrongDownload), 403, u"invalid_ticket"_s));
    QVERIFY(refused(put(wrongDownload, notes), 403, u"invalid_ticket"_s));
    QVERIFY(refused(get({}, reader), 403, u"invalid_ticket"_s));
    QVERIFY(refused(put({}, notes, "Authorization: " + writer + "\r\n" + notesLength), 403, u"invalid_ticket"_s));

    // /mcp and /v1 grant nothing for a ticket, as a bearer token or in its header, and leave it unused.
    const auto fetchTicket = downloadTicket();
    QHttpHeaders bearerTicket;
    bearerTicket.append(Header::Authorization, "Bearer " + fetchTicket);
    QHttpHeaders ticketHeader;
    ticketHeader.append(FaristolTransferTickets::header, fetchTicket);
    auto mcpWithTicket = mcpHeaders(u"tools/list"_s);
    mcpWithTicket.append(FaristolTransferTickets::header, fetchTicket);
    QCOMPARE(requestMcp(connection, u"tools/list"_s, bearerTicket.value(Header::Authorization).toByteArray()).status, 401);
    QCOMPARE(requestHttps(connection, u"/mcp"_s, mcpWithTicket, mcpRequestBody(u"tools/list"_s, mcpProtocol, 1)).status, 401);
    QCOMPARE(requestHttps(connection, u"/v1/notes/"_s + firstNote, bearerTicket).status, 401);
    QCOMPARE(requestHttps(connection, u"/v1/notes/"_s + firstNote, ticketHeader).status, 401);

    // GET /transfers/download streams the file with the REST download headers. The listener's log filter keeps
    // Qt's request debug output, and with it the ticket header, out of the logs.
    QLoggingCategory::setFilterRules(u"qt.httpserver*.debug=true"_s);
    capturedLogs.clear();
    previousHandler = qInstallMessageHandler(captureLog);
    const auto fetched = get(fetchTicket);
    qInstallMessageHandler(previousHandler);
    QLoggingCategory::setFilterRules({});
    QVERIFY(!capturedLogs.join(u'\n').contains(QString::fromLatin1(fetchTicket)));
    QCOMPARE(fetched.status, 200);
    QCOMPARE(fetched.body, notes);
    QCOMPARE(header(fetched, Header::ContentType), QByteArray("application/octet-stream"));
    QCOMPARE(header(fetched, Header::ContentDisposition), QByteArray("attachment; filename=\"notes.txt\"; filename*=UTF-8''notes.txt"));
    QCOMPARE(header(fetched, Header::CacheControl), QByteArray("no-store"));
    QVERIFY(!header(fetched, "X-Request-ID").isEmpty());
    QVERIFY(refused(get(fetchTicket), 403, u"invalid_ticket"_s));

    // Revoking a registered client ends its upload ticket.
    const auto revocable = credentials.createClient(u"Revoked uploader"_s, {source.mutationIdentity(), grantRoot, true, false}, error);
    QVERIFY2(!revocable.isEmpty(), qPrintable(error));
    const auto revocableId = revocable.value(u"id"_s).toString();
    const auto revocableToken = requestToken(connection, revocableId, revocable.value(u"secret"_s).toByteArray(), listener.mcpUrl(), {});
    QCOMPARE(revocableToken.status, 200);
    const auto revokedTicket = notesTicket(u"transfer-revoked"_s, notes.size(), bearer(revocableToken).value(Header::Authorization).toByteArray());
    QVERIFY(!revokedTicket.isEmpty());
    QVERIFY2(credentials.revokeClient(revocableId, error), qPrintable(error));
    QVERIFY(refused(put(revokedTicket, notes), 403, u"invalid_ticket"_s));
    QCOMPARE(readNote(firstNote).value(revisionKey).toString().toLatin1(), noteEtag);

    // The mutation sink saw each upload that a valid ticket authorized, under the ticket's client.
    const auto uploads = [&](const QString &note, Mutation::Outcome outcome) {
        return std::count_if(mutations.cbegin(), mutations.cend(), [&](const Mutation &mutation) {
            return mutation.operation == Mutation::Operation::UploadAttachment && mutation.clientId == writerId && mutation.itemId == note
                && mutation.outcome == outcome;
        });
    };
    QCOMPARE(uploads(firstNote, Mutation::Outcome::Succeeded), 3);
    QCOMPARE(uploads(firstNote, Mutation::Outcome::Conflict), 2);
    QCOMPARE(uploads(firstNote, Mutation::Outcome::Denied), 3);
    QCOMPARE(uploads(hiddenNote, Mutation::Outcome::Denied), 1);
}

// Transfer tickets are single use, live five minutes and bind one kind of transfer. They end with the
// client's registry epoch, its OAuth session, MCP itself and the listener.
void FaristolApiServerTest::transferTickets()
{
    using namespace std::chrono_literals;
    using Tickets = FaristolTransferTickets;
    using Grant = FaristolClientCredentials::Grant;
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto notebookId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;
    const auto noteId = u"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"_s;
    const auto resourceId = u"cccccccccccccccccccccccccccccccc"_s;
    QVERIFY(root.mkpath(u"library"_s));
    QVERIFY(
        writeFixtureFile(root.filePath(u"library/"_s + notebookId + u".md"_s), u"Ticket fixture\n\nid: %1\nparent_id: \ntype_: 2"_s.arg(notebookId).toUtf8()));
    SyncFolderSource source;
    LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
    source.open(root.filePath(u"library"_s), false);
    QTRY_VERIFY(library.apiMetadataReady());
    const auto identity = library.activeSource()->mutationIdentity();
    const McpOAuthFixture oauth{u"faristol-ticket-fixture"_s};
    credentialTime = {};
    FaristolHttpsListener listener({},
                                   FaristolMcpOAuth::Configuration{
                                       {oauth.clientId, u"Faristol ticket fixture"_s, QUrl(oauth.redirectUri)},
                                       [&](const FaristolMcpOAuth::ConsentRequest &) {
                                           return QtFuture::makeReadyValueFuture(std::optional(Grant{identity, notebookId}));
                                       },
                                       [] {
                                           return credentialTime;
                                       },
                                   });
    FaristolServer server(library, listener, {}, statePaths(root));
    QString error = server.start();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    // Hold the store as a route does, so the test sees what stop() leaves behind.
    const auto tickets = listener.transferTickets;
    QVERIFY(tickets);
    const auto connection = listener.connectionSettings();

    auto &credentials = server.clientCredentials();
    const auto registerWriter = [&] {
        const auto id = server.createScopedClient(u"Ticket writer"_s, notebookId, error).value(u"id"_s).toString();
        const Grant writer{identity, notebookId, true, false};
        return credentials.setGrant(id, writer, error) ? Tickets::Holder{{id, writer}, true} : Tickets::Holder{};
    };
    const auto writer = registerWriter();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const Tickets::Upload upload{noteId, "\"revision-1\"", 1024, u"image/png"_s, u"photo.png"_s, "upload-key-1"};
    const Tickets::Download download{noteId, resourceId};
    const auto confirmed = [](const FaristolApiAccess &access) {
        return access.status() == FaristolApiAccess::Status::Confirmed;
    };
    const auto writes = [](const FaristolApiAccess &access) {
        const auto client = access.authenticatedClient();
        return client && client->grant && client->grant->notesWrite;
    };
    // A refused issue gives an empty value, which no consume accepts.
    const auto valueOf = [](const std::optional<Tickets::Issued> &ticket) {
        return ticket ? ticket->value : QByteArray();
    };

    // The value is 32 random bytes in base64url. It binds every upload field, and access follows the client.
    const auto issued = tickets->issueUpload(writer, upload);
    QVERIFY(issued);
    QVERIFY(QRegularExpression(u"\\A[A-Za-z0-9_-]{43}\\z"_s).match(QString::fromLatin1(issued->value)).hasMatch());
    QVERIFY(issued->expires == credentialTime + 5min);
    QVERIFY(valueOf(tickets->issueUpload(writer, upload)) != issued->value);
    const auto consumed = tickets->consumeUpload(issued->value);
    QVERIFY(consumed);
    QCOMPARE(consumed->clientId, writer.client.id);
    QCOMPARE(consumed->target.noteId, noteId);
    QCOMPARE(consumed->target.revision, upload.revision);
    QCOMPARE(consumed->target.size, upload.size);
    QCOMPARE(consumed->target.mediaType, upload.mediaType);
    QCOMPARE(consumed->target.filename, upload.filename);
    QCOMPARE(consumed->target.idempotencyKey, upload.idempotencyKey);
    QVERIFY(confirmed(consumed->access));
    QVERIFY(writes(consumed->access));
    // Reuse, unknown and malformed values.
    QVERIFY(!tickets->consumeUpload(issued->value));
    QVERIFY(!tickets->consumeUpload(QByteArray(43, 'A')));
    QVERIFY(!tickets->consumeUpload({}));

    // Qt's HTTP server debug output shows raw request headers. The listener's log filter keeps it off, even
    // when the logging rules turn it on, so a ticket value never reaches the logs.
    const auto logs = [&](bool shown) -> std::optional<QString> {
        QHttpHeaders headers;
        headers.append(Tickets::header, issued->value);
        if (shown)
            listenerLogFilter = QLoggingCategory::installFilter(showHttpLogs);
        capturedLogs.clear();
        const auto previous = qInstallMessageHandler(captureLog);
        const auto status = requestHttps(connection, u"/v1/notebooks"_s, headers).status;
        qInstallMessageHandler(previous);
        if (shown)
            QLoggingCategory::installFilter(listenerLogFilter);
        return status == 401 ? std::optional(capturedLogs.join(u'\n')) : std::nullopt;
    };
    QLoggingCategory::setFilterRules(u"qt.httpserver*.debug=true"_s);
    const auto shownLogs = logs(true);
    const auto filteredLogs = logs(false);
    QLoggingCategory::setFilterRules({});
    QVERIFY(shownLogs && shownLogs->contains(QString::fromLatin1(issued->value)));
    QVERIFY(filteredLogs && !filteredLogs->contains(QString::fromLatin1(issued->value)));

    // A ticket of the other kind is refused, and the attempt uses it up.
    const auto downloadTicket = tickets->issueDownload(writer, download);
    QVERIFY(downloadTicket);
    QVERIFY(!tickets->consumeUpload(downloadTicket->value));
    QVERIFY(!tickets->consumeDownload(downloadTicket->value));
    const auto fetched = tickets->consumeDownload(valueOf(tickets->issueDownload(writer, download)));
    QVERIFY(fetched);
    QCOMPARE(fetched->target.noteId, noteId);
    QCOMPARE(fetched->target.resourceId, resourceId);
    QVERIFY(confirmed(fetched->access));

    // A ticket expires five minutes after issue.
    const auto early = tickets->issueDownload(writer, download);
    const auto late = tickets->issueDownload(writer, download);
    QVERIFY(early && late);
    credentialTime += 5min - 1s;
    QVERIFY(tickets->consumeDownload(early->value));
    credentialTime += 1s;
    QVERIFY(!tickets->consumeDownload(late->value));

    // The transfer endpoints refuse an expired ticket. Until then the ticket passes, and the fixture's missing note
    // gives the REST not_found.
    const auto put = [&](const std::optional<Tickets::Issued> &ticket) {
        return rawHttps(connection, "PUT /transfers/upload HTTP/1.1\r\nFaristol-Transfer-Ticket: " + valueOf(ticket) + "\r\nContent-Length: 4\r\n", "file");
    };
    const auto get = [&](const std::optional<Tickets::Issued> &ticket) {
        return rawHttps(connection, "GET /transfers/download HTTP/1.1\r\nFaristol-Transfer-Ticket: " + valueOf(ticket) + "\r\n");
    };
    const auto code = [](const RawResponse &response) {
        return QString::number(response.status) + u' ' + QJsonDocument::fromJson(response.body).object().value(u"code"_s).toString();
    };
    const auto lastUpload = tickets->issueUpload(writer, upload);
    const auto expiredUpload = tickets->issueUpload(writer, upload);
    const auto lastDownload = tickets->issueDownload(writer, download);
    const auto expiredDownload = tickets->issueDownload(writer, download);
    credentialTime += 5min - 1s;
    QCOMPARE(code(put(lastUpload)), u"404 not_found"_s);
    QCOMPARE(code(get(lastDownload)), u"404 not_found"_s);
    credentialTime += 1s;
    QCOMPARE(code(put(expiredUpload)), u"403 invalid_ticket"_s);
    QCOMPARE(code(get(expiredDownload)), u"403 invalid_ticket"_s);

    // A client holds at most 16 tickets. The 17th ends its oldest one.
    QList<Tickets::Issued> held;
    for (int i = 0; i < 17; ++i) {
        credentialTime += 1s;
        const auto next = tickets->issueDownload(writer, download);
        QVERIFY(next);
        held.append(*next);
    }
    QVERIFY(!tickets->consumeDownload(held.constFirst().value));
    QVERIFY(tickets->consumeDownload(held.constLast().value));

    // Any grant change ends the client's tickets, also a same-library change that keeps the epoch. A ticket
    // consumed before the change gives no access after it.
    const auto consumedBefore = tickets->consumeUpload(valueOf(tickets->issueUpload(writer, upload)));
    QVERIFY(consumedBefore);
    QVERIFY(writes(consumedBefore->access));
    const auto beforeChange = tickets->issueUpload(writer, upload);
    QVERIFY(beforeChange);
    QVERIFY2(credentials.setGrant(writer.client.id, Grant{identity, notebookId}, error), qPrintable(error));
    QVERIFY(!tickets->consumeUpload(beforeChange->value));
    QVERIFY(!confirmed(consumedBefore->access));
    // A ticket issued after the change follows the new grant. Access never exceeds the current grant or the issued one.
    const auto readOnly = tickets->consumeUpload(valueOf(tickets->issueUpload(writer, upload)));
    QVERIFY(readOnly);
    QVERIFY(confirmed(readOnly->access));
    QVERIFY(!writes(readOnly->access));
    QVERIFY2(credentials.setGrant(writer.client.id, writer.client.grant, error), qPrintable(error));
    QVERIFY(!confirmed(readOnly->access));
    const Tickets::Holder reader{{writer.client.id, Grant{identity, notebookId}}, true};
    const auto widened = tickets->consumeUpload(valueOf(tickets->issueUpload(reader, upload)));
    QVERIFY(widened);
    QVERIFY(!writes(widened->access));

    // A grant removal changes the epoch, so the ticket stays refused when the grant comes back.
    const auto beforeRemoval = tickets->issueUpload(writer, upload);
    QVERIFY2(credentials.setGrant(writer.client.id, std::nullopt, error), qPrintable(error));
    QVERIFY2(credentials.setGrant(writer.client.id, writer.client.grant, error), qPrintable(error));
    QVERIFY(beforeRemoval);
    QVERIFY(!tickets->consumeUpload(beforeRemoval->value));
    const auto beforeRevoke = tickets->issueUpload(writer, upload);
    QVERIFY2(credentials.revokeClient(writer.client.id, error), qPrintable(error));
    QVERIFY(beforeRevoke);
    QVERIFY(!tickets->consumeUpload(beforeRevoke->value));
    // A holder without a grant gets no ticket.
    QVERIFY(!tickets->issueDownload(Tickets::Holder{{writer.client.id, std::nullopt}, true}, download));

    // A public client's tickets end with its OAuth session: a replayed refresh token, revoke() or MCP off.
    const auto resource = listener.listeningUrl().toString(QUrl::FullyEncoded) + u"/mcp"_s;
    const auto signIn = [&] {
        const auto approved = oauth.authorize(connection, resource);
        return oauth.exchange(connection, QUrlQuery(QUrl::fromEncoded(approved.location)).queryItemValue(u"code"_s), resource, oauth.verifier);
    };
    const auto publicHolder = [&](const HttpsResponse &token) {
        const auto client = listener.mcpOAuth->authenticatedClient(bearer(token));
        return Tickets::Holder{client.value_or(FaristolClientCredentials::Client{}), false};
    };
    const auto session = signIn();
    QCOMPARE(session.status, 200);
    const auto publicReader = publicHolder(session);
    QVERIFY(publicReader.client.grant);
    const auto publicDownload = tickets->consumeDownload(valueOf(tickets->issueDownload(publicReader, download)));
    QVERIFY(publicDownload);
    QVERIFY(confirmed(publicDownload->access));
    const auto beforeReplay = tickets->issueDownload(publicReader, download);
    QCOMPARE(oauth.refresh(connection, session).status, 200);
    QCOMPARE(oauth.refresh(connection, session).status, 400);
    QVERIFY(beforeReplay);
    QVERIFY(!tickets->consumeDownload(beforeReplay->value));

    const auto secondWriter = registerWriter();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto revoked = publicHolder(signIn());
    QVERIFY(revoked.client.grant);
    const auto publicBeforeRevoke = tickets->issueDownload(revoked, download);
    const auto registeredBeforeRevoke = tickets->issueDownload(secondWriter, download);
    QVERIFY(publicBeforeRevoke && registeredBeforeRevoke);
    listener.mcpOAuth->revoke();
    QVERIFY(!tickets->consumeDownload(publicBeforeRevoke->value));
    QVERIFY(tickets->consumeDownload(registeredBeforeRevoke->value));

    const auto disabled = publicHolder(signIn());
    QVERIFY(disabled.client.grant);
    const auto publicBeforeOff = tickets->issueDownload(disabled, download);
    const auto registeredBeforeOff = tickets->issueDownload(secondWriter, download);
    QVERIFY(publicBeforeOff && registeredBeforeOff);
    listener.setMcpEnabled(false);
    listener.setMcpEnabled(true);
    QVERIFY(!tickets->consumeDownload(publicBeforeOff->value));
    QVERIFY(!tickets->consumeDownload(registeredBeforeOff->value));

    // A request with more than one ticket header is refused, and it uses up each ticket that it presents.
    const auto pairedUpload = tickets->issueUpload(secondWriter, upload);
    const auto pairedDownload = tickets->issueDownload(secondWriter, download);
    const auto otherDownload = tickets->issueDownload(secondWriter, download);
    QVERIFY(pairedUpload && pairedDownload && otherDownload);
    const QByteArray ticketLine("Faristol-Transfer-Ticket: ");
    QCOMPARE(code(rawHttps(connection,
                           "PUT /transfers/upload HTTP/1.1\r\n" + ticketLine + pairedUpload->value + "\r\n" + ticketLine + QByteArray(43, 'A')
                               + "\r\nContent-Length: 4\r\n",
                           "file")),
             u"403 invalid_ticket"_s);
    QCOMPARE(code(rawHttps(connection,
                           "GET /transfers/download HTTP/1.1\r\n" + ticketLine + pairedDownload->value + "\r\n" + ticketLine + otherDownload->value + "\r\n")),
             u"403 invalid_ticket"_s);
    QVERIFY(!tickets->consumeUpload(pairedUpload->value));
    QVERIFY(!tickets->consumeDownload(pairedDownload->value));
    QVERIFY(!tickets->consumeDownload(otherDownload->value));

    // stop() clears the store, even for a route that still holds it.
    const auto beforeStop = tickets->issueDownload(secondWriter, download);
    QVERIFY(beforeStop);
    server.stop();
    QVERIFY(!listener.transferTickets);
    QVERIFY(!tickets->consumeDownload(beforeStop->value));
}

// GET /v1/openapi.yaml serves the source-tree contract to any authenticated client, with MCP off and on. The
// client has no grant, so the route must not depend on the grant or the library state.
void FaristolApiServerTest::servedOpenApiContract()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto paths = statePaths(root);
    const auto contract = readFile(QStringLiteral(FARISTOL_OPENAPI_FILE));
    QVERIFY(!contract.isEmpty());
    const auto path = u"/v1/openapi.yaml"_s;
    SyncFolderSource source;
    LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
    QVERIFY(root.mkpath(u"library"_s));
    source.open(root.filePath(u"library"_s), false);
    QTRY_VERIFY(library.apiMetadataReady());
    const auto verifyContract = [&](FaristolHttpsListener &listener, const QString &clientName) {
        FaristolServer server(library, listener, {}, paths);
        QString error = server.start();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto connection = listener.connectionSettings();
        const auto anonymous = requestHttps(connection, path, {});
        QCOMPARE(anonymous.status, 401);
        QCOMPARE(anonymous.body.value(u"code"_s).toString(), u"invalid_token"_s);
        QCOMPARE(anonymous.wwwAuthenticate, QByteArrayLiteral("Bearer"));
        QHttpHeaders forged;
        forged.append(Header::Authorization, "Bearer " + QByteArray(64, '0'));
        QCOMPARE(requestHttps(connection, path, forged).status, 401);
        const auto registered = server.clientCredentials().createClient(clientName, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto token = requestToken(connection, registered.value(u"id"_s).toString(), registered.value(u"secret"_s).toByteArray());
        QCOMPARE(token.status, 200);
        const auto served = requestHttps(connection, path, bearer(token));
        QCOMPARE(served.status, 200);
        QCOMPARE(served.contentType, QByteArrayLiteral("application/yaml"));
        QCOMPARE(served.cacheControl, QByteArrayLiteral("no-store"));
        QVERIFY(served.payload == contract);
        // The contract has no /.well-known/ alias.
        QCOMPARE(requestHttps(connection, u"/.well-known/openapi.yaml"_s, bearer(token)).status, 404);
        server.stop();
    };
    FaristolHttpsListener defaultListener;
    verifyContract(defaultListener, u"Contract fixture without MCP"_s);
    if (QTest::currentTestFailed())
        return;
    FaristolHttpsListener mcpListener({}, [](const QHttpHeaders &) -> std::optional<FaristolClientCredentials::Client> {
        return std::nullopt;
    });
    verifyContract(mcpListener, u"Contract fixture with MCP"_s);
}

QTEST_GUILESS_MAIN(FaristolApiServerTest)
#include "faristolapiservertest.moc"
