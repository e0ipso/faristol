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
    Q_INVOKABLE void loadNote(QString id);
    Q_INVOKABLE void saveNote(QString folder, QVariantMap original, QVariantMap edits);
    Q_INVOKABLE void discardCreateDraft();
Q_SIGNALS:
    void libraryReady(QVariantList folders, QVariantList notes);
    void noteReady(QVariantMap note);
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

    using Callback = std::function<void(QJsonObject)>;
    using RequestFailure = std::function<void(int)>;
    QNetworkAccessManager network;
    Credentials credentials;
    QJsonObject submittedCreate;
    void createNote(const QString &folder, QJsonObject draft);
    void pages(const std::shared_ptr<LibraryLoad> &library, bool fetchingFolders, int page);
    void activateLibrary(const LibraryLoad &library);
    void request(const Credentials &connection,
                 QString path,
                 QString fields,
                 int page,
                 QByteArray method,
                 QJsonObject data,
                 Callback done,
                 RequestFailure onFailure = {});
    void requestFailed(int status);
};
