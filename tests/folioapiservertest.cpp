#include "FolioApiHost.h"
#include "LibraryOperations.h"
#include "SyncFolderSource.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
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

QJsonObject connectionSettings(FolioApiHost &host)
{
    return QJsonDocument::fromJson(host.exportConnectionSettings().toUtf8()).object();
}

QSslCertificate exportedCertificate(const QJsonObject &connection)
{
    return QSslCertificate(connection.value(u"certificate"_s).toString().toLatin1());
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
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setCaCertificates({trust});
    tls.setPeerVerifyMode(QSslSocket::VerifyPeer);

    QNetworkRequest request(url);
    request.setSslConfiguration(tls);
    QNetworkAccessManager client;
    client.setProxy(QNetworkProxy::NoProxy);
    const auto *response = client.get(request);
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
} // namespace

class FolioApiServerTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void persistentIdentityAndCertificateRefresh();
    void addressChangeAndInjectedIdentity_data();
    void addressChangeAndInjectedIdentity();
    void unavailableIdentity();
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
        QVERIFY2(server.start(u"127.0.0.1"_s, 0), qPrintable(server.errorString()));
        const auto original = connectionSettings(server);
        QVERIFY2(server.start(address, 0), qPrintable(server.errorString()));
        QVERIFY(server.refreshMessage().contains(u"URL and certificate changed"_s));
        const auto changed = connectionSettings(server);
        QCOMPARE(QUrl(changed.value(u"url"_s).toString()).host(), address);
        QVERIFY(exportedCertificate(changed) != exportedCertificate(original));
        verifyHttps(changed, exportedCertificate(changed));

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

QTEST_GUILESS_MAIN(FolioApiServerTest)
#include "folioapiservertest.moc"
