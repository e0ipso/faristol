#include "FolioApiHost.h"
#include "LibraryOperations.h"
#include "SyncFolderSource.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHttpHeaders>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QSettings>
#include <QSignalSpy>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

namespace
{
FolioServerPaths statePaths(const QDir &fixture)
{
    return {fixture.filePath(u"api/clients.json"_s), fixture.filePath(u"api/certificate.pem"_s), fixture.filePath(u"api/private-key.pem"_s)};
}

bool selectFixtureLibrary(const QDir &fixture, SyncFolderSource &source, LibraryOperations &library, FolioApiHost &host)
{
    if (!fixture.mkpath(u"library"_s))
        return false;
    source.open(fixture.filePath(u"library"_s), false);
    return QTest::qWaitFor([&library] {
               return library.apiMetadataReady();
           })
        && host.selectCurrentLibrary();
}

QJsonObject connectionSettings(FolioApiHost &host)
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
};

HttpsResponse requestHttps(const QJsonObject &connection, const QString &path, const QHttpHeaders &headers, const QByteArray &form = {})
{
    QUrl url(connection.value(u"url"_s).toString());
    const auto trust = exportedCertificate(connection);
    if (url.scheme() != u"https"_s || trust.isNull())
        return {};
    url.setPath(path);
    auto request = httpsRequest(url, trust);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeaders(headers);

    QNetworkAccessManager client;
    client.setProxy(QNetworkProxy::NoProxy);
    auto *reply = form.isEmpty() ? client.get(request) : client.post(request, form);
    QSignalSpy sslErrors(reply, &QNetworkReply::sslErrors);
    const bool finished = QTest::qWaitFor([reply] {
        return reply->isFinished();
    });
    if (!finished || !sslErrors.isEmpty() || reply->sslConfiguration().peerCertificate() != trust)
        return {};
    return {reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
            QJsonDocument::fromJson(reply->readAll()).object(),
            reply->rawHeader("Cache-Control"),
            reply->rawHeader("Retry-After")};
}

HttpsResponse requestToken(const QJsonObject &connection, const QString &id, const QByteArray &secret)
{
    const QByteArray credentials = id.toLatin1() + ':' + secret;
    QHttpHeaders headers;
    headers.append(QHttpHeaders::WellKnownHeader::Authorization, "Basic " + credentials.toBase64());
    headers.append(QHttpHeaders::WellKnownHeader::ContentType, "application/x-www-form-urlencoded");
    return requestHttps(connection, u"/oauth/token"_s, headers, QByteArrayLiteral("grant_type=client_credentials&scope=library%3Aread"));
}

QHttpHeaders bearer(const HttpsResponse &response)
{
    QHttpHeaders headers;
    headers.append(QHttpHeaders::WellKnownHeader::Authorization, u"Bearer "_s + response.body.value(u"access_token"_s).toString());
    return headers;
}

FolioClientCredentials::Clock::time_point credentialTime;
} // namespace

class FolioApiServerTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void persistentIdentityAndCertificateRefresh();
    void addressChangeAndInjectedIdentity_data();
    void addressChangeAndInjectedIdentity();
    void unavailableIdentity();
    void scopedCredentialLifecycle();
    void grantsStayWithSelectedLibrary();
};

void FolioApiServerTest::persistentIdentityAndCertificateRefresh()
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
        FolioApiHost server(library, paths, settings);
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
        const QStringList commonName{u"Joplin Folio 127.0.0.1"_s};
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
        FolioApiHost server(library, paths, settings);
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

void FolioApiServerTest::addressChangeAndInjectedIdentity_data()
{
    QTest::addColumn<QString>("address");
    QTest::newRow("IPv4") << u"127.0.0.2"_s;
    QTest::newRow("IPv6") << u"::1"_s;
}

void FolioApiServerTest::addressChangeAndInjectedIdentity()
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
    const auto paths = statePaths(root);
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(root.filePath(u"settings.ini"_s), QSettings::IniFormat);
        FolioApiHost server(library, paths, settings);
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
        FolioHttpsListener listener;
        FolioServer injected(library, listener, {}, {});
        const auto mismatch = injected.start({QHostAddress::LocalHost, 0, tls});
        QVERIFY(mismatch.contains(u"matching private key"_s));
        QVERIFY(listener.connectionSettings().isEmpty());
        QCOMPARE(injected.start({QHostAddress(address), 0, tls}), QString());
        verifyHttps(listener.connectionSettings(), exportedCertificate(changed));
    }
    QVERIFY(fixture.remove());
}

