#include "Api.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QUrlQuery>

using namespace Qt::StringLiterals;

Api::Api()
{
    network.setProxy(QNetworkProxy::NoProxy);
}
void Api::connectLibrary(QString secret, int selectedPort)
{
    token = secret.trimmed();
    port = selectedPort;
    folders.clear();
    notes.clear();
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/ping").arg(port)));
    req.setTransferTimeout(5000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    auto reply = network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() || reply->readAll().trimmed() != "JoplinClipperServer") {
            Q_EMIT failed(tr("Joplin’s Web Clipper service did not answer on this port."));
            return;
        }
        pages(true, 1);
    });
}
void Api::request(QString path, QString fields, int page, QByteArray method, QJsonObject data, Callback done)
{
    QUrl url;
    url.setScheme(u"http"_s);
    url.setHost(u"127.0.0.1"_s);
    url.setPort(port);
    url.setPath(u"/"_s + path);
    QUrlQuery query;
    query.addQueryItem(u"token"_s, token);
    if (!fields.isEmpty())
        query.addQueryItem(u"fields"_s, fields);
    if (page) {
        query.addQueryItem(u"page"_s, QString::number(page));
        query.addQueryItem(u"limit"_s, u"100"_s);
    }
    url.setQuery(query);
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    auto reply = method == "GET" ? network.get(req) : network.sendCustomRequest(req, method, QJsonDocument(data).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto doc = QJsonDocument::fromJson(reply->readAll());
        if (reply->error() || status / 100 != 2 || !doc.isObject()) {
            Q_EMIT failed(status ? tr("Joplin returned HTTP %1. Check the token and try again.").arg(status)
                                 : tr("Cannot reach Joplin. Check the Web Clipper service and port."));
            return;
        }
        done(doc.object());
    });
}
void Api::pages(bool fetchingFolders, int page)
{
    const QString fields = fetchingFolders ? u"id,parent_id,title,icon"_s : u"id,parent_id,title,updated_time,is_todo,deleted_time"_s;
    request(fetchingFolders ? u"folders"_s : u"notes"_s, fields, page, "GET", {}, [this, fetchingFolders, page](QJsonObject obj) {
        if (!obj[u"items"_s].isArray()) {
            Q_EMIT failed(tr("Unexpected response from the Joplin service."));
            return;
        }
        auto &rows = fetchingFolders ? folders : notes;
        for (auto v : obj[u"items"_s].toArray())
            if (!v.toObject()[u"deleted_time"_s].toInteger())
                rows.append(v.toObject().toVariantMap());
        if (obj[u"has_more"_s].toBool())
            pages(fetchingFolders, page + 1);
        else if (fetchingFolders)
            pages(false, 1);
        else
            Q_EMIT libraryReady(folders, notes);
    });
}
void Api::loadNote(QString id)
{
    request(u"notes/"_s + id, u""_s, 0, "GET", {}, [this](QJsonObject obj) {
        Q_EMIT noteReady(obj.toVariantMap());
    });
}
void Api::saveNote(QString id, QString folder, QString title, QString body, qint64 version)
{
    QJsonObject change{{u"title"_s, title}, {u"body"_s, body}};
    if (id.isEmpty())
        change.insert(u"parent_id"_s, folder);
    auto write = [=, this]() {
        request(id.isEmpty() ? u"notes"_s : u"notes/"_s + id, {}, 0, id.isEmpty() ? "POST" : "PUT", change, [=, this](QJsonObject obj) {
            if (obj[u"id"_s].toString().isEmpty()) {
                Q_EMIT failed(tr("Joplin did not confirm the save."));
                return;
            }
            QJsonObject result = obj;
            result[u"title"_s] = title;
            result[u"body"_s] = body;
            result[u"parent_id"_s] = folder;
            Q_EMIT saved(result.toVariantMap());
        });
    };
    if (id.isEmpty()) {
        write();
        return;
    }
    request(u"notes/"_s + id, u"id,updated_time"_s, 0, "GET", {}, [=, this](QJsonObject head) {
        if (head[u"updated_time"_s].toInteger() != version) {
            Q_EMIT failed(tr("This note changed in Joplin. Copy your draft before reopening the note."));
            return;
        }
        write();
    });
}
