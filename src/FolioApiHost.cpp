#include "FolioApiHost.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSettings>
#include <limits>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
const auto lastExportKey = u"ApiServer/lastConnectionExport"_s;

QByteArray certificateFingerprint(const QJsonObject &connection)
{
    return QCryptographicHash::hash(connection.value(u"certificate"_s).toString().toLatin1(), QCryptographicHash::Sha256);
}
} // namespace

FolioApiHost::FolioApiHost(LibraryOperations &library, FolioServerPaths paths, QSettings &preferences)
    : m_server(library, m_listener, {}, std::move(paths))
    , m_preferences(preferences)
{
}

bool FolioApiHost::running() const
{
    return m_server.isRunning();
}

QUrl FolioApiHost::listeningUrl() const
{
    return m_listener.listeningUrl();
}

QString FolioApiHost::errorString() const
{
    return m_error;
}

QString FolioApiHost::refreshMessage() const
{
    return m_refresh;
}

bool FolioApiHost::start(const QString &address, int port)
{
    const auto host = address.trimmed();
    const auto requested = host.isEmpty() ? QHostAddress(QHostAddress::LocalHost) : QHostAddress(host);
    if (running() && requested == m_requestedAddress && requested.scopeId() == m_requestedAddress.scopeId() && port == m_requestedPort)
        return true;

    m_server.stop();
    m_refresh.clear();
    if (port < 0 || port > std::numeric_limits<quint16>::max()) {
        m_error =
            tr("Choose an HTTPS port between 1 and 65535, or use 0 to let "
               "Folio choose an available port.");
    } else {
        m_requestedAddress = requested;
        m_requestedPort = static_cast<quint16>(port);
        m_error = m_server.start({m_requestedAddress, m_requestedPort});
    }

    if (running()) {
        const auto previous = m_preferences.value(lastExportKey).toMap();
        if (!previous.isEmpty()) {
            const auto current = m_listener.connectionSettings();
            const auto urlChanged = previous.value(u"url"_s).toString() != current.value(u"url"_s).toString();
            const auto certificateChanged = previous.value(u"fingerprint"_s).toByteArray() != certificateFingerprint(current);
            if (urlChanged && certificateChanged)
                m_refresh =
                    tr("The HTTPS URL and certificate changed. Export "
                       "connection settings again and update both the URL and "
                       "trusted certificate in each agent.");
            else if (urlChanged)
                m_refresh =
                    tr("The HTTPS URL changed. Export connection settings "
                       "again and update the URL in each agent.");
            else if (certificateChanged)
                m_refresh =
                    tr("The HTTPS certificate changed. Export connection settings "
                       "again and replace the trusted certificate in each agent.");
        }
    }
    Q_EMIT statusChanged();
    return running();
}

void FolioApiHost::stop()
{
    m_server.stop();
    m_error.clear();
    m_refresh.clear();
    Q_EMIT statusChanged();
}

QString FolioApiHost::exportConnectionSettings()
{
    const auto connection = m_listener.connectionSettings();
    if (connection.isEmpty()) {
        m_error = tr("Start the API server before exporting connection settings.");
        Q_EMIT statusChanged();
        return {};
    }

    m_preferences.setValue(lastExportKey,
                           QVariantMap{{u"url"_s, connection.value(u"url"_s).toString()}, {u"fingerprint"_s, certificateFingerprint(connection)}});
    m_preferences.sync();
    m_error = m_preferences.status() == QSettings::NoError ? QString()
                                                           : tr("Could not save the export record. Check that Folio's "
                                                                "settings are writable.");
    Q_EMIT statusChanged();
    return QString::fromUtf8(QJsonDocument(connection).toJson());
}

QVariantList FolioApiHost::registeredClients()
{
    const auto clients = m_server.clientCredentials().clients(m_error);
    Q_EMIT statusChanged();
    return clients;
}

QVariantMap FolioApiHost::createClient(const QString &name, const QString &notebookId)
{
    const auto client =
        notebookId.isEmpty() ? m_server.clientCredentials().createClient(name, m_error) : m_server.createScopedClient(name, notebookId, m_error);
    Q_EMIT statusChanged();
    return client;
}

QVariantMap FolioApiHost::rotateClient(const QString &id)
{
    const auto client = m_server.clientCredentials().rotateClient(id, m_error);
    Q_EMIT statusChanged();
    return client;
}

bool FolioApiHost::revokeClient(const QString &id)
{
    const auto revoked = m_server.clientCredentials().revokeClient(id, m_error);
    Q_EMIT statusChanged();
    return revoked;
}
