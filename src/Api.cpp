#include "Api.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QUrlQuery>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
const auto noteFields = u"id,parent_id,title,body,updated_time,markup_language,encryption_applied,is_locked,is_todo,deleted_time,share_id"_s;

bool validFlag(QJsonValue value)
{
    const auto flag = value.toInteger(-1);
    return flag == 0 || flag == 1;
}

bool validNoteDetails(const QJsonObject &note)
{
    const auto version = note[u"updated_time"_s].toInteger();
    return !note[u"id"_s].toString().isEmpty() && !note[u"parent_id"_s].toString().isEmpty() && note[u"title"_s].isString() && note[u"body"_s].isString()
        && version > 0 && version <= 8640000000000000LL && note[u"markup_language"_s].toInteger(-1) >= 0 && validFlag(note[u"encryption_applied"_s])
        && validFlag(note[u"is_locked"_s]) && note[u"deleted_time"_s].toInteger(-1) >= 0 && note[u"share_id"_s].isString();
}

QVariantMap noteForReader(const QJsonObject &note)
{
    const bool valid = validNoteDetails(note);
    const auto markup = note[u"markup_language"_s].toInteger();
    const bool readable = valid && note[u"is_locked"_s].toInteger() == 0 && note[u"encryption_applied"_s].toInteger() == 0 && (markup == 1 || markup == 2);
    auto result = note.toVariantMap();
    if (!readable)
        result.remove(u"body"_s);
    // The REST API exposes the share ID, but share write permissions live in Joplin's state.
    result.insert(u"editable"_s, readable && markup == 1 && note[u"deleted_time"_s].toInteger() == 0 && note[u"share_id"_s].toString().isEmpty());
    return result;
}
}

