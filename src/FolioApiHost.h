#pragma once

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

public:
    FolioApiHost(LibraryOperations &library, FolioServerPaths paths, QSettings &preferences);

    bool running() const;
    QUrl listeningUrl() const;
    QString errorString() const;
    QString refreshMessage() const;

    Q_INVOKABLE bool start(const QString &address = QString(), int port = 8443);
    Q_INVOKABLE void stop();
    Q_INVOKABLE QString exportConnectionSettings();
    Q_INVOKABLE QVariantList registeredClients();
    Q_INVOKABLE QVariantMap createClient(const QString &name, const QString &notebookId = {});
    Q_INVOKABLE QVariantMap rotateClient(const QString &id);
    Q_INVOKABLE bool revokeClient(const QString &id);

Q_SIGNALS:
    void statusChanged();

private:
    FolioHttpsListener m_listener;
    FolioServer m_server;
    QSettings &m_preferences;
    QHostAddress m_requestedAddress;
    quint16 m_requestedPort = 0;
    QString m_error;
    QString m_refresh;
};
