#pragma once

#include "FaristolApiMutation.h"
#include "FaristolServer.h"
#include <QObject>
#include <QPromise>
#include <QTimer>

class QSettings;

// Desktop API Server settings use this object to control the shared server.
class FaristolApiHost final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    Q_PROPERTY(QUrl listeningUrl READ listeningUrl NOTIFY statusChanged)
    Q_PROPERTY(bool listeningOnLoopback READ listeningOnLoopback NOTIFY statusChanged)
    // The listener of the last successful start, which the next launch uses (issue #41).
    Q_PROPERTY(QString storedAddress READ storedAddress NOTIFY statusChanged)
    Q_PROPERTY(int storedPort READ storedPort NOTIFY statusChanged)
    // The library of the last successful start, or empty.
    Q_PROPERTY(QString storedLibrary READ storedLibrary NOTIFY statusChanged)
    // True after a successful start stored a listener.
    Q_PROPERTY(bool listenerStored READ listenerStored NOTIFY statusChanged)
    // Whether the next launch starts the stored listener for the stored library (issue #60).
    Q_PROPERTY(bool startAtLaunch READ startAtLaunch WRITE setStartAtLaunch NOTIFY statusChanged)
    Q_PROPERTY(bool mcpEnabled READ mcpEnabled WRITE setMcpEnabled NOTIFY statusChanged)
    Q_PROPERTY(QUrl mcpUrl READ mcpUrl NOTIFY statusChanged)
    Q_PROPERTY(bool mcpConsentPending READ mcpConsentPending NOTIFY mcpConsentChanged)
    // The pending consent request, or an empty map: registered, name, clientId, root, notebook,
    // notesWrite, notebooksWrite and peer. root, notebook and the write flags hold the stored
    // grant of a registered client. notebook is the path of the root notebook, or "All notebooks".
    Q_PROPERTY(QVariantMap mcpConsentRequest READ mcpConsentRequest NOTIFY mcpConsentChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY statusChanged)
    Q_PROPERTY(QString refreshMessage READ refreshMessage NOTIFY statusChanged)
    Q_PROPERTY(QString currentLibrary READ currentLibrary NOTIFY libraryChanged)
    Q_PROPERTY(QString selectedLibrary READ selectedLibrary NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList notebooks READ notebooks NOTIFY notebooksChanged)
    Q_PROPERTY(QVariantList activity READ activity NOTIFY activityChanged)

public:
    FaristolApiHost(LibraryOperations &library, FaristolServerPaths paths, QSettings &preferences);

    bool running() const;
    QUrl listeningUrl() const;
    // True when the configured listener address is loopback. Before the first start() it is
    // true, because start() uses 127.0.0.1 when no address is given.
    bool listeningOnLoopback() const;
    // The stored listener address and port, or 127.0.0.1 and 8443 when none is stored.
    QString storedAddress() const;
    int storedPort() const;
    QString storedLibrary() const;
    bool listenerStored() const;
    // False while no listener is stored. Enabling it then is refused with an errorString.
    bool startAtLaunch() const;
    void setStartAtLaunch(bool enabled);
    bool mcpEnabled() const;
    void setMcpEnabled(bool enabled);
    QUrl mcpUrl() const;
    bool mcpConsentPending() const;
    QVariantMap mcpConsentRequest() const;
    QString errorString() const;
    QString refreshMessage() const;
    QString currentLibrary() const;
    QString selectedLibrary() const;
    QVariantList notebooks() const;
    QVariantList activity() const;

    Q_INVOKABLE QStringList localAddresses() const;
    Q_INVOKABLE bool selectCurrentLibrary();
    Q_INVOKABLE bool start(const QString &address = QString(), int port = 8443);
    // Starts with the last address and port that start() was given in this session or that a
    // successful start stored, or with start()'s defaults. The status icon's Start uses it
    // (issues #40 and #41).
    Q_INVOKABLE bool startWithLastSettings();
    // Stops the server for this session. The start-at-launch setting does not change (issue #60).
    Q_INVOKABLE void stop();
    Q_INVOKABLE bool copyMcpUrl() const;
    // Decides a public-client consent with the chosen notebook. An empty ID denies. A registered
    // client's consent is only denied here.
    Q_INVOKABLE void resolveMcpConsent(const QString &notebookId);
    // Approves a registered client's consent with the grant stored at this moment, or denies it.
    Q_INVOKABLE void resolveRegisteredMcpConsent(bool approve);
    Q_INVOKABLE QString exportConnectionSettings();
    Q_INVOKABLE bool saveConnectionSettings(const QUrl &destination);
    Q_INVOKABLE QVariantList registeredClients();
    Q_INVOKABLE QVariantMap createClient(const QString &name, const QString &notebookId, bool notesWrite = false, bool notebooksWrite = false);
    Q_INVOKABLE bool setClientGrant(const QString &id, const QString &notebookId, bool notesWrite, bool notebooksWrite);
    Q_INVOKABLE QVariantMap rotateClient(const QString &id);
    Q_INVOKABLE bool revokeClient(const QString &id);

    // Call on the owning thread when the mutation settles.
    void recordMutation(const FaristolApiMutation &mutation);

public Q_SLOTS:
    // Stops the server when the application quits. The stored settings do not change (issue #41).
    void stopForQuit();

Q_SIGNALS:
    void statusChanged();
    void mcpConsentChanged();
    void libraryChanged();
    void notebooksChanged();
    void clientsChanged();
    void activityChanged();

private:
    using Grant = FaristolClientCredentials::Grant;

    static QString libraryName(const QByteArray &identity);
    QByteArray activeLibraryIdentity() const;
    bool librarySelected() const;
    void checkLibrary();
    void stopServer();
    void rememberListener();
    void saveListenerSettings();
    void startStoredListener();
    std::optional<Grant> makeGrant(const QString &notebookId, bool notesWrite, bool notebooksWrite);
    QFuture<std::optional<Grant>> requestMcpConsent(const FaristolMcpOAuth::ConsentRequest &request);
    QVariantMap describeMcpConsent(const FaristolMcpOAuth::ConsentRequest &request) const;
    void finishMcpConsent(std::optional<Grant> grant = std::nullopt);
    void rememberConnectionExport(const QJsonObject &connection);

    LibraryOperations &m_library;
    FaristolHttpsListener m_listener;
    FaristolServer m_server;
    QSettings &m_preferences;
    bool m_mcpEnabled;
    QTimer m_mcpConsentTimer;
    std::optional<QPromise<std::optional<Grant>>> m_mcpConsent;
    QVariantMap m_mcpConsentRequest;
    QByteArray m_selectedIdentity;
    QHostAddress m_requestedAddress;
    quint16 m_requestedPort = 0;
    // The last start() request as given, which startWithLastSettings() retries (issue #40).
    QString m_requestedHost;
    bool m_startRequested = false;
    // The library to serve again after a launch, until the first listed library decides it (issue #41).
    QByteArray m_autoStartIdentity;
    QString m_error;
    QString m_refresh;
    QVariantList m_activity;
};
