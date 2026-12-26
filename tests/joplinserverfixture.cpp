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
const auto fixtureUserId = u"fixtureuser00000000000000000001"_s;
// The seeded item times: 1 November 2026, before any time the fixture gives out later.
constexpr qint64 seedTime = 1793520000000;
// The delta `type` of a deleted item. The document verifies only this value; the fixture uses
// 1 for a create and 2 for an update.
constexpr int deletedType = 3;
constexpr int createdType = 1;
constexpr int updatedType = 2;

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

QHttpServerResponse jsonResponse(const QJsonObject &body, HttpStatus status = HttpStatus::Ok)
{
    return QHttpServerResponse(body, status);
}

QHttpServerResponse errorResponse(HttpStatus status, const QString &message, const QString &code = {})
{
    QJsonObject body{{u"error"_s, message}};
    if (!code.isEmpty())
        body.insert(u"code"_s, code);
    return jsonResponse(body, status);
}

// The item's own updated_time, for a `<id>.md` item. Other items have none.
qint64 jopUpdatedTime(const QString &name, const QByteArray &content)
{
    if (!name.endsWith(u".md"_s))
        return 0;
    const auto id = name.chopped(3);
    if (!JoplinItemCodec::itemId().match(id).hasMatch())
        return 0;
    const auto item = JoplinItemCodec::parseItem(content, id);
    return item ? item->fields.value(u"updated_time"_s).toLongLong() : 0;
}

QByteArray infoJson(bool encrypted)
{
    const QJsonObject info{
        {u"version"_s, 3},
        {u"e2ee"_s, QJsonObject{{u"value"_s, encrypted}, {u"updatedTime"_s, 0}}},
        {u"activeMasterKeyId"_s, QJsonObject{{u"value"_s, QString()}, {u"updatedTime"_s, 0}}},
        {u"masterKeys"_s, QJsonArray()},
        {u"ppk"_s, QJsonObject{{u"value"_s, QJsonValue::Null}, {u"updatedTime"_s, 0}}},
        {u"appMinVersion"_s, u"3.7.0"_s},
    };
    return QJsonDocument(info).toJson(QJsonDocument::Compact);
}

QByteArray notebookContent(const QString &id, const QString &title, qint64 itemTime)
{
    const auto stamp = JoplinItemCodec::joplinTime(itemTime);
    return JoplinItemCodec::serializeItem({title,
                                           {},
                                           {u"id: "_s + id,
                                            u"created_time: "_s + stamp,
                                            u"updated_time: "_s + stamp,
                                            u"user_created_time: "_s + stamp,
                                            u"user_updated_time: "_s + stamp,
                                            u"encryption_cipher_text: "_s,
                                            u"encryption_applied: 0"_s,
                                            u"parent_id: "_s,
                                            u"is_shared: 0"_s,
                                            u"share_id: "_s,
                                            u"master_key_id: "_s,
                                            u"icon: "_s,
                                            u"user_data: "_s,
                                            u"deleted_time: 0"_s,
                                            u"type_: 2"_s}});
}
} // namespace

