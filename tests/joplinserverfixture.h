#pragma once

// A fake Joplin Server on loopback for tests of the Joplin Server library source.
//
// It is written only from docs/research/joplin-server-sync.md ("Fake server scope") and copies no
// Joplin Server code. It serves the session, item, children and delta calls that the document
// lists, and the test controls that it names. It has no locks, batch, share, ping or Joplin Cloud
// routes. Where the document marks a server detail as unverified (the delta `type` of a create
// or an update, the status of `resyncRequired` and `isReadOnly`, the page size), the fixture picks
// a value and tests must not treat that value as Joplin Server behaviour.

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <memory>

class QHttpServer;
class QHttpServerRequest;
class QHttpServerResponse;
class QTcpServer;
class QTcpSocket;

namespace FaristolTest
{
class JoplinServerFixture : public QObject
{
    Q_OBJECT
    // The base URL, with no trailing slash. It keeps its port across setOnline(false) and back.
    Q_PROPERTY(QUrl url READ url CONSTANT)
    Q_PROPERTY(QString email MEMBER email)
    Q_PROPERTY(QString password MEMBER password)
    Q_PROPERTY(QString userId READ userId CONSTANT)
    // The seeded items: one notebook, three notes in it, and one resource with its blob.
    Q_PROPERTY(QString notebookId READ notebookId CONSTANT)
    Q_PROPERTY(QStringList noteIds READ noteIds CONSTANT)
    Q_PROPERTY(QString resourceId READ resourceId CONSTANT)
    // The number of entries in one delta or children page. It is small, so tests see has_more.
    Q_PROPERTY(int pageSize MEMBER pageSize)
    Q_PROPERTY(bool online READ online WRITE setOnline)
    // Every HTTP request that reached the server, sign-ins included.
    Q_PROPERTY(int requestCount READ requestCount)
    // Successful POST /api/sessions calls.
    Q_PROPERTY(int signInCount READ signInCount)
    // Requests that did not send X-API-MIN-VERSION: 2.6.0.
    Q_PROPERTY(int requestsWithoutMinVersion READ requestsWithoutMinVersion)

public:
    explicit JoplinServerFixture(QObject *parent = nullptr);
    ~JoplinServerFixture() override;

    // Listens on 127.0.0.1 with a free port. Returns false when it cannot.
    bool start();

    QUrl url() const;
    QString userId() const;
    static QString notebookId();
    static QStringList noteIds();
    static QString resourceId();
    bool online() const;
    int requestCount() const;
    int signInCount() const;
    int requestsWithoutMinVersion() const;

    // Stores `content` as the item `name` (for example `<id>.md` or `.resource/<id>`), as a
    // second client would. It updates the times and adds a delta entry.
    Q_INVOKABLE void editRemotely(const QString &name, const QString &content);
    // Gives the note `<noteId>.md` a new title and body, with `updated_time` set to now, as a
    // second client would. Returns false when the note is missing or is not a note item.
    Q_INVOKABLE bool editNoteRemotely(const QString &noteId, const QString &title, const QString &body);
    // Deletes the item `name` as a second client would. The delta lists it with type 3.
    Q_INVOKABLE void deleteRemotely(const QString &name);
    // Ends every session. The next call with an old X-API-AUTH gets 403.
    Q_INVOKABLE void expireSession();
    // Offline closes the listening socket and every open connection, so a client sees a network
    // error. Online listens again on the same port.
    Q_INVOKABLE void setOnline(bool value);
    // The next `count` requests get `status` (5xx) with a JSON `error`.
    Q_INVOKABLE void failNextRequests(int count, int status = 503);
    // The next item upload gets `status` and, when `code` is not empty, a JSON `code`, such as
    // 413 or `isReadOnly`. The item does not change.
    Q_INVOKABLE void rejectNextUpload(int status, const QString &code = {});
    // The next item upload answers 200 with metadata, but the item does not change, as when the
    // upload of another client replaces it at once.
    Q_INVOKABLE void ignoreNextUpload();
    // The next item upload is stored and answered as usual, and the request after it gets
    // `status` (5xx), as when the server stores an upload but the client cannot read it back.
    Q_INVOKABLE void failRequestAfterNextUpload(int status = 503);
    // Rewrites info.json with `e2ee.value` set to `enabled`.
    Q_INVOKABLE void setEndToEndEncryption(bool enabled);
    // Drops the delta history. Every cursor given out before fails with `resyncRequired`.
    Q_INVOKABLE void invalidateCursors();

    // The stored bytes of the item `name` as UTF-8 text, or an empty string when it is missing.
    Q_INVOKABLE QString content(const QString &name) const;
    Q_INVOKABLE bool hasItem(const QString &name) const;
    // The `share_id` query value of the last upload of `name`.
    Q_INVOKABLE QString shareId(const QString &name) const;
    // The server `updated_time` of `name`, in milliseconds, or 0 when it is missing.
    Q_INVOKABLE double updatedTime(const QString &name) const;
    Q_INVOKABLE QStringList itemNames() const;

    QByteArray rawContent(const QString &name) const;

private:
    struct StoredItem {
        QByteArray content;
        qint64 updatedTime = 0;
        qint64 jopUpdatedTime = 0;
        QString shareId;
    };
    struct Change {
        QString name;
        int type = 0;
        qint64 updatedTime = 0;
        qint64 jopUpdatedTime = 0;
    };

    void seed();
    QHttpServerResponse handle(const QHttpServerRequest &request);
    QHttpServerResponse signIn(const QHttpServerRequest &request);
    QHttpServerResponse handleItem(const QHttpServerRequest &request, const QString &name, bool contentRoute);
    QHttpServerResponse upload(const QHttpServerRequest &request, const QString &name);
    QHttpServerResponse delta(const QString &cursor) const;
    QHttpServerResponse children(const QString &cursor) const;
    void store(const QString &name, const QByteArray &content, const QString &shareId);
    void remove(const QString &name);
    qint64 nextTime();
    QString cursorAt(qsizetype index) const;
    qsizetype cursorIndex(const QString &cursor) const;

    std::unique_ptr<QHttpServer> server;
    QTcpServer *listener = nullptr;
    quint16 port = 0;
    bool isOnline = false;
    QString email = QStringLiteral("reader@faristol.test");
    QString password = QStringLiteral("fixture-password");
    int pageSize = 2;
    int requests = 0;
    int signIns = 0;
    int withoutMinVersion = 0;
    int failuresLeft = 0;
    int failureStatus = 503;
    int uploadRejectStatus = 0;
    QString uploadRejectCode;
    bool uploadIgnored = false;
    int failureAfterUpload = 0;
    QSet<QByteArray> sessions;
    QHash<QString, StoredItem> items;
    QList<Change> changes;
    int cursorGeneration = 0;
    qint64 time = 0;
};
} // namespace FaristolTest
