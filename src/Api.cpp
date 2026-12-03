#include "Api.h"
#include <QDir>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrlQuery>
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
const auto notebookFields = u"id,parent_id,title,icon,created_time,updated_time"_s;
const QStringList noteListFields{u"id"_s, u"parent_id"_s, u"title"_s, u"created_time"_s, u"updated_time"_s, u"is_todo"_s, u"deleted_time"_s};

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

bool matchesSavedNote(const QJsonObject &note, const QJsonObject &expected)
{
    return validNoteDetails(note) && note[u"id"_s] == expected[u"id"_s] && note[u"parent_id"_s] == expected[u"parent_id"_s]
        && note[u"title"_s] == expected[u"title"_s] && note[u"body"_s] == expected[u"body"_s]
        && note[u"updated_time"_s].toInteger() >= expected[u"updated_time"_s].toInteger() && note[u"markup_language"_s].toInteger() == 1
        && note[u"encryption_applied"_s].toInteger() == 0 && note[u"is_locked"_s].toInteger() == 0 && note[u"deleted_time"_s].toInteger() == 0;
}

QVariantMap noteForReader(const QJsonObject &note)
{
    const bool valid = validNoteDetails(note);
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
        listLibrary(
            [this, library](QVariantList folders, QVariantList notes) {
                connectingLibrary.reset();
                activateLibrary(*library, folders, notes);
            },
            [this, library](QString reason) {
                connectingLibrary.reset();
                Q_EMIT failed(reason);
            });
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
    auto req = serviceRequest(connection, path, fields, page);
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
QNetworkRequest Api::serviceRequest(const Credentials &connection, const QString &path, const QString &fields, int page)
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
                download = std::make_shared<QTemporaryFile>(QDir::tempPath() + u"/joplin-folio-download-XXXXXX"_s);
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
                    Q_EMIT resourceFailed(id, title, tr("Folio cannot make a copy of this attachment to show it."));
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
    const auto title = file.value(u"title"_s).toString();
    const auto mime = file.value(u"mime"_s).toString();
    auto *form = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart props;
    props.setHeader(QNetworkRequest::ContentDispositionHeader, u"form-data; name=\"props\""_s);
    props.setBody(QJsonDocument(QJsonObject{{u"title"_s, title}}).toJson(QJsonDocument::Compact));
    form->append(props);
    QHttpPart content;
    // The Data API takes the file extension from this name and the title from the props. The
    // name is plain ASCII, so header encoding never changes it.
    static const QRegularExpression asciiExtension(u"^[A-Za-z0-9]{1,16}$"_s);
    const auto extension = file.value(u"extension"_s).toString();
    const auto name = asciiExtension.match(extension).hasMatch() ? u"attachment."_s + extension : u"attachment"_s;
    content.setHeader(QNetworkRequest::ContentDispositionHeader, QString(u"form-data; name=\"data\"; filename=\""_s + name + u'"'));
    content.setHeader(QNetworkRequest::ContentTypeHeader, mime.isEmpty() ? u"application/octet-stream"_s : mime);
    content.setBody(data);
    form->append(content);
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

void Api::deleteUnlinkedResource(QString id, QString earlierNote)
{
    const auto revision = libraryRevision;
    const auto connection = credentials;
    // A create that Folio could not confirm may have stored a note that links the resource: the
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
void Api::listFolders(RowsReady ready, Failure failure)
{
    pages(connectingLibrary, true, 1, std::make_shared<QVariantList>(), std::move(ready), std::move(failure));
}
void Api::listNotes(RowsReady ready, Failure failure)
{
    pages(connectingLibrary, false, 1, std::make_shared<QVariantList>(), std::move(ready), std::move(failure));
}
void Api::pages(const std::shared_ptr<LibraryLoad> &library,
                bool fetchingFolders,
                int page,
                std::shared_ptr<QVariantList> rows,
                RowsReady ready,
                Failure failure)
{
    if (!library)
        return;
    const QString fields = fetchingFolders ? notebookFields : noteListFields.join(u',');
    request(
        library->credentials,
        fetchingFolders ? u"folders"_s : u"notes"_s,
        fields,
        page,
        "GET",
        {},
        [this, library, fetchingFolders, page, rows, ready, failure](QJsonObject obj) {
            if (connectingLibrary != library)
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
                rows->append(row.toVariantMap());
            }
            if (obj[u"has_more"_s].toBool())
                pages(library, fetchingFolders, page + 1, rows, ready, failure);
            else
                ready(*rows);
        },
        [this, library, failure](int status) {
            if (connectingLibrary != library)
                return;
            failure(requestFailureMessage(status));
        });
}
void Api::activateLibrary(const LibraryLoad &library, const QVariantList &folders, const QVariantList &notes)
{
    if (!library.draftFolder.isEmpty()) {
        const bool hasFolder = std::any_of(folders.cbegin(), folders.cend(), [&library](const QVariant &row) {
            return row.toMap().value(u"id"_s).toString() == library.draftFolder;
        });
        const bool hasNote = library.draftNote.isEmpty() || std::any_of(notes.cbegin(), notes.cend(), [&library](const QVariant &row) {
                                 const auto note = row.toMap();
                                 return note.value(u"id"_s).toString() == library.draftNote && note.value(u"parent_id"_s).toString() == library.draftFolder;
                             });
        if (!hasFolder || !hasNote) {
            Q_EMIT failed(tr("The draft’s original note or notebook is missing from this Joplin library. Open the original profile in Joplin and try again."));
            return;
        }
    }
    credentials = library.credentials;
    ++libraryRevision;
    // Replies for the previous library's search index are ignored from here on.
    searchLoad.reset();
    Q_EMIT libraryReady(folders, notes);
    searchBodies(notes);
}
void Api::searchBodies(QVariantList notes)
{
    auto load = std::make_shared<SearchLoad>();
    load->notes = std::move(notes);
    searchLoad = load;
    loadSearchBodies(load);
}
void Api::retrySearchLoad()
{
    if (!searchLoad || searchLoad->inFlight || searchLoad->failed.isEmpty())
        return;
    auto load = std::make_shared<SearchLoad>();
    load->notes = std::move(searchLoad->failed);
    searchLoad = load;
    loadSearchBodies(load);
}
void Api::loadSearchBodies(const std::shared_ptr<SearchLoad> &load)
{
    if (searchLoad != load)
        return;

    // Leave room for interactive reads and writes on the same connection.
    constexpr int parallelRequests = 4;
    const bool finished = !load->inFlight && load->next == load->notes.size();
    flushSearchChanges(*load, finished);
    if (finished) {
        load->notes.clear();
        load->next = 0;
        Q_EMIT searchLoadFinished(load->failed.isEmpty());
        return;
    }

    while (load->inFlight < parallelRequests && load->next < load->notes.size()) {
        const auto row = load->notes[load->next++].toMap();
        const auto id = row.value(u"id"_s).toString();
        ++load->inFlight;
        auto finish = [this, load, row](bool failed) {
            if (searchLoad != load)
                return;
            if (failed)
                load->failed.append(row);
            --load->inFlight;
            loadSearchBodies(load);
        };
        request(
            credentials,
            u"notes/"_s + id,
            noteFields,
            0,
            "GET",
            {},
            [this, load, row, finish](QJsonObject note) {
                if (searchLoad != load)
                    return;
                finish(!indexSearchDetails(*load, row, note));
            },
            [this, load, id, finish](int status) {
                if (searchLoad != load)
                    return;
                // Joplin answers 404 once a note is permanently deleted, so retrying cannot recover it.
                const bool deleted = status == 404 && !id.isEmpty();
                if (deleted)
                    load->removed.append(id);
                finish(!deleted);
            });
    }
}
bool Api::indexSearchDetails(SearchLoad &load, const QVariantMap &row, const QJsonObject &note)
{
    const auto id = row.value(u"id"_s).toString();
    if (id.isEmpty() || note[u"id"_s] != QJsonValue(id) || !validNoteDetails(note)
        || note[u"updated_time"_s].toInteger() < row.value(u"updated_time"_s).toLongLong())
        return false;
    // The note moved or was renamed after the library list was read; the details are the current state.
    if (note[u"parent_id"_s].toString() != row.value(u"parent_id"_s).toString() || note[u"title"_s].toString() != row.value(u"title"_s).toString()) {
        QVariantMap current;
        for (const auto &field : noteListFields) {
            // A missing field keeps the listed value instead of replacing it with null.
            if (note.contains(field))
                current.insert(field, note[field].toVariant());
        }
        load.updated.append(current);
    }
    if (!note[u"deleted_time"_s].toInteger()) {
        const auto readable = noteForReader(note);
        if (readable.contains(u"body"_s))
            load.bodies.insert(id, searchBodyEntry(readable));
    }
    return true;
}
void Api::flushSearchChanges(SearchLoad &load, bool finished)
{
    constexpr qsizetype batchSize = 16;
    const auto pending = load.bodies.size() + load.updated.size() + load.removed.size();
    if (!pending || (!finished && pending < batchSize))
        return;
    // Rows first, so the bodies that follow belong to notes with their current notebook.
    if (!load.updated.isEmpty() || !load.removed.isEmpty())
        Q_EMIT searchNotesReconciled(std::exchange(load.updated, {}), std::exchange(load.removed, {}));
    if (!load.bodies.isEmpty())
        Q_EMIT searchBodiesReady(std::exchange(load.bodies, {}));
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
        notebookFields + u",deleted_time"_s,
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
    if ((!creating && id.isEmpty()) || change.isEmpty() || !expected[u"title"_s].isString() || !expected[u"body"_s].isString()) {
        Q_EMIT failed(tr("The draft is missing its original note or edited content."));
        return;
    }
    if (creating) {
        createNote(folder, change);
        return;
    }
    expected.insert(u"parent_id"_s, folder);

    auto unconfirmed = [this]() {
        Q_EMIT failed(tr("Joplin did not confirm the save. Check the note in Joplin before retrying."));
    };
    auto confirmByReading = [this, connection, id, expected, unconfirmed, version]() {
        request(
            connection,
            u"notes/"_s + id,
            noteFields,
            0,
            "GET",
            {},
            [this, expected, unconfirmed, version](QJsonObject note) {
                if (matchesSavedNote(note, expected) && note[u"updated_time"_s].toInteger() > version)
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
            u"notes/"_s + id,
            {},
            0,
            "PUT",
            change,
            [=, this](QJsonObject note) {
                if (matchesSavedNote(note, expected))
                    Q_EMIT saved(noteForReader(note));
                else
                    confirmByReading();
            },
            [=, this](int status) {
                if (status && status / 100 != 2 && status < 500)
                    requestFailed(status);
                else
                    confirmByReading();
            });
    };
    preflight(connection, folder, id, version, write);
}
void Api::savePreflight(const QString &folder, const QString &id, qint64 version, std::function<void()> proceed)
{
    preflight(credentials, folder, id, version, std::move(proceed));
}
void Api::preflight(const Credentials &connection, const QString &folder, const QString &id, qint64 version, std::function<void()> proceed)
{
    if (id.isEmpty()) {
        request(connection, u"folders/"_s + folder, u"id,deleted_time"_s, 0, "GET", {}, [this, folder, proceed](QJsonObject head) {
            if (folder.isEmpty() || head[u"id"_s].toString() != folder || head[u"deleted_time"_s].toInteger() != 0) {
                Q_EMIT failed(tr("The draft’s original notebook could not be verified in Joplin."));
                return;
            }
            proceed();
        });
        return;
    }
    request(connection, u"notes/"_s + id, u"id,parent_id,updated_time,deleted_time"_s, 0, "GET", {}, [this, folder, id, version, proceed](QJsonObject head) {
        if (folder.isEmpty() || head[u"id"_s].toString() != id || head[u"parent_id"_s].toString() != folder || head[u"deleted_time"_s].toInteger() != 0) {
            Q_EMIT failed(tr("The draft’s original note could not be verified in its notebook."));
            return;
        }
        if (version <= 0 || head[u"updated_time"_s].toInteger() != version) {
            Q_EMIT saveConflict(tr("This note changed in Joplin, so Folio did not save it. Reload to see the current version. Your draft stays available."));
            return;
        }
        proceed();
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
    searchLoad.reset();
    submittedCreate = {};
    // Keep the port: it is not secret, and the dialog offers it again.
    credentials.token.clear();
    ++libraryRevision;
}

void Api::createNote(const QString &folder, QJsonObject draft)
{
    const bool retrying = !submittedCreate.isEmpty();
    const auto id = retrying ? submittedCreate[u"id"_s].toString() : QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex());
    draft.insert(u"id"_s, id);
    draft.insert(u"parent_id"_s, folder);

    const auto connection = credentials;
    auto unconfirmed = [this](int status) {
        if (status == 401 || status == 403)
            Q_EMIT failed(tr("Joplin rejected the request. Check the authorization token and retry Save to confirm the new note."));
        else
            Q_EMIT failed(tr("Joplin did not confirm the new note. Retry Save to check its status."));
    };
    auto confirm = [this](const QJsonObject &note) {
        discardCreateDraft();
        Q_EMIT saved(noteForReader(note));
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
                if (matchesSavedNote(note, expected))
                    confirm(note);
                else
                    unconfirmed(0);
            },
            onFailure);
    };
    auto write = [=, this]() {
        preflight(connection, folder, {}, 0, [=, this]() {
            submittedCreate = draft;
            request(
                connection,
                u"notes"_s,
                {},
                0,
                "POST",
                draft,
                [=](QJsonObject note) {
                    if (matchesSavedNote(note, draft))
                        confirm(note);
                    else
                        readBack(draft, unconfirmed);
                },
                unconfirmed);
        });
    };

    if (retrying) {
        // Compare with the last POST. The draft's text may have changed since that request.
        readBack(submittedCreate, [=](int status) {
            if (status == 404)
                write();
            else
                unconfirmed(status);
        });
    } else {
        write();
    }
}