JoplinServerFixture::JoplinServerFixture(QObject *parent)
    : QObject(parent)
{
    seed();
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

QString JoplinServerFixture::userId() const
{
    return fixtureUserId;
}

QString JoplinServerFixture::notebookId()
{
    return u"a0000000000000000000000000000001"_s;
}

QStringList JoplinServerFixture::noteIds()
{
    return {u"b0000000000000000000000000000001"_s, u"b0000000000000000000000000000002"_s, u"b0000000000000000000000000000003"_s};
}

QString JoplinServerFixture::resourceId()
{
    return u"c0000000000000000000000000000001"_s;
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

void JoplinServerFixture::seed()
{
    store(u"info.json"_s, infoJson(false), {});
    store(notebookId() + u".md"_s, notebookContent(notebookId(), u"Server notebook"_s, seedTime), {});
    const auto notes = noteIds();
    for (qsizetype index = 0; index < notes.size(); ++index) {
        const auto number = QString::number(index + 1);
        store(notes.at(index) + u".md"_s,
              JoplinItemCodec::newNoteContent(notes.at(index), notebookId(), u"Server note "_s + number, u"Server body "_s + number, seedTime + index + 1),
              {});
    }
    const QByteArray blob("Fixture attachment text");
    store(u".resource/"_s + resourceId(), blob, {});
    store(resourceId() + u".md"_s,
          JoplinItemCodec::newResourceContent(resourceId(), u"notes.txt"_s, u"text/plain"_s, u"txt"_s, blob.size(), seedTime + 10),
          {});
}

QHttpServerResponse JoplinServerFixture::handle(const QHttpServerRequest &request)
{
    ++requests;
    if (request.headers().value("X-API-MIN-VERSION") != "2.6.0")
        ++withoutMinVersion;
    if (failuresLeft > 0) {
        --failuresLeft;
        return errorResponse(static_cast<HttpStatus>(failureStatus), u"Fixture failure"_s);
    }
    const auto path = request.url().path(QUrl::FullyDecoded);
    if (path == u"/api/sessions"_s)
        return request.method() == Method::Post ? signIn(request) : errorResponse(HttpStatus::MethodNotAllowed, u"Not allowed"_s);
    if (!sessions.contains(request.headers().value("X-API-AUTH").toByteArray()))
        return errorResponse(HttpStatus::Forbidden, u"Invalid or expired session"_s);
    if (!path.startsWith(itemsPrefix))
        return errorResponse(HttpStatus::NotFound, u"Not found"_s);

    const auto cursor = QUrlQuery(request.url()).queryItemValue(u"cursor"_s, QUrl::FullyDecoded);
    const auto rest = path.mid(itemsPrefix.size());
    if (rest == u":/delta"_s)
        return request.method() == Method::Get ? delta(cursor) : errorResponse(HttpStatus::MethodNotAllowed, u"Not allowed"_s);
    if (rest == u":/children"_s)
        return request.method() == Method::Get ? children(cursor) : errorResponse(HttpStatus::MethodNotAllowed, u"Not allowed"_s);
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
    return jsonResponse({{u"id"_s, QString::fromLatin1(id)}, {u"user_id"_s, fixtureUserId}});
}

QHttpServerResponse JoplinServerFixture::handleItem(const QHttpServerRequest &request, const QString &name, bool contentRoute)
{
    if (name.isEmpty())
        return errorResponse(HttpStatus::NotFound, u"Not found"_s);
    if (contentRoute && request.method() == Method::Put)
        return upload(request, name);
    const auto found = items.constFind(name);
    if (contentRoute && request.method() == Method::Get) {
        if (found == items.constEnd())
            return errorResponse(HttpStatus::NotFound, u"Not found"_s);
        return QHttpServerResponse("application/octet-stream", found->content);
    }
    if (!contentRoute && request.method() == Method::Get) {
        if (found == items.constEnd())
            return errorResponse(HttpStatus::NotFound, u"Not found"_s);
        return jsonResponse({{u"name"_s, name}, {u"updated_time"_s, found->updatedTime}, {u"jop_updated_time"_s, found->jopUpdatedTime}});
    }
    if (!contentRoute && request.method() == Method::Delete) {
        if (found == items.constEnd())
            return errorResponse(HttpStatus::NotFound, u"Not found"_s);
        remove(name);
        return QHttpServerResponse(HttpStatus::Ok);
    }
    return errorResponse(HttpStatus::MethodNotAllowed, u"Not allowed"_s);
}

QHttpServerResponse JoplinServerFixture::upload(const QHttpServerRequest &request, const QString &name)
{
    if (uploadRejectStatus != 0) {
        const auto status = static_cast<HttpStatus>(std::exchange(uploadRejectStatus, 0));
        return errorResponse(status, u"Upload refused"_s, std::exchange(uploadRejectCode, QString()));
    }
    if (!std::exchange(uploadIgnored, false))
        store(name, request.body(), QUrlQuery(request.url()).queryItemValue(u"share_id"_s, QUrl::FullyDecoded));
    if (const auto status = std::exchange(failureAfterUpload, 0); status != 0)
        failNextRequests(1, status);
    const auto item = items.value(name);
    return jsonResponse({{u"name"_s, name}, {u"updated_time"_s, item.updatedTime}, {u"jop_updated_time"_s, item.jopUpdatedTime}});
}

QHttpServerResponse JoplinServerFixture::delta(const QString &cursor) const
{
    const auto start = cursor.isEmpty() ? 0 : cursorIndex(cursor);
    if (start < 0)
        return errorResponse(HttpStatus::BadRequest, u"Invalid cursor"_s, u"resyncRequired"_s);
    const auto end = std::min<qsizetype>(changes.size(), start + std::max(pageSize, 1));
    QJsonArray page;
    for (auto index = start; index < end; ++index) {
        const auto &change = changes.at(index);
        page.append(QJsonObject{{u"item_name"_s, change.name},
                                {u"type"_s, change.type},
                                {u"updated_time"_s, change.updatedTime},
                                {u"jop_updated_time"_s, change.jopUpdatedTime}});
    }
    return jsonResponse({{u"items"_s, page}, {u"has_more"_s, end < changes.size()}, {u"cursor"_s, cursorAt(end)}});
}

QHttpServerResponse JoplinServerFixture::children(const QString &cursor) const
{
    auto names = items.keys();
    std::sort(names.begin(), names.end());
    const auto prefix = u"children-"_s;
    bool number = cursor.isEmpty();
    const auto start = cursor.isEmpty() ? 0 : (cursor.startsWith(prefix) ? cursor.mid(prefix.size()).toLongLong(&number) : 0);
    if (!number || start < 0 || start > names.size())
        return errorResponse(HttpStatus::BadRequest, u"Invalid cursor"_s);
    const auto end = std::min<qsizetype>(names.size(), start + std::max(pageSize, 1));
    QJsonArray page;
    for (auto index = start; index < end; ++index) {
        const auto &item = items[names.at(index)];
        page.append(QJsonObject{{u"name"_s, names.at(index)}, {u"updated_time"_s, item.updatedTime}, {u"jop_updated_time"_s, item.jopUpdatedTime}});
    }
    return jsonResponse({{u"items"_s, page}, {u"has_more"_s, end < names.size()}, {u"cursor"_s, QString(prefix + QString::number(end))}});
}

void JoplinServerFixture::store(const QString &name, const QByteArray &content, const QString &shareId)
{
    const bool existed = items.contains(name);
    auto &item = items[name];
    item.content = content;
    item.updatedTime = nextTime();
    item.jopUpdatedTime = jopUpdatedTime(name, content);
    item.shareId = shareId;
    changes.append({name, existed ? updatedType : createdType, item.updatedTime, item.jopUpdatedTime});
}

void JoplinServerFixture::remove(const QString &name)
{
    if (!items.remove(name))
        return;
    changes.append({name, deletedType, nextTime(), 0});
}

qint64 JoplinServerFixture::nextTime()
{
    time = std::max(QDateTime::currentMSecsSinceEpoch(), time + 1);
    return time;
}

QString JoplinServerFixture::cursorAt(qsizetype index) const
{
    return QString::number(cursorGeneration) + u'.' + QString::number(index);
}

// The change index of a cursor, or -1 when the cursor is not one this server gave out since the
// last invalidateCursors().
qsizetype JoplinServerFixture::cursorIndex(const QString &cursor) const
{
    const auto parts = cursor.split(u'.');
    bool generationOk = false;
    bool indexOk = false;
    if (parts.size() != 2 || parts.at(0).toInt(&generationOk) != cursorGeneration || !generationOk)
        return -1;
    const auto index = parts.at(1).toLongLong(&indexOk);
    return indexOk && index >= 0 && index <= changes.size() ? index : -1;
}

void JoplinServerFixture::editRemotely(const QString &name, const QString &content)
{
    store(name, content.toUtf8(), items.value(name).shareId);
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
    const auto share = found->shareId;
    store(name, *edited, share);
    return true;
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

void JoplinServerFixture::failNextRequests(int count, int status)
{
    failuresLeft = count;
    failureStatus = status;
}

void JoplinServerFixture::rejectNextUpload(int status, const QString &code)
{
    uploadRejectStatus = status;
    uploadRejectCode = code;
}

void JoplinServerFixture::ignoreNextUpload()
{
    uploadIgnored = true;
}

void JoplinServerFixture::failRequestAfterNextUpload(int status)
{
    failureAfterUpload = status;
}

void JoplinServerFixture::setEndToEndEncryption(bool enabled)
{
    store(u"info.json"_s, infoJson(enabled), {});
}

void JoplinServerFixture::invalidateCursors()
{
    ++cursorGeneration;
    changes.clear();
    auto names = items.keys();
    std::sort(names.begin(), names.end());
    for (const auto &name : std::as_const(names)) {
        const auto &item = items[name];
        changes.append({name, createdType, item.updatedTime, item.jopUpdatedTime});
    }
}

QString JoplinServerFixture::content(const QString &name) const
{
    return QString::fromUtf8(rawContent(name));
}

QByteArray JoplinServerFixture::rawContent(const QString &name) const
{
    return items.value(name).content;
}

bool JoplinServerFixture::hasItem(const QString &name) const
{
    return items.contains(name);
}

QString JoplinServerFixture::shareId(const QString &name) const
{
    return items.value(name).shareId;
}

double JoplinServerFixture::updatedTime(const QString &name) const
{
    return static_cast<double>(items.value(name).updatedTime);
}

QStringList JoplinServerFixture::itemNames() const
{
    auto names = items.keys();
    std::sort(names.begin(), names.end());
    return names;
}
} // namespace FaristolTest
