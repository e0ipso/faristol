#pragma once

// A fake Joplin Server on loopback for tests of the Joplin Server library source.
//
// It is written only from docs/research/joplin-server-sync.md ("Fake server scope") and copies no
// Joplin Server code. It serves the session, item content, upload, delete and delta calls. Where
// the document marks a server detail as unverified (the delta `type` of a create or an update, the
// page size), the fixture picks a value and tests must not treat that value as Joplin Server
// behaviour.

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <memory>

class QHttpServer;
class QHttpServerRequest;
class QHttpServerResponse;
class QTcpServer;

namespace FaristolTest
{
class JoplinServerFixture : public QObject
{
    Q_OBJECT
    // The base URL, with no trailing slash. It keeps its port across setOnline(false) and back.
    Q_PROPERTY(QUrl url READ url CONSTANT)
    Q_PROPERTY(QString email MEMBER email)
    Q_PROPERTY(QString password MEMBER password)
    // The seeded items: one notebook and three notes in it.
    Q_PROPERTY(QString notebookId READ notebookId CONSTANT)
    Q_PROPERTY(QStringList noteIds READ noteIds CONSTANT)
    Q_PROPERTY(bool online READ online WRITE setOnline)
    // Every HTTP request that reached the server, sign-ins included.
    Q_PROPERTY(int requestCount READ requestCount)
    // Successful POST /api/sessions calls.
    Q_PROPERTY(int signInCount READ signInCount)

public:
    explicit JoplinServerFixture(QObject *parent = nullptr);
    ~JoplinServerFixture() override;

    // Listens on 127.0.0.1 with a free port. Returns false when it cannot.
    bool start();

    QUrl url() const;
    static QString notebookId();
    static QStringList noteIds();
    bool online() const;
    int requestCount() const;
    int signInCount() const;
    // Requests that did not send X-API-MIN-VERSION: 2.6.0.
    int requestsWithoutMinVersion() const;

    // Stores `content` as the item `name`, as a second client would.
    Q_INVOKABLE void editRemotely(const QString &name, const QString &content);
    // The first read after the next upload answers 503, as when the connection drops after a save.
    Q_INVOKABLE void failReadAfterNextUpload();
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
    // The stored bytes of the item `name` as UTF-8 text, or an empty string when it is missing.
    Q_INVOKABLE QString content(const QString &name) const;
    // The query string of the last upload of the item `name`, such as "share_id=<id>", or an empty
    // string when that upload had no query or no upload came.
    Q_INVOKABLE QString uploadQuery(const QString &name) const;

private:
    struct StoredItem {
        QByteArray content;
        qint64 updatedTime = 0;
        qint64 jopUpdatedTime = 0;
    };
    struct Change {
        QString name;
        int type = 0;
        qint64 updatedTime = 0;
        qint64 jopUpdatedTime = 0;
    };

    QHttpServerResponse handle(const QHttpServerRequest &request);
    QHttpServerResponse signIn(const QHttpServerRequest &request);
    QHttpServerResponse handleItem(const QHttpServerRequest &request, const QString &name, bool contentRoute);
    QHttpServerResponse delta(const QString &cursor) const;
    void store(const QString &name, const QByteArray &content);
    void remove(const QString &name);

    std::unique_ptr<QHttpServer> server;
    QTcpServer *listener = nullptr;
    quint16 port = 0;
    bool isOnline = false;
    QString email = QStringLiteral("reader@faristol.test");
    QString password = QStringLiteral("fixture-password");
    // The number of entries in one delta page. It is small, so tests see has_more.
    static constexpr int pageSize = 2;
    int requests = 0;
    int signIns = 0;
    int withoutMinVersion = 0;
    bool failReadAfterUpload = false;
    bool failNextRead = false;
    QSet<QByteArray> sessions;
    QHash<QString, StoredItem> items;
    // The query of the last upload of each item.
    QHash<QString, QString> uploadQueries;
    QList<Change> changes;
    qint64 time = 0;
};
} // namespace FaristolTest
