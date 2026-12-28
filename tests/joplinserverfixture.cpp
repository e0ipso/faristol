#include "joplinserverfixture.h"

#include "JoplinItemCodec.h"

#include <QDateTime>
#include <QHttpServer>
#include <QHttpServerRequest>
#include <QHttpServerResponder>
#include <QHttpServerResponse>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>
#include <QUuid>
#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace FaristolTest
{
namespace
{
using HttpStatus = QHttpServerResponse::StatusCode;
using Method = QHttpServerRequest::Method;

const auto itemsPrefix = u"/api/items/root:/"_s;
// The seeded item times: 1 November 2026, before any time the fixture gives out later.
constexpr qint64 seedTime = 1793520000000;
// The delta `type` of a deleted item. The document verifies only this value; the fixture uses
// 1 for a create and 2 for an update.
constexpr int deletedType = 3;

// Keeps every accepted socket, so going offline can close open keep-alive connections too.
class TrackingTcpServer : public QTcpServer
{
public:
    using QTcpServer::QTcpServer;

    void abortConnections()
    {
        for (const auto &socket : std::as_const(sockets)) {
            if (socket)
                socket->abort();
        }
        sockets.clear();
    }

protected:
    void incomingConnection(qintptr descriptor) override
    {
        auto *socket = new QTcpSocket(this);
        if (!socket->setSocketDescriptor(descriptor)) {
            delete socket;
            return;
        }
        sockets.append(socket);
        addPendingConnection(socket);
    }

private:
    QList<QPointer<QTcpSocket>> sockets;
};

QHttpServerResponse errorResponse(HttpStatus status, const QString &message, const QString &code = {})
{
    QJsonObject body{{u"error"_s, message}};
    if (!code.isEmpty())
        body.insert(u"code"_s, code);
    return QHttpServerResponse(body, status);
}

// The item's own updated_time, for a `<id>.md` item. Other items have none.
qint64 jopUpdatedTime(const QString &name, const QByteArray &content)
{
    const auto id = name.chopped(3);
    if (!name.endsWith(u".md"_s) || !JoplinItemCodec::itemId().match(id).hasMatch())
        return 0;
    const auto item = JoplinItemCodec::parseItem(content, id);
    return item ? item->fields.value(u"updated_time"_s).toLongLong() : 0;
}
} // namespace

JoplinServerFixture::JoplinServerFixture(QObject *parent)
    : QObject(parent)
{
    store(
        u"info.json"_s,
        R"({"version":3,"e2ee":{"value":false,"updatedTime":0},"activeMasterKeyId":{"value":"","updatedTime":0},"masterKeys":[],"ppk":{"value":null,"updatedTime":0},"appMinVersion":"3.7.0"})");
    store(notebookId() + u".md"_s, JoplinItemCodec::newFolderContent(notebookId(), {}, u"Server notebook"_s, seedTime, {}));
    const auto notes = noteIds();
    for (qsizetype index = 0; index < notes.size(); ++index) {
        const auto number = QString::number(index + 1);
        store(notes.at(index) + u".md"_s,
              JoplinItemCodec::newNoteContent(notes.at(index), notebookId(), u"Server note "_s + number, u"Server body "_s + number, seedTime + index + 1, {}));
    }
}

JoplinServerFixture::~JoplinServerFixture() = default;

bool JoplinServerFixture::start()
{
    server = std::make_unique<QHttpServer>();
    auto *tracking = new TrackingTcpServer(server.get());
    listener = tracking;
    if (!tracking->listen(QHostAddress::LocalHost, 0) || !server->bind(tracking))
        return false;
    port = tracking->serverPort();
    isOnline = true;
    // No route is registered, so every request reaches this handler: item names contain `/`
    // and `:`, which route patterns do not match.
    server->setMissingHandler(this, [this](const QHttpServerRequest &request, QHttpServerResponder &responder) {
        responder.sendResponse(handle(request));
    });
    return true;
}

QUrl JoplinServerFixture::url() const
{
    return QUrl(u"http://127.0.0.1:"_s + QString::number(port));
}

QString JoplinServerFixture::notebookId()
{
    return u"a0000000000000000000000000000001"_s;
}

QStringList JoplinServerFixture::noteIds()
{
    return {u"b0000000000000000000000000000001"_s, u"b0000000000000000000000000000002"_s, u"b0000000000000000000000000000003"_s};
}

bool JoplinServerFixture::online() const
{
    return isOnline;
}

int JoplinServerFixture::requestCount() const
{
    return requests;
}

int JoplinServerFixture::signInCount() const
{
    return signIns;
}

int JoplinServerFixture::requestsWithoutMinVersion() const
{
    return withoutMinVersion;
}

QHttpServerResponse JoplinServerFixture::handle(const QHttpServerRequest &request)
{
    ++requests;
    if (request.headers().value("X-API-MIN-VERSION") != "2.6.0")
        ++withoutMinVersion;
    const auto path = request.url().path(QUrl::FullyDecoded);
    qWarning().noquote() << "DIAG" << request.method() << request.url().toString(QUrl::FullyEncoded) << "query:" << request.url().query()
                         << "q:" << request.query().toString();
    if (path == u"/api/sessions"_s && request.method() == Method::Post)
        return signIn(request);
    if (!sessions.contains(request.headers().value("X-API-AUTH").toByteArray()))
        return errorResponse(HttpStatus::Forbidden, u"Invalid or expired session"_s);
    if (request.method() == Method::Get && std::exchange(failNextRead, false))
        return errorResponse(HttpStatus::ServiceUnavailable, u"Unavailable"_s);
    const auto rest = path.startsWith(itemsPrefix) ? path.mid(itemsPrefix.size()) : QString();
    if (rest == u":/delta"_s && request.method() == Method::Get)
        return delta(QUrlQuery(request.url()).queryItemValue(u"cursor"_s, QUrl::FullyDecoded));
    const auto contentSuffix = u":/content"_s;
    if (rest.endsWith(contentSuffix))
        return handleItem(request, rest.chopped(contentSuffix.size()), true);
    if (rest.endsWith(u':'))
        return handleItem(request, rest.chopped(1), false);
    return errorResponse(HttpStatus::NotFound, u"Not found"_s);
}

QHttpServerResponse JoplinServerFixture::signIn(const QHttpServerRequest &request)
{
    const auto body = QJsonDocument::fromJson(request.body()).object();
    if (body.value(u"email"_s).toString() != email || body.value(u"password"_s).toString() != password)
        return errorResponse(HttpStatus::Forbidden, u"Invalid username or password"_s);
    ++signIns;
    const auto id = QUuid::createUuid().toByteArray(QUuid::Id128);
    sessions.insert(id);
    return QHttpServerResponse(QJsonObject{{u"id"_s, QString::fromLatin1(id)}});
}

// GET and PUT on the content route, DELETE on the item route.
QHttpServerResponse JoplinServerFixture::handleItem(const QHttpServerRequest &request, const QString &name, bool contentRoute)
{
    if (contentRoute && request.method() == Method::Put) {
        uploadQueries.insert(name, request.url().query());
        store(name, request.body());
        failNextRead = std::exchange(failReadAfterUpload, false);
        const auto &item = items[name];
        return QHttpServerResponse(QJsonObject{{u"name"_s, name}, {u"updated_time"_s, item.updatedTime}, {u"jop_updated_time"_s, item.jopUpdatedTime}});
    }
    const auto found = items.constFind(name);
    if (request.method() != (contentRoute ? Method::Get : Method::Delete))
        return errorResponse(HttpStatus::MethodNotAllowed, u"Not allowed"_s);
    if (found == items.constEnd())
        return errorResponse(HttpStatus::NotFound, u"Not found"_s);
    if (contentRoute)
        return QHttpServerResponse("application/octet-stream", found->content);
    remove(name);
    return QHttpServerResponse(HttpStatus::Ok);
}

QHttpServerResponse JoplinServerFixture::delta(const QString &cursor) const
{
    bool known = cursor.isEmpty();
    const auto start = known ? 0 : cursor.toLongLong(&known);
    if (!known || start < 0 || start > changes.size())
        return errorResponse(HttpStatus::BadRequest, u"Invalid cursor"_s, u"resyncRequired"_s);
    const auto end = std::min<qsizetype>(changes.size(), start + pageSize);
    QJsonArray page;
    for (auto index = start; index < end; ++index) {
        const auto &change = changes.at(index);
        page.append(QJsonObject{{u"item_name"_s, change.name},
                                {u"type"_s, change.type},
                                {u"updated_time"_s, change.updatedTime},
                                {u"jop_updated_time"_s, change.jopUpdatedTime}});
    }
    return QHttpServerResponse(QJsonObject{{u"items"_s, page}, {u"has_more"_s, end < changes.size()}, {u"cursor"_s, QString::number(end)}});
}

void JoplinServerFixture::store(const QString &name, const QByteArray &content)
{
    const bool existed = items.contains(name);
    time = std::max(QDateTime::currentMSecsSinceEpoch(), time + 1);
    items[name] = {content, time, jopUpdatedTime(name, content)};
    changes.append({name, existed ? 2 : 1, time, items[name].jopUpdatedTime});
}

void JoplinServerFixture::remove(const QString &name)
{
    if (!items.remove(name))
        return;
    time = std::max(QDateTime::currentMSecsSinceEpoch(), time + 1);
    changes.append({name, deletedType, time, 0});
}

bool JoplinServerFixture::editNoteRemotely(const QString &noteId, const QString &title, const QString &body)
{
    const auto name = noteId + u".md"_s;
    const auto found = items.constFind(name);
    if (found == items.constEnd())
        return false;
    const auto edited = JoplinItemCodec::editedNoteContent(found->content, title, body, QDateTime::currentMSecsSinceEpoch());
    if (!edited)
        return false;
    store(name, *edited);
    return true;
}

void JoplinServerFixture::editRemotely(const QString &name, const QString &content)
{
    store(name, content.toUtf8());
}

void JoplinServerFixture::failReadAfterNextUpload()
{
    failReadAfterUpload = true;
}

void JoplinServerFixture::deleteRemotely(const QString &name)
{
    remove(name);
}

void JoplinServerFixture::expireSession()
{
    sessions.clear();
}

void JoplinServerFixture::setOnline(bool value)
{
    if (!listener || value == isOnline)
        return;
    if (!value) {
        listener->close();
        static_cast<TrackingTcpServer *>(listener)->abortConnections();
        isOnline = false;
        return;
    }
    isOnline = listener->listen(QHostAddress::LocalHost, port);
    if (!isOnline)
        qWarning("The fake Joplin Server could not listen again on its port");
}

QString JoplinServerFixture::content(const QString &name) const
{
    return QString::fromUtf8(items.value(name).content);
}

QString JoplinServerFixture::uploadQuery(const QString &name) const
{
    return uploadQueries.value(name);
}
} // namespace FaristolTest