void FolioApiServerTest::unavailableIdentity()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    const auto paths = statePaths(root);
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(root.filePath(u"settings.ini"_s), QSettings::IniFormat);
        FolioApiHost server(library, paths, settings);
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

void FolioApiServerTest::scopedCredentialLifecycle()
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
            FolioHttpsListener listener;
            FolioServer server(library, listener, {}, paths);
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
            const auto token = issued.body.value(u"access_token"_s).toString().toLatin1();
            QVERIFY(!token.isEmpty());
            const auto registry = readFile(paths.credentials);
            QVERIFY(!registry.isEmpty());
            QVERIFY(!registry.contains(secret));
            QVERIFY(!registry.contains(token));
            QCOMPARE(credentials.authenticateBearer(bearer(issued)), id);

            server.stop();
            error = server.start();
            QVERIFY2(error.isEmpty(), qPrintable(error));
            QVERIFY(credentials.authenticateBearer(bearer(issued)).isEmpty());
        }

        credentialTime = {};
        FolioClientCredentials credentials(paths.credentials, [] {
            return credentialTime;
        });
        const QVariantList expectedClients{QVariantMap{{u"id"_s, id}, {u"name"_s, name}}};
        const auto clients = credentials.clients(error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(clients == expectedClients);
        FolioHttpsListener listener;
        error = listener.start(library, credentials, {}, paths);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const QLoggingCategory httpLogs("qt.httpserver.http1handler");
        QVERIFY(!httpLogs.isDebugEnabled());
        const auto connection = listener.connectionSettings();
        const auto issued = requestToken(connection, id, secret);
        QCOMPARE(issued.status, 200);
        QCOMPARE(credentials.authenticateBearer(bearer(issued)), id);
        credentialTime += 899s;
        QCOMPARE(credentials.authenticateBearer(bearer(issued)), id);
        const auto notebooksPath = u"/v1/notebooks"_s;
        QCOMPARE(requestHttps(connection, notebooksPath, bearer(issued)).status, 200);
        credentialTime += 1s;
        const auto expired = requestHttps(connection, notebooksPath, bearer(issued));
        QCOMPARE(expired.status, 401);
        QCOMPARE(expired.body.value(u"code"_s).toString(), u"invalid_token"_s);
        QVERIFY(credentials.authenticateBearer(bearer(issued)).isEmpty());

        const auto renewed = requestToken(connection, id, secret);
        QCOMPARE(renewed.status, 200);
        QCOMPARE(credentials.authenticateBearer(bearer(renewed)), id);
        const auto rotated = credentials.rotateClient(id, error).value(u"secret"_s).toByteArray();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(!rotated.isEmpty());
        QVERIFY(rotated != secret);
        QVERIFY(credentials.authenticateBearer(bearer(renewed)).isEmpty());
        const auto rejected = requestToken(connection, id, secret);
        QCOMPARE(rejected.status, 401);
        const QJsonObject invalidClient{{u"error"_s, u"invalid_client"_s}};
        QVERIFY(rejected.body == invalidClient);
        const auto replacement = requestToken(connection, id, rotated);
        QCOMPARE(replacement.status, 200);
        QCOMPARE(credentials.authenticateBearer(bearer(replacement)), id);
        QVERIFY2(credentials.revokeClient(id, error), qPrintable(error));
        QVERIFY(credentials.authenticateBearer(bearer(replacement)).isEmpty());
        QCOMPARE(requestToken(connection, id, rotated).status, 401);

        const auto throttledClient = credentials.createClient(u"Throttle fixture"_s, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto throttledId = throttledClient.value(u"id"_s).toString();
        const auto throttleSecret = throttledClient.value(u"secret"_s).toByteArray();
        credentialTime += 60s;
        for (int i = 0; i < 10; ++i)
            QCOMPARE(requestToken(connection, throttledId, throttleSecret).status, 200);
        const auto throttled = requestToken(connection, throttledId, throttleSecret);
        QCOMPARE(throttled.status, 429);
        QCOMPARE(throttled.retryAfter, QByteArrayLiteral("60"));
        credentialTime += 60s;
        QCOMPARE(requestToken(connection, throttledId, throttleSecret).status, 200);
        listener.stop();
    }
    QVERIFY(fixture.remove());
}

void FolioApiServerTest::grantsStayWithSelectedLibrary()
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
        FolioApiHost server(library, statePaths(root), settings);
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

QTEST_GUILESS_MAIN(FolioApiServerTest)
#include "folioapiservertest.moc"
