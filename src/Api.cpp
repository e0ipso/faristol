#include "Api.h"
#include <QCryptographicHash>
#include <QDir>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
const auto noteFields = u"id,parent_id,title,body,created_time,updated_time,markup_language,encryption_applied,is_locked,is_todo,deleted_time,share_id"_s;
// The notebook and note sort orders need the times of every listed notebook and note (JOPL-0156).
const auto notebookFields = u"id,parent_id,title,icon,created_time,updated_time,encryption_applied,share_id,deleted_time"_s;
const QString notebookWriteFields = notebookFields + u",user_created_time,user_updated_time,is_shared,master_key_id,user_data"_s;
const auto notebookTreeFields = u"id,parent_id,title,deleted_time,encryption_applied,is_shared,share_id"_s;
const auto notebookTreeNoteFields = u"id,parent_id,deleted_time,encryption_applied,is_locked,is_shared,share_id"_s;
const QStringList noteListFields{u"id"_s,
                                 u"parent_id"_s,
                                 u"title"_s,
                                 u"created_time"_s,
                                 u"updated_time"_s,
                                 u"is_todo"_s,
                                 u"deleted_time"_s,
                                 u"encryption_applied"_s,
                                 u"is_locked"_s,
                                 u"share_id"_s};
// A /search result needs its body only for the excerpt (JOPL-0213).
const auto searchFields = u"id,parent_id,title,body,markup_language,encryption_applied,is_locked,deleted_time"_s;
// The requests of a listing or a sync that run at once, which leaves room for opening notes and
// searching.
constexpr int backgroundRequests = 2;
// Joplin returns at most 100 rows per page; a search page is the window's page of results.
constexpr int searchPageSize = 50;

bool validFlag(QJsonValue value)
{
    const auto flag = value.toInteger(-1);
    return flag == 0 || flag == 1;
}

bool validNoteDetails(const QJsonObject &note, bool allowMissingParent = false)
{
    const auto version = note[u"updated_time"_s].toInteger();
    return !note[u"id"_s].toString().isEmpty() && (allowMissingParent ? note[u"parent_id"_s].isString() : !note[u"parent_id"_s].toString().isEmpty())
        && note[u"title"_s].isString() && note[u"body"_s].isString() && version > 0 && version <= 8640000000000000LL
        && note[u"markup_language"_s].toInteger(-1) >= 0 && validFlag(note[u"encryption_applied"_s]) && validFlag(note[u"is_locked"_s])
        && note[u"deleted_time"_s].toInteger(-1) >= 0 && note[u"share_id"_s].isString();
}

bool matchesSavedNote(const QJsonObject &note, const QJsonObject &expected)
{
    return validNoteDetails(note) && note[u"id"_s] == expected[u"id"_s] && note[u"parent_id"_s] == expected[u"parent_id"_s]
        && note[u"title"_s] == expected[u"title"_s] && note[u"body"_s] == expected[u"body"_s]
        && note[u"updated_time"_s].toInteger() >= expected[u"updated_time"_s].toInteger() && note[u"markup_language"_s].toInteger() == 1
        && note[u"encryption_applied"_s].toInteger() == 0 && note[u"is_locked"_s].toInteger() == 0 && note[u"deleted_time"_s].toInteger() == 0
        && note[u"share_id"_s].toString().isEmpty();
}

QVariantMap noteForReader(const QJsonObject &note, bool allowMissingParent = false)
{
    const bool valid = validNoteDetails(note, allowMissingParent);
    const auto markup = note[u"markup_language"_s].toInteger();
    const bool locked = note[u"is_locked"_s].toInteger() != 0 || note[u"encryption_applied"_s].toInteger() != 0;
    const bool readable = valid && !locked && (markup == 1 || markup == 2);
    auto result = note.toVariantMap();
    if (!readable)
        result.remove(u"body"_s);
    // The REST API exposes the share ID, but share write permissions live in Joplin's state.
    const auto reason =
        LibrarySource::readOnlyReason(locked, valid ? markup : -1, note[u"deleted_time"_s].toInteger() != 0, !note[u"share_id"_s].toString().isEmpty());
    result.insert(u"editable"_s, reason.isEmpty());
    result.insert(u"read_only_reason"_s, reason);
    return result;
}

// Whether a row from the service must replace the shown one: a field that the service sent differs,
// and the row is not older. A shown row can have more fields, as after a save.
bool replacesRow(const QVariantMap &found, const QVariantMap &shown)
{
    const auto version = u"updated_time"_s;
    return found.value(version).toLongLong() >= shown.value(version).toLongLong()
        && std::any_of(found.constKeyValueBegin(), found.constKeyValueEnd(), [&shown](const auto &field) {
               return shown.value(field.first) != field.second;
           });
}

QHttpMultiPart *
resourceForm(const QByteArray &data, const QString &title, const QString &mime, const QString &extension, const QString &id = {}, QIODevice *stream = nullptr)
{
    auto *form = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    auto metadata = QJsonObject{{u"title"_s, title}};
    if (!id.isEmpty())
        metadata.insert(u"id"_s, id);
    QHttpPart props;
    props.setHeader(QNetworkRequest::ContentDispositionHeader, u"form-data; name=\"props\""_s);
    props.setBody(QJsonDocument(metadata).toJson(QJsonDocument::Compact));
    form->append(props);
    QHttpPart content;
    // The Data API takes the file extension from this name and the title from the props.
    static const QRegularExpression asciiExtension(u"^[A-Za-z0-9]{1,16}$"_s);
    const auto name = asciiExtension.match(extension).hasMatch() ? u"attachment."_s + extension : u"attachment"_s;
    content.setHeader(QNetworkRequest::ContentDispositionHeader, QString(u"form-data; name=\"data\"; filename=\""_s + name + u'"'));
    content.setHeader(QNetworkRequest::ContentTypeHeader, mime.isEmpty() ? u"application/octet-stream"_s : mime);
    if (stream) {
        stream->setParent(form);
        content.setBodyDevice(stream);
    } else {
        content.setBody(data);
    }
    form->append(content);
    return form;
}
}

void Api::LibrarySync::add(bool notebook, const QVariantMap &row)
{
    const auto id = row.value(u"id"_s).toString();
    found.insert(id);
    // A row that is on two pages changed page in between, so the later one is newer.
    if (replacesRow(row, start.value(id)))
        (notebook ? folders : notes).insert(id, row);
}

