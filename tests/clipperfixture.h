#pragma once

#include "FaristolClientCredentials.h"
#include "LibrarySource.h"
#include <QDateTime>
#include <QHttpServer>
#include <QHttpServerRequest>
#include <QHttpServerResponse>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTcpServer>
#include <QUrlQuery>
#include <algorithm>
#include <functional>
#include <utility>

namespace FaristolTest
{
using namespace Qt::StringLiterals;

class ClipperFixture
{
public:
    static inline const auto folderId = u"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"_s;

    bool start(FaristolClientCredentials &credentials)
    {
        seedItem(u"folders"_s, folderId, {{parentKey, QString()}, {titleKey, u"Fixture notebook"_s}});
        auto *socket = new QTcpServer(&server);
        return socket->listen(QHostAddress::LocalHost, 0) && server.bind(socket)
            && server.route(u"/oauth/token"_s,
                            Method::Post,
                            &server,
                            [&credentials](const QHttpServerRequest &request) {
                                return credentials.exchange(request, {});
                            })
            && routes();
    }

    quint16 port() const
    {
        return server.serverPorts().value(0);
    }

    void seedItem(const QString &collection, const QString &id, QJsonObject fields)
    {
        fields.insert(itemKey, id);
        items(collection).insert(id, item(std::move(fields)));
    }

    // Changes an item as another program does through Joplin, which gives it a later updated_time.
    void editItem(const QString &collection, const QString &id, const QJsonObject &fields)
    {
        auto &row = items(collection)[id];
        for (auto it = fields.constBegin(); it != fields.constEnd(); ++it)
            row.insert(it.key(), it.value());
        time = std::max(QDateTime::currentMSecsSinceEpoch(), time + 1);
        row.insert(u"updated_time"_s, time);
        if (collection == u"folders")
            row.insert(u"user_updated_time"_s, time);
    }

    QHash<QString, QJsonObject> folders;
    QHash<QString, QJsonObject> notes;
    QHash<QString, QJsonObject> resources;
    QHash<QString, QByteArray> blobs;
    bool missCreateConfirmation = false;
    bool missLinkConfirmation = false;
    bool refuseLink = false;
    QString unavailableNote;
    int posts = 0;
    int links = 0;
    int mutationRequests = 0;
    int blobReads = 0;
    int unavailableNoteReads = 0;
    // Items that the lists leave out, although a read by ID finds them.
    QSet<QString> unlisted;
    // The most items on one page of a list.
    int pageSize = 100;
    // Runs before each GET of an item or a list. A status other than 0 replaces the reply.
    std::function<int(const QUrl &)> onGet;
    // Runs once, after the next list of notes was read and before its reply goes out.
    std::function<void()> whileListing;

private:
    using HttpStatus = QHttpServerResponse::StatusCode;
    using Method = QHttpServerRequest::Method;
    static inline const auto itemKey = u"id"_s;
    static inline const auto titleKey = u"title"_s;
    static inline const auto parentKey = u"parent_id"_s;
    static inline const auto deletedKey = u"deleted_time"_s;

    QHttpServer server;
    QString missGet;
    qint64 time = 1700000000000;

    QJsonObject item(QJsonObject input)
    {
        input.insert(u"created_time"_s, ++time);
        input.insert(u"updated_time"_s, time);
        if (!input.contains(deletedKey))
            input.insert(deletedKey, 0);
        input.insert(u"encryption_applied"_s, 0);
        input.insert(u"encryption_blob_encrypted"_s, 0);
        input.insert(u"is_locked"_s, 0);
        input.insert(u"is_todo"_s, 0);
        input.insert(u"share_id"_s, QString());
        input.insert(u"markup_language"_s, 1);
        return input;
    }

    QHash<QString, QJsonObject> &items(const QString &collection)
    {
        if (collection == u"folders")
            return folders;
        return collection == u"notes" ? notes : resources;
    }

    static QJsonObject requestedFields(const QJsonObject &row, const QStringList &fields)
    {
        if (fields.isEmpty())
            return row;
        QJsonObject result;
        for (const auto &field : fields) {
            if (row.contains(field))
                result.insert(field, row.value(field));
        }
        return result;
    }

