#include "joplinserverfixture.h"
#include "JoplinItemCodec.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QTest>
#include <QUrlQuery>
#include <memory>

using namespace Qt::StringLiterals;
using FaristolTest::JoplinServerFixture;

// A smoke test of the fake Joplin Server: it talks the calls of docs/research/joplin-server-sync.md
// as a client would, so the server source tests can rely on the fixture.
class JoplinServerFixtureTest : public QObject
{
    Q_OBJECT

    struct Reply {
        int status = 0;
        QNetworkReply::NetworkError error = QNetworkReply::NoError;
        QByteArray body;
        QJsonObject json() const
        {
            return QJsonDocument::fromJson(body).object();
        }
    };

    QNetworkAccessManager network;

    Reply send(JoplinServerFixture &server,
               const QByteArray &method,
               const QString &path,
               const QByteArray &session = {},
               const QByteArray &body = {},
               const QByteArray &type = {})
    {
        QNetworkRequest request(QUrl(server.url().toString() + u'/' + path));
        request.setRawHeader("X-API-MIN-VERSION", "2.6.0");
        if (!session.isEmpty())
            request.setRawHeader("X-API-AUTH", session);
        if (!type.isEmpty())
            request.setHeader(QNetworkRequest::ContentTypeHeader, type);
        std::unique_ptr<QNetworkReply> reply(network.sendCustomRequest(request, method, body));
        QSignalSpy finished(reply.get(), &QNetworkReply::finished);
        if (!reply->isFinished() && !finished.wait(5000))
            return {};
        return {reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->error(), reply->readAll()};
    }

    QByteArray signIn(JoplinServerFixture &server)
    {
        const auto body = QJsonDocument(QJsonObject{{u"email"_s, u"reader@faristol.test"_s}, {u"password"_s, u"fixture-password"_s}}).toJson();
        const auto reply = send(server, "POST", u"api/sessions"_s, {}, body, "application/json");
        return reply.status == 200 ? reply.json().value(u"id"_s).toString().toUtf8() : QByteArray();
    }

private Q_SLOTS:
    void signsInAndWalksTheDelta()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        QCOMPARE(server.url().host(), u"127.0.0.1"_s);

        const auto wrong = QJsonDocument(QJsonObject{{u"email"_s, u"reader@faristol.test"_s}, {u"password"_s, u"wrong"_s}}).toJson();
        const auto refused = send(server, "POST", u"api/sessions"_s, {}, wrong, "application/json");
        QCOMPARE(refused.status, 403);
        QVERIFY(refused.json().contains(u"error"_s));
        QCOMPARE(send(server, "GET", u"api/items/root:/:/delta"_s).status, 403);

        const auto session = signIn(server);
        QVERIFY(!session.isEmpty());
        QCOMPARE(server.signInCount(), 1);

        QStringList names;
        QString cursor;
        int pages = 0;
        for (bool more = true; more; ++pages) {
            const auto query = cursor.isEmpty() ? QString() : u"?cursor="_s + QString::fromUtf8(QUrl::toPercentEncoding(cursor));
            const auto page = send(server, "GET", u"api/items/root:/:/delta"_s + query, session);
            QCOMPARE(page.status, 200);
            const auto json = page.json();
            for (const auto &item : json.value(u"items"_s).toArray())
                names.append(item.toObject().value(u"item_name"_s).toString());
            more = json.value(u"has_more"_s).toBool();
            cursor = json.value(u"cursor"_s).toString();
            QVERIFY(pages < 20);
        }
        QVERIFY(pages > 1);
        names.sort();
        QCOMPARE(names, server.itemNames());
        QVERIFY(names.contains(u".resource/"_s + JoplinServerFixture::resourceId()));

        const auto stale = send(server, "GET", u"api/items/root:/:/delta?cursor=unknown"_s, session);
        QCOMPARE(stale.json().value(u"code"_s).toString(), u"resyncRequired"_s);
        QCOMPARE(server.requestsWithoutMinVersion(), 0);
    }

    void readsAndWritesItems()
    {
        JoplinServerFixture server;
        QVERIFY(server.start());
        const auto session = signIn(server);
        const auto id = JoplinServerFixture::noteIds().constFirst();
        const auto name = id + u".md"_s;

        const auto read = send(server, "GET", u"api/items/root:/"_s + name + u":/content"_s, session);
        QCOMPARE(read.status, 200);
        QCOMPARE(read.body, server.rawContent(name));
        QVERIFY(JoplinItemCodec::parseItem(read.body, id));
        const auto blob = send(server, "GET", u"api/items/root:/.resource/"_s + JoplinServerFixture::resourceId() + u":/content"_s, session);
        QCOMPARE(blob.body, QByteArray("Fixture attachment text"));
        QCOMPARE(send(server, "GET", u"api/items/root:/"_s + QString(32, u'f') + u".md:"_s, session).status, 404);

        constexpr qint64 editTime = 1795000000000;
        const auto edited = JoplinItemCodec::editedNoteContent(read.body, u"Saved title"_s, u"Saved body"_s, editTime);
        QVERIFY(edited);
        const auto put = send(server, "PUT", u"api/items/root:/"_s + name + u":/content?share_id=share1"_s, session, *edited, "application/octet-stream");
        QCOMPARE(put.status, 200);
        QCOMPARE(server.rawContent(name), *edited);
        QCOMPARE(server.shareId(name), u"share1"_s);
        const auto metadata = send(server, "GET", u"api/items/root:/"_s + name + u":"_s, session).json();
        QCOMPARE(metadata.value(u"jop_updated_time"_s).toInteger(), editTime);

        server.expireSession();
        QCOMPARE(send(server, "GET", u"api/items/root:/"_s + name + u":/content"_s, session).status, 403);

        server.setOnline(false);
        QVERIFY(send(server, "POST", u"api/sessions"_s).error != QNetworkReply::NoError);
        server.setOnline(true);
        QVERIFY(!signIn(server).isEmpty());
    }
};

QTEST_GUILESS_MAIN(JoplinServerFixtureTest)
#include "joplinserverfixturetest.moc"