Api::Api()
{
    network.setProxy(QNetworkProxy::NoProxy);
}
void Api::connectLibrary(QString secret, int selectedPort, QString draftFolder, QString draftNote)
{
    if (!draftFolder.isEmpty() && selectedPort != credentials.port) {
        Q_EMIT failed(tr("Use the original Joplin port while this draft is open."));
        return;
    }
    auto library = std::make_shared<LibraryLoad>();
    library->credentials = {secret.trimmed(), selectedPort};
    library->draftFolder = draftFolder;
    library->draftNote = draftNote;
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/ping").arg(selectedPort)));
    req.setTransferTimeout(5000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    auto reply = network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, library]() {
        reply->deleteLater();
        if (reply->error() || reply->readAll().trimmed() != "JoplinClipperServer") {
            Q_EMIT failed(tr("Joplin’s Web Clipper service did not answer on this port."));
            return;
        }
        pages(library, true, 1);
    });
}
void Api::request(const Credentials &connection,
                  QString path,
                  QString fields,
                  int page,
                  QByteArray method,
                  QJsonObject data,
                  Callback done,
                  RequestFailure onFailure)
{
    QUrl url;
    url.setScheme(u"http"_s);
    url.setHost(u"127.0.0.1"_s);
    url.setPort(connection.port);
    url.setPath(u"/"_s + path);
    QUrlQuery query;
    query.addQueryItem(u"token"_s, connection.token);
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
    connect(reply, &QNetworkReply::finished, this, [this, reply, done, onFailure]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto doc = QJsonDocument::fromJson(reply->readAll());
        if (reply->error() || status / 100 != 2 || !doc.isObject()) {
            if (onFailure)
                onFailure(status);
            else
                requestFailed(status);
            return;
        }
        done(doc.object());
    });
}
void Api::requestFailed(int status)
{
    if (status == 401 || status == 403)
        Q_EMIT failed(tr("Joplin rejected the request. Check the authorization token and try again."));
    else if (status / 100 == 2)
        Q_EMIT failed(tr("Unexpected response from the Joplin service."));
    else if (status)
        Q_EMIT failed(tr("Joplin returned HTTP %1. Check Joplin and try again.").arg(status));
    else
        Q_EMIT failed(tr("Cannot reach Joplin. Check the Web Clipper service and port."));
}
void Api::pages(const std::shared_ptr<LibraryLoad> &library, bool fetchingFolders, int page)
{
    const QString fields = fetchingFolders ? u"id,parent_id,title,icon"_s : u"id,parent_id,title,updated_time,is_todo,deleted_time"_s;
    request(library->credentials,
            fetchingFolders ? u"folders"_s : u"notes"_s,
            fields,
            page,
            "GET",
            {},
            [this, library, fetchingFolders, page](QJsonObject obj) {
                if (!obj[u"items"_s].isArray()) {
                    Q_EMIT failed(tr("Unexpected response from the Joplin service."));
                    return;
                }
                auto &rows = fetchingFolders ? library->folders : library->notes;
                for (auto v : obj[u"items"_s].toArray())
                    if (!v.toObject()[u"deleted_time"_s].toInteger())
                        rows.append(v.toObject().toVariantMap());
                if (obj[u"has_more"_s].toBool())
                    pages(library, fetchingFolders, page + 1);
                else if (fetchingFolders)
                    pages(library, false, 1);
                else
                    activateLibrary(*library);
            });
}
void Api::activateLibrary(const LibraryLoad &library)
{
    if (!library.draftFolder.isEmpty()) {
        const bool hasFolder = std::any_of(library.folders.cbegin(), library.folders.cend(), [&library](const QVariant &row) {
            return row.toMap().value(u"id"_s).toString() == library.draftFolder;
        });
        const bool hasNote = library.draftNote.isEmpty() || std::any_of(library.notes.cbegin(), library.notes.cend(), [&library](const QVariant &row) {
                                 const auto note = row.toMap();
                                 return note.value(u"id"_s).toString() == library.draftNote && note.value(u"parent_id"_s).toString() == library.draftFolder;
                             });
        if (!hasFolder || !hasNote) {
            Q_EMIT failed(tr("The draft’s original note or notebook is missing from this Joplin library. Open the original profile in Joplin and try again."));
            return;
        }
    }
    credentials = library.credentials;
    Q_EMIT libraryReady(library.folders, library.notes);
}
void Api::loadNote(QString id)
{
    request(
        credentials,
        u"notes/"_s + id,
        noteFields,
        0,
        "GET",
        {},
        [this, id](QJsonObject note) {
            if (note[u"id"_s] != QJsonValue(id) || !validNoteDetails(note)) {
                Q_EMIT failed(tr("Joplin did not return valid details for this note."));
                return;
            }
            Q_EMIT noteReady(noteForReader(note));
        },
        [this](int status) {
            if (status == 403)
                Q_EMIT failed(tr("Joplin denied access to the note details. Open the note in Joplin or check your connection."));
            else
                requestFailed(status);
        });
}
void Api::saveNote(QString folder, QVariantMap original, QVariantMap edits)
{
    const bool creating = original.isEmpty();
    const auto connection = credentials;
    auto expected = QJsonObject::fromVariantMap(original);
    const auto id = expected[u"id"_s].toString();
    const auto version = expected[u"updated_time"_s].toInteger();
    QJsonObject change;
    for (const auto &field : {u"title"_s, u"body"_s}) {
        if (edits.contains(field)) {
            const auto value = QJsonValue::fromVariant(edits.value(field));
            change.insert(field, value);
            expected.insert(field, value);
        }
    }
    const auto title = expected.value(u"title"_s);
    const auto body = expected.value(u"body"_s);
    if ((!creating && id.isEmpty()) || change.isEmpty() || !title.isString() || !body.isString()) {
        Q_EMIT failed(tr("The draft is missing its original note or edited content."));
        return;
    }
    if (creating)
        change.insert(u"parent_id"_s, folder);
    auto matches = [=](const QJsonObject &note, const QString &expectedId) {
        const qint64 savedVersion = note[u"updated_time"_s].toInteger();
        return validNoteDetails(note) && note[u"id"_s].toString() == expectedId && note[u"parent_id"_s].toString() == folder && note[u"title"_s] == title
            && note[u"body"_s] == body && savedVersion >= version && note[u"markup_language"_s].toInteger() == 1;
    };
    auto unconfirmed = [this, creating]() {
        Q_EMIT failed(creating ? tr("Joplin did not confirm the new note. Check its notebook in Joplin before retrying to avoid a duplicate.")
                               : tr("Joplin did not confirm the save. Check the note in Joplin before retrying."));
    };
    auto confirmByReading = [this, connection, matches, unconfirmed, version](const QString &expectedId) {
        request(
            connection,
            u"notes/"_s + expectedId,
            noteFields,
            0,
            "GET",
            {},
            [this, expectedId, matches, unconfirmed, version](QJsonObject note) {
                if (matches(note, expectedId) && note[u"updated_time"_s].toInteger() > version)
                    Q_EMIT saved(noteForReader(note));
                else
                    unconfirmed();
            },
            [unconfirmed](int) {
                unconfirmed();
            });
    };
    auto write = [=, this]() {
        request(
            connection,
            creating ? u"notes"_s : u"notes/"_s + id,
            {},
            0,
            creating ? "POST" : "PUT",
            change,
            [=, this](QJsonObject note) {
                static const QRegularExpression joplinId(u"^[0-9a-fA-F]{32}$"_s);
                const QString expectedId = creating ? note[u"id"_s].toString() : id;
                if (creating && !joplinId.match(expectedId).hasMatch())
                    unconfirmed();
                else if (matches(note, expectedId))
                    Q_EMIT saved(noteForReader(note));
                else
                    confirmByReading(expectedId);
            },
            [=, this](int status) {
                if (status && status / 100 != 2 && status < 500)
                    requestFailed(status);
                else if (creating)
                    unconfirmed();
                else
                    confirmByReading(id);
            });
    };
    if (creating) {
        request(connection, u"folders/"_s + folder, u"id,deleted_time"_s, 0, "GET", {}, [this, folder, write](QJsonObject head) {
            if (folder.isEmpty() || head[u"id"_s].toString() != folder || head[u"deleted_time"_s].toInteger() != 0) {
                Q_EMIT failed(tr("The draft’s original notebook could not be verified in Joplin."));
                return;
            }
            write();
        });
        return;
    }
    request(connection, u"notes/"_s + id, u"id,parent_id,updated_time,deleted_time"_s, 0, "GET", {}, [=, this](QJsonObject head) {
        if (folder.isEmpty() || head[u"id"_s].toString() != id || head[u"parent_id"_s].toString() != folder || head[u"deleted_time"_s].toInteger() != 0) {
            Q_EMIT failed(tr("The draft’s original note could not be verified in its notebook."));
            return;
        }
        if (version <= 0 || head[u"updated_time"_s].toInteger() != version) {
            Q_EMIT failed(tr("This note changed in Joplin. Copy your draft before reopening the note."));
            return;
        }
        write();
    });
}