    bool routes()
    {
        return server.route(u"/ping"_s, &server, []() {
            return QByteArray("JoplinClipperServer");
        }) && server.route(u"/<arg>"_s, &server, [this](const QString &collection, const QHttpServerRequest &request) {
            auto &records = items(collection);
            if (request.method() == Method::Get) {
                QJsonArray rows;
                const QUrlQuery query(request.url());
                const bool includeDeleted = query.queryItemValue(u"include_deleted"_s) == u"1";
                const auto fields = query.queryItemValue(u"fields"_s).split(u',', Qt::SkipEmptyParts);
                for (const auto &row : std::as_const(records)) {
                    if (collection == u"notes" && (row.value(itemKey).toString() == unavailableNote || (!includeDeleted && row.value(deletedKey).toInteger())))
                        continue;
                    if (!unlisted.contains(row.value(itemKey).toString()))
                        rows.append(requestedFields(row, fields));
                }
                if (const int status = onGet ? onGet(request.url()) : 0)
                    return QHttpServerResponse(HttpStatus(status));
                // Joplin counts the pages from 1.
                const auto first = (std::max(query.queryItemValue(u"page"_s).toInt(), 1) - 1) * pageSize;
                QJsonArray page;
                for (auto at = first; at < std::min<qsizetype>(first + pageSize, rows.size()); ++at)
                    page.append(rows.at(at));
                if (collection == u"notes" && whileListing)
                    std::exchange(whileListing, {})();
                return QHttpServerResponse(QJsonObject{{u"items"_s, page}, {u"has_more"_s, first + pageSize < rows.size()}});
            }
            ++mutationRequests;
            const auto bytes = request.body();
            auto row = item(QJsonDocument::fromJson(bytes).object());
            QByteArray blob;
            if (collection == u"resources") {
                const auto begin = bytes.indexOf('{');
                const auto end = bytes.indexOf('}', begin);
                row = item(QJsonDocument::fromJson(bytes.mid(begin, end - begin + 1)).object());
                const auto dataHeader = bytes.indexOf("name=\"data\"");
                const auto data = bytes.indexOf("\r\n\r\n", dataHeader) + 4;
                const auto boundary = bytes.first(bytes.indexOf("\r\n"));
                const QByteArray blobEnd = QByteArray("\r\n") + boundary;
                blob = bytes.mid(data, bytes.indexOf(blobEnd, data) - data);
                row.insert(u"size"_s, blob.size());
                row.insert(u"mime"_s, u"text/plain"_s);
            }
            const auto itemId = row.value(itemKey).toString();
            if (!LibrarySource::validResourceId(itemId) || records.contains(itemId))
                return QHttpServerResponse(HttpStatus::Conflict);
            ++posts;
            records.insert(itemId, row);
            if (collection == u"resources")
                blobs.insert(itemId, blob);
            if (std::exchange(missCreateConfirmation, false))
                missGet = itemId;
            return QHttpServerResponse(row);
        }) && server.route(u"/<arg>/<arg>"_s, &server, [this](const QString &collection, const QString &id, const QHttpServerRequest &request) {
            if (request.method() != Method::Get)
                ++mutationRequests;
            if (request.method() == Method::Get && collection == u"notes" && id == unavailableNote) {
                ++unavailableNoteReads;
                return QHttpServerResponse(HttpStatus::ServiceUnavailable);
            }
            if (const int status = request.method() == Method::Get && onGet ? onGet(request.url()) : 0)
                return QHttpServerResponse(HttpStatus(status));
            auto &records = items(collection);
            auto found = records.find(id);
            if (found == records.end())
                return QHttpServerResponse(HttpStatus::NotFound);
            if (request.method() == Method::Put) {
                if (std::exchange(refuseLink, false))
                    return QHttpServerResponse(HttpStatus::ServiceUnavailable);
                ++links;
                editItem(collection, id, QJsonDocument::fromJson(request.body()).object());
                if (std::exchange(missLinkConfirmation, false))
                    missGet = id;
            } else if (missGet == id) {
                missGet.clear();
                return QHttpServerResponse(HttpStatus::ServiceUnavailable);
            }
            return QHttpServerResponse(requestedFields(*found, QUrlQuery(request.url()).queryItemValue(u"fields"_s).split(u',', Qt::SkipEmptyParts)));
        }) && server.route(u"/resources/<arg>/file"_s, &server, [this](const QString &id) {
            ++blobReads;
            return QHttpServerResponse("application/octet-stream", blobs.value(id));
        });
    }
};
} // namespace FaristolTest