Api::Api()
{
    network.setProxy(QNetworkProxy::NoProxy);
}
void Api::connectLibrary(QString secret, int selectedPort, QString draftFolder, QString draftNote)
{
    // The dialog checks these too, but other callers reach the network only through here.
    if (selectedPort < 1 || selectedPort > 65535) {
        Q_EMIT failed(tr("Enter a Joplin port from 1 to 65535."));
        return;
    }
    secret = secret.trimmed();
    if (secret.isEmpty()) {
        Q_EMIT failed(tr("Enter the Web Clipper authorization token."));
        return;
    }
    if (!draftFolder.isEmpty() && selectedPort != credentials.port) {
        Q_EMIT failed(tr("Use the original Joplin port while this draft is open."));
        return;
    }
    auto library = std::make_shared<LibraryLoad>();
    library->credentials = {secret, selectedPort};
    library->draftFolder = draftFolder;
    library->draftNote = draftNote;
    connectingLibrary = library;
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/ping").arg(selectedPort)));
    req.setTransferTimeout(5000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    auto reply = network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, library]() {
        reply->deleteLater();
        if (connectingLibrary != library)
            return;
        if (reply->error() || reply->readAll().trimmed() != "JoplinClipperServer") {
            connectingLibrary.reset();
            Q_EMIT failed(tr("Joplin’s Web Clipper service did not answer on this port."));
            return;
        }
        // The notebooks come first and show at once; the notes follow page by page (JOPL-0213).
        const auto folders = std::make_shared<QVariantList>();
        listRows(
            library->credentials,
            true,
            1,
            [this, library]() {
                return connectingLibrary == library;
            },
            [folders](const QVariantMap &row) {
                folders->append(row);
            },
            [this, library, folders]() {
                verifyDraft(library, *folders);
            },
            [this, library](QString reason) {
                connectingLibrary.reset();
                Q_EMIT failed(reason);
            });
    });
}
Api::CallHandle Api::request(const Credentials &connection,
                             QString path,
                             QString fields,
                             int page,
                             QByteArray method,
                             QJsonObject data,
                             Callback done,
                             RequestFailure onFailure,
                             QList<std::pair<QString, QString>> query)
{
    auto req = serviceRequest(connection, path, fields, page, query);
    req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    const bool writes = method != "GET";
    const auto body = writes ? QJsonDocument(data).toJson(QJsonDocument::Compact) : QByteArray();
    // The item that this request writes: the last part of the path, or the planned ID of a new item.
    const auto written = writes ? data.value(u"id"_s).toString(path.section(u'/', -1)) : QString();
    if (writes)
        writing.insert(written);
    return requests.send(req, method, body, [this, done, onFailure, writes, written](QNetworkReply *reply) {
        if (writes) {
            writing.remove(written);
            if (librarySync)
                librarySync->written.insert(written);
        }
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
QNetworkRequest
Api::serviceRequest(const Credentials &connection, const QString &path, const QString &fields, int page, const QList<std::pair<QString, QString>> &items)
{
    QUrl url;
    url.setScheme(u"http"_s);
    url.setHost(u"127.0.0.1"_s);
    url.setPort(connection.port);
    url.setPath(u"/"_s + path);
    QList<std::pair<QString, QString>> query{{u"token"_s, connection.token}};
    if (!fields.isEmpty())
        query.append({u"fields"_s, fields});
    query.append(items);
    if (page) {
        query.append({u"page"_s, QString::number(page)});
        if (std::ranges::none_of(items, [](const auto &item) {
                return item.first == u"limit"_s;
            }))
            query.append({u"limit"_s, u"100"_s});
    }
    // Joplin reads "+" in a query as a space, and QUrlQuery leaves it as it is, so every key and
    // value is percent-encoded here. The field lists, prefix searches and tag filters keep their
    // ",", "*" and ":" as they are (JOPL-0237).
    static const QByteArray literal = ",*:";
    QByteArray encoded;
    for (const auto &[key, value] : std::as_const(query)) {
        if (!encoded.isEmpty())
            encoded += '&';
        encoded += QUrl::toPercentEncoding(key, literal) + '=' + QUrl::toPercentEncoding(value, literal);
    }
    url.setQuery(QString::fromLatin1(encoded), QUrl::StrictMode);
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    return req;
}
void Api::loadResource(QString id)
{
    const auto revision = libraryRevision;
    auto fail = [this, id, revision](const QString &title, int status) {
        if (libraryRevision != revision)
            return;
        Q_EMIT resourceFailed(id, title, status == 404 ? tr("Joplin has no attachment with this ID.") : requestFailureMessage(status));
    };
    if (!validResourceId(id)) {
        fail({}, 404);
        return;
    }
    request(
        credentials,
        u"resources/"_s + id,
        u"id,title,mime,filename"_s,
        0,
        "GET",
        {},
        [this, id, revision, fail](QJsonObject metadata) {
            if (libraryRevision != revision)
                return;
            const auto details = metadata.toVariantMap();
            const auto title = resourceEntry(id, details, {}).value(u"title"_s).toString();
            if (metadata[u"id"_s] != QJsonValue(id)) {
                Q_EMIT resourceFailed(id, title, tr("Joplin did not return valid details for this attachment."));
                return;
            }
            auto *reply = network.get(serviceRequest(credentials, u"resources/"_s + id + u"/file"_s, {}, 0));
            // An image is read into memory. A video or another file goes to a temporary file as it
            // arrives, and Library makes the session copy from it (JOPL-0184).
            const bool inMemory = readsIntoMemory(details.value(u"mime"_s).toString());
            const qint64 limit = inMemory ? maxResourceSize : maxAttachmentSize;
            std::shared_ptr<QTemporaryFile> download;
            auto writeFailed = std::make_shared<bool>(false);
            if (!inMemory) {
                // The temporary file is removed with the reply unless Library takes it over.
                download = std::make_shared<QTemporaryFile>(QDir::tempPath() + u"/faristol-download-XXXXXX"_s);
                *writeFailed = !download->open();
                // Qt's network thread stops reading from the socket while this much waits here.
                reply->setReadBufferSize(1024 * 1024);
                connect(reply, &QIODevice::readyRead, reply, [reply, download, writeFailed]() {
                    const auto chunk = reply->readAll();
                    if (!*writeFailed && download->write(chunk) != chunk.size())
                        *writeFailed = true;
                    if (*writeFailed)
                        reply->abort();
                });
            }
            // Stop a download that grows past the limit instead of holding or writing it.
            connect(reply, &QNetworkReply::downloadProgress, reply, [reply, limit](qint64 received) {
                if (received > limit)
                    reply->abort();
            });
            connect(reply, &QNetworkReply::finished, this, [this, reply, id, revision, details, title, fail, limit, download, writeFailed]() {
                reply->deleteLater();
                if (libraryRevision != revision)
                    return;
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                QByteArray data;
                if (!reply->error() && download) {
                    const auto rest = reply->readAll();
                    if (*writeFailed || download->write(rest) != rest.size() || !download->flush())
                        *writeFailed = true;
                    download->close();
                } else if (!reply->error()) {
                    data = reply->read(limit + 1);
                }
                if (*writeFailed)
                    Q_EMIT resourceFailed(id, title, tr("Faristol cannot make a copy of this attachment to show it."));
                else if (reply->error() == QNetworkReply::OperationCanceledError || data.size() > limit)
                    Q_EMIT resourceFailed(id, title, tr("This attachment is too large to show."));
                else if (reply->error() || status / 100 != 2)
                    fail(title, status);
                else if (download) {
                    // Library takes the file over and removes it after the copy.
                    download->setAutoRemove(false);
                    Q_EMIT resourceLoaded(id, resourceFileEntry(id, details, download->fileName(), true));
                } else {
                    Q_EMIT resourceLoaded(id, resourceEntry(id, details, data));
                }
            });
        },
        [fail](int status) {
            fail({}, status);
        });
}
void Api::createResource(QByteArray data, QVariantMap file, int requestId)
{
    const auto revision = libraryRevision;
    auto *form = resourceForm(data, file.value(u"title"_s).toString(), file.value(u"mime"_s).toString(), file.value(u"extension"_s).toString());
    auto *reply = network.post(serviceRequest(credentials, u"resources"_s, {}, 0), form);
    form->setParent(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, requestId, revision]() {
        reply->deleteLater();
        if (libraryRevision != revision) {
            Q_EMIT resourceCreateFailed(requestId, tr("The library closed before Joplin stored the file."));
            return;
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto doc = QJsonDocument::fromJson(reply->readAll());
        if (reply->error() || status / 100 != 2) {
            Q_EMIT resourceCreateFailed(requestId, requestFailureMessage(status));
            return;
        }
        const auto resource = doc.object();
        const auto id = resource[u"id"_s].toString();
        if (!doc.isObject() || !validResourceId(id)) {
            Q_EMIT resourceCreateFailed(requestId, tr("Joplin did not confirm the new attachment. Check the note’s attachments in Joplin."));
            return;
        }
        Q_EMIT resourceCreated(requestId,
                               {{u"id"_s, id.toLower()}, {u"title"_s, resource[u"title"_s].toString()}, {u"mime"_s, resource[u"mime"_s].toString()}});
    });
}
QString Api::unconfirmedNote() const
{
    return submittedCreate.value(u"id"_s).toString();
}

void Api::readApiAttachment(const QString &id, bool download, StillCurrent current, AttachmentDone done)
{
    if (!current() || !validResourceId(id)) {
        done(WriteStatus::ItemNotFound, {}, {});
        return;
    }
    const auto connection = credentials;
    const QString path = u"resources/"_s + id;
    const auto fail = [done](int status) {
        done(status == 404 ? WriteStatus::ItemNotFound : WriteStatus::BackendUnavailable, {}, {});
    };
    request(
        connection,
        path,
        u"id,title,filename,mime,size,encryption_applied,encryption_blob_encrypted,is_locked"_s,
        0,
        "GET",
        {},
        [=, this](QJsonObject resource) {
            if (!current()) {
                done(WriteStatus::LibraryChanged, {}, {});
                return;
            }
            if (resource.value(u"id"_s).toString() != id || resource.value(u"encryption_applied"_s).toInteger() != 0
                || resource.value(u"encryption_blob_encrypted"_s).toInteger() != 0 || resource.value(u"is_locked"_s).toInteger() != 0) {
                fail(404);
                return;
            }
            auto metadata = resourceEntry(id, resource.toVariantMap(), {});
            metadata.remove(u"data"_s);
            const auto size = resource.value(u"size"_s).toInteger(-1);
            if (size < 0 && !download) {
                fail(503);
                return;
            }
            metadata.insert(u"size"_s, size);
            if (!download) {
                done(WriteStatus::Confirmed, std::move(metadata), {});
                return;
            }
            const auto limit = readsIntoMemory(metadata.value(u"mime"_s).toString().toLower()) ? maxResourceSize : maxAttachmentSize;
            if (size > limit) {
                done(WriteStatus::AttachmentTooLarge, {}, {});
                return;
            }
            auto file = std::make_shared<std::unique_ptr<QTemporaryFile>>(std::make_unique<QTemporaryFile>());
            if (!(*file)->open()) {
                fail(503);
                return;
            }
            auto *reply = network.get(serviceRequest(connection, path + u"/file"_s, {}, 0));
            constexpr qint64 chunkSize = 64 * 1024;
            reply->setReadBufferSize(chunkSize);
            auto status = std::make_shared<WriteStatus>(WriteStatus::Confirmed);
            const auto consume = [reply, file, status, current, limit] {
                if (*status != WriteStatus::Confirmed)
                    return;
                if (!current()) {
                    *status = WriteStatus::LibraryChanged;
                    return;
                }
                const auto size = reply->header(QNetworkRequest::ContentLengthHeader);
                if (size.isValid() && size.toLongLong() > limit) {
                    *status = WriteStatus::AttachmentTooLarge;
                    return;
                }
                while (reply->bytesAvailable()) {
                    const auto chunk = reply->read(chunkSize);
                    if (chunk.isEmpty())
                        break;
                    if (chunk.size() > limit - (*file)->pos()) {
                        *status = WriteStatus::AttachmentTooLarge;
                        break;
                    }
                    if ((*file)->write(chunk) != chunk.size()) {
                        *status = WriteStatus::BackendUnavailable;
                        break;
                    }
                }
            };
            const auto received = [reply, status, consume] {
                consume();
                if (*status != WriteStatus::Confirmed)
                    reply->abort();
            };
            connect(reply, &QNetworkReply::metaDataChanged, reply, received);
            connect(reply, &QIODevice::readyRead, reply, received);
            connect(reply, &QNetworkReply::finished, this, [reply, file, status, consume, done, fail, metadata = std::move(metadata)]() mutable {
                reply->deleteLater();
                consume();
                if (*status != WriteStatus::Confirmed) {
                    done(*status, {}, {});
                    return;
                }
                const auto httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (reply->error() || httpStatus / 100 != 2 || !(*file)->flush() || !(*file)->seek(0)) {
                    fail(httpStatus);
                    return;
                }
                if ((*file)->peek(5) == "JED01") {
                    fail(404);
                    return;
                }
                metadata.insert(u"size"_s, (*file)->size());
                done(WriteStatus::Confirmed, std::move(metadata), std::move(*file));
            });
        },
        fail);
}

void Api::deleteUnlinkedResource(QString id, QString earlierNote)
{
    const auto revision = libraryRevision;
    const auto connection = credentials;
    // A create that Faristol could not confirm may have stored a note that links the resource: the
    // one unconfirmed now, or the one of the import that stored the resource (JOPL-0201).
    QStringList unconfirmedNotes{earlierNote, unconfirmedNote()};
    unconfirmedNotes.removeAll(QString());
    unconfirmedNotes.removeDuplicates();
    // Every answer comes from a reply, so none arrives before control returns to the event loop.
    auto settle = [this, id, revision](bool deleted) {
        Q_EMIT resourceDeleted(id, deleted && libraryRevision == revision);
    };
    auto remove = [=, this]() {
        auto *reply = network.sendCustomRequest(serviceRequest(connection, u"resources/"_s + id, {}, 0), "DELETE");
        connect(reply, &QNetworkReply::finished, this, [reply, settle]() {
            reply->deleteLater();
            // Joplin answers a delete with an empty body, so only the status counts.
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            settle(!reply->error() && status / 100 == 2);
        });
    };
    // GET /resources/:id/notes lists the notes that Joplin has indexed as linking the resource.
    auto checkNotes = [=, this]() {
        if (libraryRevision != revision)
            return settle(false);
        request(
            connection,
            u"resources/"_s + id + u"/notes"_s,
            u"id"_s,
            0,
            "GET",
            {},
            [=, this](QJsonObject page) {
                if (libraryRevision == revision && page[u"items"_s].isArray() && page[u"items"_s].toArray().isEmpty() && !page[u"has_more"_s].toBool())
                    remove();
                else
                    settle(false);
            },
            [settle](int) {
                settle(false);
            });
    };
    // Only a 404 shows that an unconfirmed note does not exist. Each note is checked in turn, and
    // the linked notes last.
    std::function<void()> check = checkNotes;
    for (auto note = unconfirmedNotes.crbegin(); note != unconfirmedNotes.crend(); ++note) {
        check = [=, this, next = check, noteId = *note]() {
            request(
                connection,
                u"notes/"_s + noteId,
                u"id"_s,
                0,
                "GET",
                {},
                [settle](QJsonObject) {
                    settle(false);
                },
                [settle, next](int status) {
                    if (status == 404)
                        next();
                    else
                        settle(false);
                });
        };
    }
    const bool valid = validResourceId(id) && std::all_of(unconfirmedNotes.cbegin(), unconfirmedNotes.cend(), validResourceId);
    if (valid) {
        check();
    } else {
        QTimer::singleShot(0, this, [settle]() {
            settle(false);
        });
    }
}
QString Api::requestFailureMessage(int status)
{
    if (status == 401 || status == 403)
        return tr("Joplin rejected the request. Check the authorization token and try again.");
    if (status / 100 == 2)
        return tr("Unexpected response from the Joplin service.");
    if (status)
        return tr("Joplin returned HTTP %1. Check Joplin and try again.").arg(status);
    return tr("Cannot reach Joplin. Check the Web Clipper service and port.");
}
void Api::requestFailed(int status)
{
    Q_EMIT failed(requestFailureMessage(status));
}
void Api::listRows(const Credentials &connection, bool notebooks, int page, StillCurrent current, RowFound add, std::function<void()> listed, Failure failure)
{
    request(
        connection,
        notebooks ? u"folders"_s : u"notes"_s,
        notebooks ? notebookFields : noteListFields.join(u','),
        page,
        "GET",
        {},
        [this, connection, notebooks, page, current, add, listed, failure](QJsonObject obj) {
            if (!current())
                return;
            if (!obj[u"items"_s].isArray() || !obj[u"has_more"_s].isBool()) {
                failure(tr("Unexpected response from the Joplin service."));
                return;
            }
            for (const auto &value : obj[u"items"_s].toArray()) {
                auto row = value.toObject();
                if (row[u"deleted_time"_s].toInteger())
                    continue;
                row.remove(u"body"_s);
                add(row.toVariantMap());
            }
            if (obj[u"has_more"_s].toBool())
                listRows(connection, notebooks, page + 1, current, add, listed, failure);
            else
                listed();
        },
        [current, failure](int status) {
            if (current())
                failure(requestFailureMessage(status));
        });
}
void Api::syncLibrary(ShownRows shown, StillCurrent current, SyncDone done)
{
    const auto sync = std::make_shared<LibrarySync>(LibrarySync{.shown = std::move(shown), .current = std::move(current), .done = std::move(done)});
    librarySync = sync;
    const auto rows = sync->shown();
    sync->start.reserve(rows.folders.size() + rows.notes.size());
    for (const auto &list : {rows.folders, rows.notes}) {
        for (const auto &value : list) {
            const auto row = value.toMap();
            sync->start.insert(row.value(u"id"_s).toString(), row);
        }
    }
    listForSync(sync, true, [this, sync]() {
        listForSync(sync, false, [this, sync]() {
            confirmMissing(sync);
        });
    });
}
void Api::listForSync(const std::shared_ptr<LibrarySync> &sync, bool notebooks, std::function<void()> listed)
{
    listRows(
        credentials,
        notebooks,
        1,
        [this, sync]() {
            return syncRuns(sync);
        },
        [sync, notebooks](const QVariantMap &row) {
            sync->add(notebooks, row);
        },
        std::move(listed),
        [this, sync](const QString &reason) {
            finishSync(sync, reason);
        });
}
void Api::confirmMissing(const std::shared_ptr<LibrarySync> &sync)
{
    sync->written.unite(writing);
    const auto rows = sync->shown();
    for (const bool notebook : {true, false}) {
        for (const auto &row : notebook ? rows.folders : rows.notes) {
            const auto id = row.toMap().value(u"id"_s).toString();
            if (!sync->found.contains(id) && !sync->gone.contains(id) && !sync->written.contains(id))
                sync->missing.append({notebook, id});
        }
    }
    if (sync->missing.isEmpty())
        applySync(sync, rows);
    else
        readMissing(sync);
}
void Api::readMissing(const std::shared_ptr<LibrarySync> &sync)
{
    if (sync->missing.isEmpty() && !sync->inFlight) {
        // The rows can change during these reads.
        confirmMissing(sync);
        return;
    }
    while (sync->inFlight < backgroundRequests && !sync->missing.isEmpty()) {
        const auto [notebook, id] = sync->missing.takeLast();
        ++sync->inFlight;
        request(
            credentials,
            (notebook ? u"folders/"_s : u"notes/"_s) + id,
            notebook ? notebookFields : noteListFields.join(u','),
            0,
            "GET",
            {},
            [this, sync, notebook, id](QJsonObject row) {
                if (!syncRuns(sync))
                    return;
                if (row.value(u"id"_s).toString() != id || !row.value(u"title"_s).isString() || !row.value(u"parent_id"_s).isString()) {
                    finishSync(sync, tr("Unexpected response from the Joplin service."));
                    return;
                }
                --sync->inFlight;
                if (row.value(u"deleted_time"_s).toInteger())
                    sync->gone.insert(id);
                else
                    sync->add(notebook, row.toVariantMap());
                readMissing(sync);
            },
            [this, sync, id](int status) {
                if (!syncRuns(sync))
                    return;
                if (status != 404) {
                    finishSync(sync, requestFailureMessage(status));
                    return;
                }
                --sync->inFlight;
                sync->gone.insert(id);
                readMissing(sync);
            });
    }
}
void Api::applySync(const std::shared_ptr<LibrarySync> &sync, const NotebookTree &rows)
{
    for (const auto &id : std::as_const(sync->written)) {
        sync->folders.remove(id);
        sync->notes.remove(id);
        sync->gone.remove(id);
    }
    QStringList removed;
    // Takes the rows that the library shows out of `different`, so the ones that stay are new.
    const auto changes = [&sync, &removed](QHash<QString, QVariantMap> &different, const QVariantList &shown) {
        QVariantList changed;
        for (const auto &value : shown) {
            const auto row = value.toMap();
            const auto id = row.value(u"id"_s).toString();
            const auto found = different.take(id);
            if (!found.isEmpty() && replacesRow(found, row))
                changed.append(found);
            if (sync->gone.contains(id))
                removed.append(id);
        }
        for (const auto &row : std::as_const(different))
            changed.append(row);
        return changed;
    };
    const auto folders = changes(sync->folders, rows.folders);
    const auto notes = changes(sync->notes, rows.notes);
    if (!folders.isEmpty() || !notes.isEmpty() || !removed.isEmpty())
        Q_EMIT libraryChanged(folders, notes, removed);
    if (syncRuns(sync))
        finishSync(sync, {});
}
bool Api::syncRuns(const std::shared_ptr<LibrarySync> &sync) const
{
    return librarySync == sync && sync->current();
}
void Api::finishSync(const std::shared_ptr<LibrarySync> &sync, const QString &reason)
{
    librarySync.reset();
    sync->done(reason);
}
void Api::verifyDraft(const std::shared_ptr<LibraryLoad> &library, const QVariantList &folders)
{
    const auto missing = [this]() {
        Q_EMIT failed(tr("The draft’s original note or notebook is missing from this Joplin library. Open the original profile in Joplin and try again."));
    };
    if (library->draftFolder.isEmpty()) {
        connectingLibrary.reset();
        activateLibrary(*library, folders);
        return;
    }
    const bool hasFolder = std::any_of(folders.cbegin(), folders.cend(), [&library](const QVariant &row) {
        return row.toMap().value(u"id"_s).toString() == library->draftFolder;
    });
    if (!hasFolder) {
        connectingLibrary.reset();
        missing();
        return;
    }
    if (library->draftNote.isEmpty()) {
        connectingLibrary.reset();
        activateLibrary(*library, folders);
        return;
    }
    // One request checks the draft's note, so the notes need not load first.
    request(
        library->credentials,
        u"notes/"_s + library->draftNote,
        u"id,parent_id,deleted_time"_s,
        0,
        "GET",
        {},
        [this, library, folders, missing](QJsonObject note) {
            if (connectingLibrary != library)
                return;
            connectingLibrary.reset();
            if (note[u"id"_s].toString() != library->draftNote || note[u"parent_id"_s].toString() != library->draftFolder
                || note[u"deleted_time"_s].toInteger() != 0) {
                missing();
                return;
            }
            activateLibrary(*library, folders);
        },
        [this, library, missing](int status) {
            if (connectingLibrary != library)
                return;
            connectingLibrary.reset();
            if (status == 404)
                missing();
            else
                Q_EMIT failed(requestFailureMessage(status));
        });
}
void Api::activateLibrary(const LibraryLoad &library, const QVariantList &folders)
{
    auto load = std::make_shared<NotesLoad>();
    load->credentials = library.credentials;
    load->folders = folders;
    notesLoad = load;
    // The notebooks show with the first page of notes that arrives, so a small library arrives
    // whole; the other pages follow as they arrive (JOPL-0213).
    loadNotePages(load);
}
void Api::loadNotePages(const std::shared_ptr<NotesLoad> &load)
{
    while (notesLoad == load && load->inFlight < backgroundRequests && (!load->lastPage || load->nextPage <= load->lastPage)) {
        const int page = load->nextPage++;
        ++load->inFlight;
        request(
            load->credentials,
            u"notes"_s,
            noteListFields.join(u','),
            page,
            "GET",
            {},
            [this, load, page](QJsonObject obj) {
                if (notesLoad != load)
                    return;
                --load->inFlight;
                if (!obj[u"items"_s].isArray() || !obj[u"has_more"_s].isBool()) {
                    notesLoad.reset();
                    if (load->started)
                        Q_EMIT loadProgress(false, 0, 0);
                    Q_EMIT failed(tr("Unexpected response from the Joplin service."));
                    return;
                }
                QVariantList rows;
                for (const auto &value : obj[u"items"_s].toArray()) {
                    auto row = value.toObject();
                    if (row[u"deleted_time"_s].toInteger())
                        continue;
                    row.remove(u"body"_s);
                    rows.append(row.toVariantMap());
                }
                if (!obj[u"has_more"_s].toBool())
                    load->lastPage = load->lastPage ? std::min(load->lastPage, page) : page;
                load->loaded += int(rows.size());
                if (!load->started) {
                    load->started = true;
                    // The new library replaces the open one only now, so a connection whose first
                    // page fails leaves the open library as it was.
                    credentials = load->credentials;
                    ++libraryRevision;
                    librarySync.reset();
                    cancelRemoteSearch(0);
                    cancelRemoteSearch(1);
                    Q_EMIT libraryStarted(std::exchange(load->folders, {}), rows);
                    if (notesLoad != load)
                        return;
                    Q_EMIT loadProgress(true, load->loaded, 0);
                    // Search runs on the service, so it never waits for note bodies.
                    searchBodies({});
                } else if (!rows.isEmpty()) {
                    Q_EMIT libraryChanged({}, rows, {});
                }
                if (notesLoad != load)
                    return;
                if (load->lastPage && !load->inFlight && load->nextPage > load->lastPage) {
                    finishNotes(load);
                    return;
                }
                Q_EMIT loadProgress(true, load->loaded, 0);
                loadNotePages(load);
            },
            [this, load](int status) {
                if (notesLoad != load)
                    return;
                // The notes listed so far stay; a reconnect lists them again. A library whose
                // first page failed never opens.
                notesLoad.reset();
                if (load->started)
                    Q_EMIT loadProgress(false, 0, 0);
                Q_EMIT failed(requestFailureMessage(status));
            });
    }
}
void Api::finishNotes(const std::shared_ptr<NotesLoad> &load)
{
    if (notesLoad != load)
        return;
    notesLoad.reset();
    Q_EMIT loadProgress(false, 0, 0);
    Q_EMIT libraryListed();
}
void Api::searchBodies(QVariantList)
{
    Q_EMIT searchLoadFinished(true);
}
void Api::retrySearchLoad()
{
    Q_EMIT searchLoadFinished(true);
}
QString Api::serviceQuery(const QString &term) const
{
    const auto text = term.simplified();
    if (text.startsWith(u'#')) {
        const auto tag = text.mid(1).remove(u'"');
        return tag.isEmpty() || tag.contains(u' ') ? QString() : u"tag:\""_s + tag + u'"';
    }
    const auto phrase = QString(text).remove(u'"').simplified();
    if (phrase.isEmpty())
        return {};
    // One plain word also finds the words that start with it, as the window's search does.
    static const QRegularExpression word(u"^[\\p{L}\\p{N}_]+$"_s);
    if (word.match(phrase).hasMatch())
        return phrase + u'*';
    return u'"' + phrase + u'"';
}
void Api::searchRemote(int channel, const QString &term, int offset, int count, PageReady done)
{
    cancelRemoteSearch(channel);
    const auto query = serviceQuery(term);
    if (channel < 0 || channel >= int(searches.size()) || query.isEmpty() || count <= 0 || credentials.token.isEmpty()) {
        QTimer::singleShot(0, this, [done]() {
            done({}, false);
        });
        return;
    }
    auto run = std::make_shared<SearchRun>();
    run->channel = channel;
    run->term = term;
    run->query = query;
    // A note whose body Faristol cannot read matches by its title only, so a result never tells what
    // a locked or encrypted body holds. A tag is in the body, so such a note never matches one.
    const auto text = QString(term).remove(u'"').simplified();
    run->titleText = text.startsWith(u'#') ? QString() : text;
    run->offset = std::max(0, offset);
    run->wanted = count;
    run->done = std::move(done);
    // The next page of the same search continues where the last one ended.
    const auto &cursor = cursors[channel];
    const int position = run->offset == 0 ? 0 : cursor.term == term && cursor.shown == run->offset ? cursor.position : run->offset;
    searchPages(run, position);
}
void Api::cancelRemoteSearch(int channel)
{
    if (channel < 0 || channel >= int(searches.size()))
        return;
    for (const auto &call : std::exchange(searches[channel], {}))
        RequestQueue::cancel(call);
}
void Api::searchPages(const std::shared_ptr<SearchRun> &run, int position)
{
    const auto revision = libraryRevision;
    const int page = position / searchPageSize + 1;
    auto handle = std::make_shared<CallHandle>();
    auto forget = [this, run, handle]() {
        searches[run->channel].removeOne(*handle);
    };
    *handle = request(
        credentials,
        u"search"_s,
        searchFields,
        page,
        "GET",
        {},
        [this, run, position, page, revision, forget](QJsonObject obj) {
            forget();
            if (libraryRevision != revision)
                return;
            const auto items = obj[u"items"_s].toArray();
            const bool more = obj[u"has_more"_s].toBool();
            const int first = (page - 1) * searchPageSize;
            int next = first + int(items.size());
            for (qsizetype index = position - first; index < items.size(); ++index) {
                if (run->rows.size() >= run->wanted) {
                    next = first + int(index);
                    break;
                }
                const auto note = items[index].toObject();
                if (note[u"id"_s].toString().isEmpty() || note[u"deleted_time"_s].toInteger())
                    continue;
                auto row = note.toVariantMap();
                const bool locked = note[u"encryption_applied"_s].toInteger() || note[u"is_locked"_s].toInteger();
                if (locked || !note[u"body"_s].isString()) {
                    if (run->titleText.isEmpty() || !note[u"title"_s].toString().contains(run->titleText, Qt::CaseInsensitive))
                        continue;
                    row.remove(u"body"_s);
                }
                run->rows.append(row);
            }
            const bool full = run->rows.size() >= run->wanted;
            if (full || !more || items.isEmpty()) {
                const bool after = items.isEmpty() ? false : next < first + int(items.size()) || more;
                cursors[run->channel] = {run->term, run->offset + int(run->rows.size()), next};
                run->done(run->rows, after);
                return;
            }
            searchPages(run, next);
        },
        [this, run, revision, forget](int) {
            forget();
            if (libraryRevision != revision)
                return;
            // The window shows that the search failed and offers to retry it.
            Q_EMIT searchLoadFinished(false);
            run->done({}, false);
        },
        {{u"query"_s, run->query}, {u"type"_s, u"note"_s}, {u"limit"_s, QString::number(searchPageSize)}});
    searches[run->channel].append(*handle);
}
void Api::loadNote(QString id, int requestId)
{
    fetchNote(
        std::move(id),
        [this, requestId](QVariantMap note) {
            Q_EMIT noteReady(requestId, note);
        },
        [this, requestId](QString reason) {
            Q_EMIT noteOpenFailed(requestId, reason);
        });
}
void Api::previewNote(QString id, int requestId)
{
    fetchNote(
        std::move(id),
        [this, requestId](QVariantMap note) {
            if (note.value(u"deleted_time"_s).toLongLong() != 0)
                note.remove(u"body"_s);
            Q_EMIT notePreviewReady(requestId, note);
        },
        [this, requestId](QString reason) {
            Q_EMIT notePreviewFailed(requestId, reason);
        });
}
void Api::fetchNote(QString id, std::function<void(QVariantMap)> loaded, std::function<void(QString)> failed)
{
    const auto revision = libraryRevision;
    request(
        credentials,
        u"notes/"_s + id,
        noteFields,
        0,
        "GET",
        {},
        [this, id, revision, loaded, failed](QJsonObject note) {
            if (libraryRevision != revision)
                return;
            if (note[u"id"_s] != QJsonValue(id) || !validNoteDetails(note)) {
                failed(tr("Joplin did not return valid details for this note."));
                return;
            }
            loaded(noteForReader(note));
        },
        [this, revision, failed](int status) {
            if (libraryRevision != revision)
                return;
            if (status == 403)
                failed(tr("Joplin denied access to the note details. Open the note in Joplin or check your connection."));
            else
                failed(requestFailureMessage(status));
        });
}
void Api::loadNotebook(QString id, int requestId)
{
    const auto revision = libraryRevision;
    auto complete = [this, requestId, revision](QVariantMap notebook) {
        if (libraryRevision != revision)
            return;
        const auto reason = notebook.isEmpty() ? tr("Could not load this note’s notebook from Joplin.") : QString();
        Q_EMIT notebookResolved(requestId, notebook, reason);
    };
    request(
        credentials,
        u"folders/"_s + id,
        notebookFields,
        0,
        "GET",
        {},
        [id, complete](QJsonObject notebook) {
            if (notebook[u"id"_s] != QJsonValue(id) || !notebook[u"title"_s].isString() || !notebook[u"parent_id"_s].isString()
                || notebook[u"deleted_time"_s].toInteger() != 0) {
                complete({});
                return;
            }
            complete(notebook.toVariantMap());
        },
        [complete](int) {
            complete({});
        });
}
void Api::saveNote(QString folder, QVariantMap original, QVariantMap edits)
{
    const auto id = original.value(u"id"_s).toString();
    writeNote(
        {std::move(folder), id, std::move(original), std::move(edits), {}, false},
        [] {
            return true;
        },
        [this](const WriteResult &result) {
            emitSaveResult(result);
        });
}

bool Api::supportsApiWrites() const
{
    return true;
}

LibrarySource::Kind Api::kind() const
{
    return Kind::Service;
}

LibrarySource::Capabilities Api::capabilities() const
{
    return {.saveNotes = true, .createNotebooks = true, .trashNotebooks = false, .openInJoplin = true, .sync = true};
}

QByteArray Api::mutationIdentity() const
{
    // The Clipper token belongs to the Joplin profile. The listening port can change.
    return credentials.token.isEmpty() ? QByteArray() : "clipper:" + QCryptographicHash::hash(credentials.token.toUtf8(), QCryptographicHash::Sha256);
}

void Api::verifyApiNotebookPath(NotebookPath path, StillCurrent current, PathVerified done)
{
    if (!current()) {
        done(WriteStatus::ItemNotFound);
        return;
    }
    if (path.isEmpty()) {
        done(WriteStatus::Confirmed);
        return;
    }
    const auto [id, parent] = path.takeLast();
    const auto revision = libraryRevision;
    request(
        credentials,
        u"folders/"_s + id,
        u"id,parent_id,deleted_time"_s,
        0,
        "GET",
        {},
        [this, revision, id, parent, path = std::move(path), current, done](QJsonObject row) mutable {
            if (libraryRevision != revision || row.value(u"id"_s).toString() != id || !row.value(u"parent_id"_s).isString()
                || row.value(u"parent_id"_s).toString() != parent || row.value(u"deleted_time"_s).toInteger() != 0) {
                done(WriteStatus::ItemNotFound);
                return;
            }
            verifyApiNotebookPath(std::move(path), current, done);
        },
        [done](int) {
            done(WriteStatus::ItemNotFound);
        });
}

void Api::readNoteForWrite(const QString &id, StillCurrent current, WriteDone done)
{
    const auto revision = libraryRevision;
    request(
        credentials,
        u"notes/"_s + id,
        noteFields,
        0,
        "GET",
        {},
        [=, this](QJsonObject note) {
            if (current() && libraryRevision == revision && validNoteDetails(note) && note[u"id"_s].toString() == id)
                done({WriteStatus::Confirmed, noteForReader(note), {}});
            else
                done({WriteStatus::BackendUnavailable, {}, tr("The note could not be verified in Joplin.")});
        },
        [done](int status) {
            done({status == 404 ? WriteStatus::ItemNotFound : WriteStatus::BackendUnavailable, {}, requestFailureMessage(status)});
        });
}

void Api::readNotebookForWrite(const QString &id, StillCurrent current, WriteDone done)
{
    readApiNotebook(id, false, std::move(current), std::move(done));
}

void Api::readApiNotebook(const QString &id, bool includeTrash, StillCurrent current, WriteDone done)
{
    const auto revision = libraryRevision;
    request(
        credentials,
        u"folders/"_s + id,
        notebookWriteFields,
        0,
        "GET",
        {},
        [this, revision, id, includeTrash, current, done](QJsonObject folder) {
            if (!current() || libraryRevision != revision)
                done({WriteStatus::LibraryChanged, {}, {}});
            else if (folder.value(u"id"_s).toString() != id || !folder.value(u"title"_s).isString() || !folder.value(u"parent_id"_s).isString())
                done({WriteStatus::BackendUnavailable, {}, {}});
            else if (!includeTrash && folder.value(u"deleted_time"_s).toInteger())
                done({WriteStatus::ItemNotFound, {}, {}});
            else
                done({WriteStatus::Confirmed, folder.toVariantMap(), {}});
        },
        [done](int status) {
            done({status == 404 ? WriteStatus::ItemNotFound : WriteStatus::BackendUnavailable, {}, {}});
        });
}

void Api::readNotebookTree(StillCurrent current, NotebookTreeDone done)
{
    readApiTree(false, std::move(current), std::move(done));
}

void Api::readTrashTree(StillCurrent current, NotebookTreeDone done)
{
    // Clipper can omit locked notes from the collection even with include_deleted.
    readApiTree(true, std::move(current), std::move(done));
}

void Api::readApiTree(bool includeTrash, StillCurrent current, NotebookTreeDone done)
{
    readTreePage(
        includeTrash,
        true,
        1,
        std::make_shared<NotebookTree>(),
        [this, current, revision = libraryRevision] {
            return current() && libraryRevision == revision;
        },
        std::move(done));
}

void Api::readTreePage(bool includeTrash, bool folders, int page, std::shared_ptr<NotebookTree> tree, StillCurrent current, NotebookTreeDone done)
{
    request(
        credentials,
        folders ? u"folders"_s : u"notes"_s,
        folders ? notebookTreeFields + (includeTrash ? u",updated_time"_s : QString())
                : notebookTreeNoteFields + (includeTrash ? u",title,markup_language,updated_time"_s : QString()),
        page,
        "GET",
        {},
        [this, includeTrash, folders, page, tree, current, done](QJsonObject response) {
            if (!current()) {
                done(WriteStatus::LibraryChanged, {});
                return;
            }
            if (!response.value(u"items"_s).isArray() || !response.value(u"has_more"_s).isBool()) {
                done(WriteStatus::BackendUnavailable, {});
                return;
            }
            auto &rows = folders ? tree->folders : tree->notes;
            const auto items = response.value(u"items"_s).toArray();
            for (const auto &value : items) {
                auto item = value.toObject();
                if (!validResourceId(item.value(u"id"_s).toString()) || !item.value(u"parent_id"_s).isString()) {
                    done(WriteStatus::BackendUnavailable, {});
                    return;
                }
                if (includeTrash || !item.value(u"deleted_time"_s).toInteger()) {
                    item.remove(u"body"_s);
                    rows.append(item.toVariantMap());
                }
            }
            if (response.value(u"has_more"_s).toBool())
                readTreePage(includeTrash, folders, page + 1, tree, current, done);
            else if (folders)
                readTreePage(includeTrash, false, 1, tree, current, done);
            else
                done(WriteStatus::Confirmed, std::move(*tree));
        },
        [done](int) {
            done(WriteStatus::BackendUnavailable, {});
        },
        includeTrash ? QList<std::pair<QString, QString>>{{u"include_deleted"_s, u"1"_s}} : QList<std::pair<QString, QString>>{});
}

void Api::readTrashItem(bool notebook, const QString &id, StillCurrent current, WriteDone done)
{
    if (notebook) {
        readApiNotebook(id, true, std::move(current), std::move(done));
        return;
    }
    const auto revision = libraryRevision;
    request(
        credentials,
        u"notes/"_s + id,
        noteFields + u",user_updated_time,is_shared"_s,
        0,
        "GET",
        {},
        [this, revision, current, id, done](QJsonObject note) {
            if (!current() || libraryRevision != revision || !validNoteDetails(note, true) || note.value(u"id"_s).toString() != id) {
                done({WriteStatus::BackendUnavailable, {}, {}});
                return;
            }
            auto details = noteForReader(note, true);
            note.remove(u"user_updated_time"_s);
            note.remove(u"is_shared"_s);
            done({WriteStatus::Confirmed, std::move(details), {}, noteETag(noteForReader(note, true))});
        },
        [done](int status) {
            done({status == 404 ? WriteStatus::ItemNotFound : WriteStatus::BackendUnavailable, {}, {}});
        });
}

void Api::readTrashMember(bool notebook, const QString &id, StillCurrent current, WriteDone done)
{
    const auto revision = libraryRevision;
    request(
        credentials,
        (notebook ? u"folders/"_s : u"notes/"_s) + id,
        notebook ? u"id,deleted_time,encryption_applied"_s : u"id,deleted_time,encryption_applied,is_locked"_s,
        0,
        "GET",
        {},
        [this, revision, current, notebook, id, done](QJsonObject row) {
            if (!current() || libraryRevision != revision) {
                done({WriteStatus::LibraryChanged, {}, {}});
                return;
            }
            if (row.value(u"id"_s).toString() != id || row.value(u"deleted_time"_s).toInteger(-1) < 0 || !validFlag(row.value(u"encryption_applied"_s))
                || (!notebook && !validFlag(row.value(u"is_locked"_s)))) {
                done({WriteStatus::BackendUnavailable, {}, {}});
                return;
            }
            if (row.value(u"encryption_applied"_s).toInteger() || row.value(u"is_locked"_s).toInteger()) {
                done({WriteStatus::ReadOnly, {}, {}});
                return;
            }
            done({WriteStatus::Confirmed, row.toVariantMap(), {}});
        },
        [this, revision, current, done](int status) {
            if (!current() || libraryRevision != revision)
                done({WriteStatus::LibraryChanged, {}, {}});
            else
                done({status == 404 ? WriteStatus::ItemNotFound : WriteStatus::BackendUnavailable, {}, {}});
        });
}

QByteArray Api::trashProof(QVariantMap item, bool notebook) const
{
    // Clipper owns updated_time in both PUT routes. Folder PUT also generates
    // user_updated_time. A nonzero deleted_time marks a trash step exactly.
    // For folder restore, require the complete projected live state and a newer
    // revision before recording the exact readback revision in the journal.
    item.remove(u"updated_time"_s);
    if (notebook)
        item.remove(u"user_updated_time"_s);
    return noteETag(item);
}

void Api::writeTrashItem(const TrashStep &step, StillCurrent current, WriteDone done)
{
    readTrashItem(step.notebook, step.id, current, [this, step, current, done](WriteResult head) {
        if (!current() || head.status != WriteStatus::Confirmed || noteETag(head.note) != step.before) {
            done({WriteStatus::RecoveryRequired, {}, {}});
            return;
        }
        QJsonObject edits{{u"deleted_time"_s, step.deletedTime}};
        if (!step.notebook)
            edits.insert(u"user_updated_time"_s, step.updatedTime);
        if (step.parent != step.originalParent)
            edits.insert(u"parent_id"_s, step.parent);
        const auto readBack = [this, step, current, done] {
            readTrashItem(step.notebook, step.id, current, [this, step, done](WriteResult saved) {
                if (saved.status == WriteStatus::Confirmed && matchesTrashStep(saved.note, step))
                    done(std::move(saved));
                else
                    done({WriteStatus::WriteUnconfirmed, {}, {}});
            });
        };
        request(
            credentials,
            (step.notebook ? u"folders/"_s : u"notes/"_s) + step.id,
            {},
            0,
            "PUT",
            edits,
            [readBack](QJsonObject) {
                readBack();
            },
            [readBack](int) {
                readBack();
            });
    });
}

void Api::writeNotebook(const QString &id, const QVariantMap &edits, const QByteArray &ifMatch, StillCurrent current, WriteDone done)
{
    readNotebookForWrite(id, current, [this, id, edits, ifMatch, current, done](WriteResult head) {
        if (head.status != WriteStatus::Confirmed) {
            done(std::move(head));
            return;
        }
        if (noteETag(head.note) != ifMatch) {
            done({WriteStatus::StaleRevision, {}, {}});
            return;
        }
        auto expected = head.note;
        for (auto it = edits.cbegin(); it != edits.cend(); ++it)
            expected.insert(it.key(), it.value());
        expected.remove(u"updated_time"_s);
        expected.remove(u"user_updated_time"_s);
        const auto readBack = [this, id, current, done, expected, time = head.note.value(u"updated_time"_s).toLongLong()] {
            readNotebookForWrite(id, current, [done, expected, time](WriteResult saved) {
                auto actual = saved.note;
                const auto updated = actual.value(u"updated_time"_s).toLongLong();
                actual.remove(u"updated_time"_s);
                actual.remove(u"user_updated_time"_s);
                if (saved.status == WriteStatus::Confirmed && updated > time && actual == expected)
                    done(std::move(saved));
                else
                    done({WriteStatus::WriteUnconfirmed, {}, {}});
            });
        };
        request(
            credentials,
            u"folders/"_s + id,
            {},
            0,
            "PUT",
            QJsonObject::fromVariantMap(edits),
            [readBack](QJsonObject) {
                readBack();
            },
            [readBack](int) {
                readBack();
            });
    });
}

void Api::writePlannedCreate(PlannedCreate plan, bool confirmOnly, StillCurrent current, WriteDone done)
{
    const auto connection = credentials;
    const auto revision = libraryRevision;
    const auto stillCurrent = [this, current, revision]() {
        return current() && libraryRevision == revision;
    };
    if (plan.kind == CreateKind::Attachment) {
        storePlannedResource(std::move(plan), confirmOnly, stillCurrent, std::move(done));
        return;
    }

    const bool notebook = plan.kind == CreateKind::Notebook;
    const auto collection = notebook ? u"folders"_s : u"notes"_s;
    const QString path = collection + u'/' + plan.id;
    const auto &fields = notebook ? notebookWriteFields : noteFields;
    QJsonObject draft{{u"id"_s, plan.id}, {u"parent_id"_s, plan.parent}, {u"title"_s, plan.title}};
    if (!notebook)
        draft.insert(u"body"_s, plan.body);
    const auto unconfirmed = [done](int) {
        done({WriteStatus::WriteUnconfirmed, {}, tr("Joplin did not confirm the planned item.")});
    };
    const auto verify = [=](const QJsonObject &item) {
        const bool matches = notebook
            ? item[u"id"_s] == draft[u"id"_s] && item[u"title"_s] == draft[u"title"_s] && item[u"parent_id"_s] == draft[u"parent_id"_s]
                && item[u"updated_time"_s].toInteger() > 0 && item[u"deleted_time"_s].toInteger(-1) == 0 && item[u"encryption_applied"_s].toInteger(-1) == 0
                && item[u"is_shared"_s].toInteger() == 0 && item[u"share_id"_s].isString() && item[u"share_id"_s].toString().isEmpty()
            : matchesSavedNote(item, draft);
        if (!stillCurrent())
            unconfirmed(0);
        else if (matches)
            done({WriteStatus::Confirmed, notebook ? item.toVariantMap() : noteForReader(item), {}});
        else
            done({WriteStatus::RecoveryRequired, {}, tr("The planned item ID is occupied by a different Joplin item.")});
    };
    const auto post = [=, this]() {
        const auto readBack = [=, this](int writeStatus) {
            request(connection, path, fields, 0, "GET", {}, verify, [=](int readStatus) {
                if (readStatus == 404 && stillCurrent() && (writeStatus == 400 || writeStatus == 413 || writeStatus == 422)) {
                    done({writeStatus == 413 ? WriteStatus::PayloadTooLarge : WriteStatus::InvalidRequest, {}, requestFailureMessage(writeStatus)});
                } else {
                    unconfirmed(readStatus);
                }
            });
        };
        request(
            connection,
            collection,
            {},
            0,
            "POST",
            draft,
            [readBack](QJsonObject) {
                readBack(0);
            },
            readBack);
    };
    request(connection, path, fields, 0, "GET", {}, verify, [=, this](int status) {
        // Only a definitive absence permits another POST to the planned ID.
        if (status != 404 || !stillCurrent())
            unconfirmed(status);
        else if (notebook && plan.parent.isEmpty())
            post();
        else
            verifyNotebook(connection, plan.parent, stillCurrent, post, done, notebook);
    });
}

void Api::storePlannedResource(PlannedCreate plan, bool confirmOnly, StillCurrent current, WriteDone done)
{
    const auto connection = credentials;
    const QString path = u"resources/"_s + plan.id;
    const auto fields = u"id,title,mime,size,encryption_applied,encryption_blob_encrypted,share_id"_s;
    const WriteResult unconfirmed{WriteStatus::WriteUnconfirmed, {}, tr("Joplin did not confirm the planned attachment.")};
    const auto verify = [=, this](QJsonObject item) {
        if (!current()) {
            done(unconfirmed);
            return;
        }
        if (item[u"id"_s].toString() != plan.id || item[u"title"_s].toString() != plan.title || item[u"size"_s].toInteger(-1) != plan.dataSize()
            || item[u"encryption_applied"_s].toInteger(-1) != 0 || item[u"encryption_blob_encrypted"_s].toInteger(-1) != 0 || !item[u"share_id"_s].isString()
            || !item[u"share_id"_s].toString().isEmpty()) {
            done({WriteStatus::RecoveryRequired, {}, tr("The planned attachment does not match the stored Joplin item.")});
            return;
        }
        // Joplin infers its MIME type from the file. The API response retains the original part type.
        verifyResourceBytes(connection, plan, {{u"id"_s, plan.id}, {u"title"_s, plan.title}, {u"mime"_s, plan.mime}}, current, done);
    };
    request(connection, path, fields, 0, "GET", {}, verify, [=, this](int status) {
        if (status != 404 || confirmOnly || !current()) {
            done(unconfirmed);
            return;
        }
        std::unique_ptr<QFile> stream;
        if (plan.staged.file) {
            stream = std::make_unique<QFile>(plan.staged.file->fileName());
            if (!stream->open(QIODevice::ReadOnly)) {
                done(unconfirmed);
                return;
            }
        }
        auto *form = resourceForm(plan.data, plan.title, plan.mime, plan.extension, plan.id, stream.release());
        auto *reply = network.post(serviceRequest(connection, u"resources"_s, {}, 0), form);
        form->setParent(reply);
        connect(reply, &QNetworkReply::finished, this, [=, this]() {
            reply->deleteLater();
            if (!current()) {
                done(unconfirmed);
                return;
            }
            request(connection, path, fields, 0, "GET", {}, verify, [done, unconfirmed](int) {
                done(unconfirmed);
            });
        });
    });
}

void Api::verifyResourceBytes(const Credentials &connection, const PlannedCreate &plan, QVariantMap metadata, StillCurrent current, WriteDone done)
{
    auto *reply = network.get(serviceRequest(connection, u"resources/"_s + plan.id + u"/file"_s, {}, 0));
    reply->setReadBufferSize(64 * 1024);
    struct Comparison {
        QCryptographicHash digest{QCryptographicHash::Sha256};
        qint64 size = 0;
        bool mismatch = false;
    };
    const auto comparison = std::make_shared<Comparison>();
    const auto consume = [reply, comparison, size = plan.dataSize()]() {
        while (!comparison->mismatch && reply->bytesAvailable()) {
            const auto chunk = reply->read(64 * 1024);
            if (chunk.isEmpty())
                break;
            comparison->mismatch = chunk.size() > size - comparison->size;
            comparison->size += chunk.size();
            comparison->digest.addData(chunk);
        }
    };
    connect(reply, &QIODevice::readyRead, reply, [=]() {
        consume();
        if (comparison->mismatch)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [=]() {
        reply->deleteLater();
        consume();
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!current() || status / 100 != 2 || (reply->error() && !comparison->mismatch))
            done({WriteStatus::WriteUnconfirmed, {}, tr("Joplin did not confirm the attachment bytes.")});
        else if (comparison->mismatch || comparison->size != plan.dataSize() || comparison->digest.result() != plan.dataDigest())
            done({WriteStatus::RecoveryRequired, {}, tr("The planned attachment has different bytes in Joplin.")});
        else
            done({WriteStatus::Confirmed, metadata, {}});
    });
}

void Api::writeNote(NoteWrite write, StillCurrent current, WriteDone done)
{
    const auto connection = credentials;
    const auto revision = libraryRevision;
    const auto stillCurrent = [this, current, revision]() {
        return current() && libraryRevision == revision;
    };
    const auto unavailable = [done](int status) {
        done({status == 404 ? WriteStatus::ItemNotFound : WriteStatus::BackendUnavailable, {}, requestFailureMessage(status)});
    };
    const auto changed = [this, done]() {
        done({WriteStatus::LibraryChanged, {}, tr("The Joplin library changed before Faristol could save this note.")});
    };
    QJsonObject edits;
    for (const auto &field : {u"title"_s, u"body"_s}) {
        if (write.edits.contains(field))
            edits.insert(field, QJsonValue::fromVariant(write.edits.value(field)));
    }
    if (write.fromApi && write.edits.contains(u"parent_id"_s))
        edits.insert(u"parent_id"_s, QJsonValue::fromVariant(write.edits.value(u"parent_id"_s)));
    const auto title = edits.value(u"title"_s);
    const auto body = edits.value(u"body"_s);
    const bool creating = !write.fromApi && write.original.isEmpty();
    if ((!creating && write.id.isEmpty()) || edits.isEmpty() || (edits.contains(u"title"_s) && !title.isString())
        || (edits.contains(u"body"_s) && !body.isString()) || (creating && (!title.isString() || !body.isString()))) {
        done({WriteStatus::InvalidRequest, {}, tr("The draft is missing its original note or edited content.")});
        return;
    }
    if (creating) {
        createNote(write.notebook, std::move(edits), stillCurrent, std::move(done));
        return;
    }

    const QString path = u"notes/"_s + write.id;
    const auto unconfirmed = [this, done]() {
        done({WriteStatus::WriteUnconfirmed, {}, tr("Joplin did not confirm the save. Check the note in Joplin before retrying.")});
    };
    const auto preflight = [=, this]() {
        request(
            connection,
            path,
            noteFields,
            0,
            "GET",
            {},
            [=, this](QJsonObject head) {
                if (!stillCurrent()) {
                    changed();
                    return;
                }
                if (!validNoteDetails(head) || head[u"id"_s].toString() != write.id) {
                    done({WriteStatus::BackendUnavailable, {}, tr("The draft’s original note could not be verified in its notebook.")});
                    return;
                }
                const auto note = noteForReader(head);
                if (write.authorize) {
                    const auto status = write.authorize(note);
                    if (status != WriteStatus::Confirmed) {
                        done({status, {}, {}});
                        return;
                    }
                }
                if (!matchesRevision(write, note)) {
                    done({WriteStatus::StaleRevision,
                          {},
                          tr("This note changed in Joplin, so Faristol did not save it. Reload to see the current version. Your draft stays available.")});
                    return;
                }
                if (!editable(note)) {
                    done({WriteStatus::ReadOnly, {}, tr("Faristol cannot save this note. Edit it in Joplin Desktop.")});
                    return;
                }
                if (!write.fromApi && head[u"parent_id"_s].toString() != write.notebook) {
                    done({WriteStatus::StaleRevision, {}, tr("This note moved in Joplin. Reload to see the current version. Your draft stays available.")});
                    return;
                }
                auto expected = head;
                for (auto it = edits.constBegin(); it != edits.constEnd(); ++it)
                    expected.insert(it.key(), it.value());
                const auto confirm = [=, this]() {
                    request(
                        connection,
                        path,
                        noteFields,
                        0,
                        "GET",
                        {},
                        [=](QJsonObject saved) {
                            if (stillCurrent() && matchesSavedNote(saved, expected)
                                && saved[u"updated_time"_s].toInteger() > head[u"updated_time"_s].toInteger()) {
                                done({WriteStatus::Confirmed, noteForReader(saved), {}});
                            } else {
                                unconfirmed();
                            }
                        },
                        [unconfirmed](int) {
                            unconfirmed();
                        });
                };
                request(
                    connection,
                    path,
                    {},
                    0,
                    "PUT",
                    edits,
                    [confirm](QJsonObject) {
                        confirm();
                    },
                    [=](int status) {
                        if (status && status / 100 != 2 && status < 500)
                            unavailable(status);
                        else
                            confirm();
                    });
            },
            unavailable);
    };
    const auto destination = edits.value(u"parent_id"_s).toString();
    if (destination.isEmpty())
        preflight();
    else
        verifyNotebook(connection, destination, stillCurrent, preflight, done);
}

void Api::verifyNotebook(const Credentials &connection,
                         const QString &folder,
                         StillCurrent current,
                         std::function<void()> proceed,
                         WriteDone done,
                         bool notebookWrite)
{
    const auto fields = u"id,deleted_time,encryption_applied,share_id"_s;
    request(
        connection,
        u"folders/"_s + folder,
        notebookWrite ? QString(fields + u",is_shared"_s) : fields,
        0,
        "GET",
        {},
        [=, this](QJsonObject head) {
            if (!current()) {
                done({WriteStatus::LibraryChanged, {}, tr("The Joplin library changed before Faristol could save this note.")});
            } else if (folder.isEmpty() || head[u"id"_s].toString() != folder || head[u"deleted_time"_s].toInteger() != 0
                       || head[u"encryption_applied"_s].toInteger() != 0 || (notebookWrite && head[u"is_shared"_s].toInteger() != 0)
                       || !head[u"share_id"_s].toString().isEmpty()) {
                done({WriteStatus::InvalidParent, {}, tr("The draft’s notebook could not be verified in Joplin.")});
            } else {
                proceed();
            }
        },
        [this, done](int status) {
            done({status == 404 ? WriteStatus::InvalidParent : WriteStatus::BackendUnavailable, {}, requestFailureMessage(status)});
        });
}
bool Api::editable(const QVariantMap &note) const
{
    return note.value(u"editable"_s).toBool();
}

void Api::discardCreateDraft()
{
    submittedCreate = {};
}

int Api::connectedPort() const
{
    return credentials.port;
}

void Api::disconnectLibrary()
{
    connectingLibrary.reset();
    // A load that the disconnect drops ends here; its later pages are ignored (JOPL-0236).
    if (notesLoad) {
        notesLoad.reset();
        Q_EMIT loadProgress(false, 0, 0);
    }
    librarySync.reset();
    cancelRemoteSearch(0);
    cancelRemoteSearch(1);
    submittedCreate = {};
    // Keep the port: it is not secret, and the dialog offers it again.
    credentials.token.clear();
    ++libraryRevision;
}

void Api::createNote(const QString &folder, QJsonObject draft, StillCurrent current, WriteDone done)
{
    const bool retrying = !submittedCreate.isEmpty();
    const auto id = retrying ? submittedCreate[u"id"_s].toString() : QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex());
    draft.insert(u"id"_s, id);
    draft.insert(u"parent_id"_s, folder);

    const auto connection = credentials;
    auto unconfirmed = [this, done](int status) {
        const auto reason = status == 401 || status == 403
            ? tr("Joplin rejected the request. Check the authorization token and retry Save to confirm the new note.")
            : tr("Joplin did not confirm the new note. Retry Save to check its status.");
        done({WriteStatus::WriteUnconfirmed, {}, reason});
    };
    auto confirm = [this, done](const QJsonObject &note) {
        discardCreateDraft();
        done({WriteStatus::Confirmed, noteForReader(note), {}});
    };
    auto readBack = [=, this](const QJsonObject &expected, RequestFailure onFailure) {
        request(
            connection,
            u"notes/"_s + id,
            noteFields,
            0,
            "GET",
            {},
            [=](QJsonObject note) {
                if (current() && matchesSavedNote(note, expected))
                    confirm(note);
                else
                    unconfirmed(0);
            },
            onFailure);
    };
    auto write = [=, this]() {
        verifyNotebook(
            connection,
            folder,
            current,
            [=, this]() {
                submittedCreate = draft;
                request(
                    connection,
                    u"notes"_s,
                    {},
                    0,
                    "POST",
                    draft,
                    [=](QJsonObject) {
                        readBack(draft, unconfirmed);
                    },
                    unconfirmed);
            },
            done);
    };

    if (retrying) {
        // Compare with the last POST. The draft's text may have changed since that request.
        readBack(submittedCreate, [=](int status) {
            if (status == 404 && current())
                write();
            else
                unconfirmed(status);
        });
    } else {
        write();
    }
}
