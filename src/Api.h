#pragma once
#include "LibrarySource.h"
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <memory>

// The library source for Joplin's Web Clipper service on the loopback address.
class Api : public LibrarySource
{
    Q_OBJECT
public:
    Api();
    Q_INVOKABLE void connectLibrary(QString secret, int port, QString draftFolder = QString(), QString draftNote = QString());
    // Forgets the token and the connected library; replies to earlier requests are ignored.
    Q_INVOKABLE void disconnectLibrary();
    // The port of the last connection that succeeded. It is set before libraryReady.
    int connectedPort() const;
    void loadNote(QString id, int requestId) override;
    void previewNote(QString id, int requestId) override;
    void loadNotebook(QString id, int requestId) override;
    void retrySearchLoad() override;
    void saveNote(QString folder, QVariantMap original, QVariantMap edits) override;
    void discardCreateDraft() override;
    QString unconfirmedNote() const override;
    // Joplin's REST rows carry the `editable` flag that noteForReader sets.
    bool editable(const QVariantMap &note) const override;
    // Reads GET /resources/:id for the title and MIME type, then GET /resources/:id/file.
    void loadResource(QString id) override;
    // Sends POST /resources with the file and its title as multipart form data, as the Data API
    // expects, and checks that the reply describes a new resource.
    void createResource(QByteArray data, QVariantMap file, int requestId) override;
    // Checks the note whose save was not confirmed and the resource's notes, then sends
    // DELETE /resources/:id.
    void deleteUnlinkedResource(QString id, QString earlierNote) override;

protected:
    void listFolders(RowsReady ready, Failure failure) override;
    void listNotes(RowsReady ready, Failure failure) override;
    void searchBodies(QVariantList notes) override;
    void savePreflight(const QString &folder, const QString &id, qint64 version, std::function<void()> proceed) override;

private:
    struct Credentials {
        QString token;
        int port = 41184;
    };
    struct LibraryLoad {
        Credentials credentials;
        QString draftFolder;
        QString draftNote;
    };
    struct SearchLoad {
        QVariantList notes;
        QVariantList failed;
        QVariantMap bodies;
        QVariantList updated;
        QStringList removed;
        qsizetype next = 0;
        int inFlight = 0;
    };

    using Callback = std::function<void(QJsonObject)>;
    using RequestFailure = std::function<void(int)>;
    QNetworkAccessManager network;
    Credentials credentials;
    quint64 libraryRevision = 0;
    std::shared_ptr<LibraryLoad> connectingLibrary;
    std::shared_ptr<SearchLoad> searchLoad;
    QJsonObject submittedCreate;
    void createNote(const QString &folder, QJsonObject draft);
    void
    pages(const std::shared_ptr<LibraryLoad> &library, bool fetchingFolders, int page, std::shared_ptr<QVariantList> rows, RowsReady ready, Failure failure);
    void preflight(const Credentials &connection, const QString &folder, const QString &id, qint64 version, std::function<void()> proceed);
    void activateLibrary(const LibraryLoad &library, const QVariantList &folders, const QVariantList &notes);
    void loadSearchBodies(const std::shared_ptr<SearchLoad> &load);
    void flushSearchChanges(SearchLoad &load, bool finished);
    static bool indexSearchDetails(SearchLoad &load, const QVariantMap &row, const QJsonObject &note);
    void fetchNote(QString id, std::function<void(QVariantMap)> loaded, std::function<void(QString)> failed);
    void request(const Credentials &connection,
                 QString path,
                 QString fields,
                 int page,
                 QByteArray method,
                 QJsonObject data,
                 Callback done,
                 RequestFailure onFailure = {});
    // A request to the service at `path` with the token and, when set, `fields` and `page`.
    static QNetworkRequest serviceRequest(const Credentials &connection, const QString &path, const QString &fields, int page);
    static QString requestFailureMessage(int status);
    void requestFailed(int status);
};
