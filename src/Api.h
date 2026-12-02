#pragma once
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantList>
#include <functional>
#include <memory>

class Api : public QObject
{
    Q_OBJECT
public:
    Api();
    Q_INVOKABLE void connectLibrary(QString secret, int port, QString draftFolder = QString(), QString draftNote = QString());
    // Forgets the token and the connected library; replies to earlier requests are ignored.
    Q_INVOKABLE void disconnectLibrary();
    Q_INVOKABLE void retrySearchLoad();
    Q_INVOKABLE void loadNote(QString id, int requestId);
    Q_INVOKABLE void previewNote(QString id, int requestId);
    Q_INVOKABLE void loadNotebook(QString id, int requestId);
    Q_INVOKABLE void saveNote(QString folder, QVariantMap original, QVariantMap edits);
    Q_INVOKABLE void discardCreateDraft();
    // Returns why Folio cannot open this sync folder, or an empty string. JOPL-0100 adds format checks.
    Q_INVOKABLE QString syncFolderProblem(const QString &path) const;
Q_SIGNALS:
    void libraryReady(QVariantList folders, QVariantList notes);
    void searchBodiesReady(QVariantMap bodies);
    // Notes whose details no longer match the library list: moved or renamed rows, and IDs Joplin no longer has.
    void searchNotesReconciled(QVariantList updated, QStringList removed);
    void searchLoadFinished(bool complete);
    void noteReady(int requestId, QVariantMap note);
    void noteOpenFailed(int requestId, QString reason);
    void notePreviewReady(int requestId, QVariantMap note);
    void notePreviewFailed(int requestId, QString reason);
    void notebookResolved(int requestId, QVariantMap notebook, QString reason);
    void saved(QVariantMap note);
    void failed(QString reason);

private:
    struct Credentials {
        QString token;
        int port = 41184;
    };
    struct LibraryLoad {
        Credentials credentials;
        QString draftFolder;
        QString draftNote;
        QVariantList folders;
        QVariantList notes;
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
    void pages(const std::shared_ptr<LibraryLoad> &library, bool fetchingFolders, int page);
    void activateLibrary(const LibraryLoad &library);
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
    static QString requestFailureMessage(int status);
    void requestFailed(int status);
};
