#pragma once

#include "FolioApiMutation.h"
#include "FolioServer.h"
#include <QObject>

class QSettings;

// Desktop API Server settings use this object to control the shared server.
class FolioApiHost final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    Q_PROPERTY(QUrl listeningUrl READ listeningUrl NOTIFY statusChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY statusChanged)
    Q_PROPERTY(QString refreshMessage READ refreshMessage NOTIFY statusChanged)
    Q_PROPERTY(QString currentLibrary READ currentLibrary NOTIFY libraryChanged)
    Q_PROPERTY(QString selectedLibrary READ selectedLibrary NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList notebooks READ notebooks NOTIFY notebooksChanged)
    Q_PROPERTY(QVariantList activity READ activity NOTIFY activityChanged)

public:
    FolioApiHost(LibraryOperations &library, FolioServerPaths paths, QSettings &preferences);

    bool running() const;
    QUrl listeningUrl() const;
    QString errorString() const;
    QString refreshMessage() const;
    QString currentLibrary() const;
    QString selectedLibrary() const;
    QVariantList notebooks() const;
    QVariantList activity() const;

    Q_INVOKABLE QStringList localAddresses() const;
    Q_INVOKABLE bool selectCurrentLibrary();
    Q_INVOKABLE bool start(const QString &address = QString(), int port = 8443);
    Q_INVOKABLE void stop();
    Q_INVOKABLE QString exportConnectionSettings();
    Q_INVOKABLE bool saveConnectionSettings(const QUrl &destination);
    Q_INVOKABLE QVariantList registeredClients();
    Q_INVOKABLE QVariantMap createClient(const QString &name, const QString &notebookId, bool notesWrite = false, bool notebooksWrite = false);
    Q_INVOKABLE bool setClientGrant(const QString &id, const QString &notebookId, bool notesWrite, bool notebooksWrite);
    Q_INVOKABLE QVariantMap rotateClient(const QString &id);
    Q_INVOKABLE bool revokeClient(const QString &id);

    // Call on the owning thread when the mutation settles.
    void recordMutation(const FolioApiMutation &mutation);

Q_SIGNALS:
    void statusChanged();
    void libraryChanged();
    void notebooksChanged();
    void clientsChanged();
    void activityChanged();

private:
    QByteArray activeLibraryIdentity() const;
    bool librarySelected() const;
    void checkLibrary();
    std::optional<FolioClientCredentials::Grant> makeGrant(const QString &notebookId, bool notesWrite, bool notebooksWrite);
    void rememberConnectionExport(const QJsonObject &connection);

    LibraryOperations &m_library;
    FolioHttpsListener m_listener;
    FolioServer m_server;
    QSettings &m_preferences;
    QByteArray m_selectedIdentity;
    QHostAddress m_requestedAddress;
    quint16 m_requestedPort = 0;
    QString m_error;
    QString m_refresh;
    QVariantList m_activity;
};
