#include "FaristolApiHost.h"
#include "LibraryOperations.h"
#include <QClipboard>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QPointer>
#include <QSaveFile>
#include <QSettings>
#include <algorithm>
#include <limits>
#include <utility>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace
{
const auto lastExportKey = u"ApiServer/lastConnectionExport"_s;
const auto mcpEnabledKey = u"ApiServer/mcpEnabled"_s;
constexpr qsizetype maxActivityEntries = 20;

bool isItemId(const QString &value)
{
    const auto hex = value.toLatin1();
    return hex.size() == 32 && QString::fromLatin1(QByteArray::fromHex(hex).toHex()) == value;
}

QByteArray certificateFingerprint(const QJsonObject &connection)
{
    return QCryptographicHash::hash(connection.value(u"certificate"_s).toString().toLatin1(), QCryptographicHash::Sha256);
}
} // namespace

FaristolApiHost::FaristolApiHost(LibraryOperations &library, FaristolServerPaths paths, QSettings &preferences)
    : m_library(library)
    , m_listener(
          [host = QPointer<FaristolApiHost>(this)](const FaristolApiMutation &mutation) {
              if (host)
                  host->recordMutation(mutation);
          },
          FaristolMcpOAuth::Configuration{
              {u"faristol-local-client"_s, tr("Local MCP client"), QUrl(u"http://127.0.0.1:49152/callback"_s)},
              [this](const FaristolMcpOAuth::Registration &) {
                  return requestMcpConsent();
              },
          })
    , m_server(library, m_listener, {}, std::move(paths))
    , m_preferences(preferences)
    , m_mcpEnabled(preferences.value(mcpEnabledKey, false).toBool())
{
    m_listener.setMcpEnabled(m_mcpEnabled);
    m_mcpConsentTimer.setSingleShot(true);
    connect(&m_mcpConsentTimer, &QTimer::timeout, this, [this] {
        finishMcpConsent();
    });
    connect(&library, &LibraryOperations::sourceChanged, this, &FaristolApiHost::checkLibrary);
    connect(&library, &LibraryOperations::libraryReady, this, &FaristolApiHost::checkLibrary);
    connect(&library, &LibraryOperations::libraryListed, this, &FaristolApiHost::checkLibrary);
    connect(library.notebooks(), &LibraryModel::revisionChanged, this, &FaristolApiHost::notebooksChanged);
}

bool FaristolApiHost::running() const
{
    return m_server.isRunning();
}

QUrl FaristolApiHost::listeningUrl() const
{
    return m_listener.listeningUrl();
}

bool FaristolApiHost::mcpEnabled() const
{
    return m_mcpEnabled;
}

void FaristolApiHost::setMcpEnabled(bool enabled)
{
    if (m_mcpEnabled == enabled)
        return;

    m_mcpEnabled = enabled;
    m_listener.setMcpEnabled(enabled);
    if (!enabled)
        finishMcpConsent();

    m_preferences.setValue(mcpEnabledKey, enabled);
    m_preferences.sync();
    m_error = m_preferences.status() == QSettings::NoError ? QString() : tr("Could not save the MCP setting. Check that Faristol's settings are writable.");
    Q_EMIT statusChanged();
}

QUrl FaristolApiHost::mcpUrl() const
{
    return m_listener.mcpUrl();
}

bool FaristolApiHost::copyMcpUrl() const
{
    const auto url = mcpUrl();
    if (url.isEmpty())
        return false;
    QGuiApplication::clipboard()->setText(url.toString(QUrl::FullyEncoded));
    return true;
}

bool FaristolApiHost::mcpConsentPending() const
{
    return m_mcpConsent.has_value();
}

QFuture<std::optional<FaristolApiHost::Grant>> FaristolApiHost::requestMcpConsent()
{
    if (mcpUrl().isEmpty() || !librarySelected() || !m_library.apiMetadataReady() || mcpConsentPending())
        return QtFuture::makeReadyValueFuture(std::optional<Grant>());

    m_mcpConsent.emplace();
    m_mcpConsent->start();
    auto future = m_mcpConsent->future();
    m_mcpConsentTimer.start(90s);
    Q_EMIT mcpConsentChanged();
    return future;
}

void FaristolApiHost::resolveMcpConsent(const QString &notebookId)
{
    if (!mcpConsentPending())
        return;
    finishMcpConsent(notebookId.isEmpty() || mcpUrl().isEmpty() ? std::nullopt : makeGrant(notebookId, false, false));
}

void FaristolApiHost::finishMcpConsent(std::optional<Grant> grant)
{
    if (!m_mcpConsent)
        return;
    m_mcpConsentTimer.stop();
    auto promise = std::move(*m_mcpConsent);
    m_mcpConsent.reset();
    promise.addResult(std::move(grant));
    promise.finish();
    Q_EMIT mcpConsentChanged();
}

QString FaristolApiHost::errorString() const
{
    return m_error;
}

QString FaristolApiHost::refreshMessage() const
{
    return m_refresh;
}

QByteArray FaristolApiHost::activeLibraryIdentity() const
{
    const auto *source = m_library.activeSource();
    return source ? source->mutationIdentity() : QByteArray();
}

bool FaristolApiHost::librarySelected() const
{
    return !m_selectedIdentity.isEmpty() && activeLibraryIdentity() == m_selectedIdentity;
}

QString FaristolApiHost::currentLibrary() const
{
    if (!m_library.apiMetadataReady())
        return {};
    const auto identity = activeLibraryIdentity();
    if (identity.startsWith("folder:"))
        return QFile::decodeName(identity.sliced(7));
    return tr("Joplin Web Clipper library");
}

QString FaristolApiHost::selectedLibrary() const
{
    return librarySelected() ? currentLibrary() : QString();
}

void FaristolApiHost::checkLibrary()
{
    if (!m_selectedIdentity.isEmpty() && !librarySelected()) {
        m_selectedIdentity.clear();
        stop();
        Q_EMIT clientsChanged();
    }
    Q_EMIT libraryChanged();
    Q_EMIT notebooksChanged();
}

bool FaristolApiHost::selectCurrentLibrary()
{
    if (!m_library.apiMetadataReady()) {
        m_error = tr("Open a library and wait for it to finish loading.");
        Q_EMIT statusChanged();
        return false;
    }
    m_selectedIdentity = activeLibraryIdentity();
    m_error.clear();
    Q_EMIT statusChanged();
    Q_EMIT libraryChanged();
    Q_EMIT notebooksChanged();
    Q_EMIT clientsChanged();
    return true;
}

QVariantList FaristolApiHost::notebooks() const
{
    if (!librarySelected() || !m_library.apiMetadataReady())
        return {};
    const auto rows = m_library.notebooks()->rows();
    QHash<QString, qsizetype> titleCounts;
    for (const auto &row : rows)
        ++titleCounts[row.toMap().value(u"title"_s).toString()];

    QVariantList choices;
    for (const auto &row : rows) {
        const auto notebook = row.toMap();
        const auto id = notebook.value(u"id"_s).toString();
        const auto title = notebook.value(u"title"_s).toString();
        const auto label = titleCounts.value(title) > 1 ? tr("%1 (%2)").arg(title, id) : title;
        choices.append(QVariantMap{{u"value"_s, id}, {u"text"_s, label}});
    }
    std::ranges::sort(choices, [](const QVariant &left, const QVariant &right) {
        return left.toMap().value(u"text"_s).toString().localeAwareCompare(right.toMap().value(u"text"_s).toString()) < 0;
    });
    return choices;
}

QStringList FaristolApiHost::localAddresses() const
{
    QStringList addresses;
    for (const auto &interface : QNetworkInterface::allInterfaces()) {
        if (!interface.flags().testFlag(QNetworkInterface::IsUp))
            continue;
        for (const auto &entry : interface.addressEntries())
            addresses.append(entry.ip().toString());
    }
    addresses.removeDuplicates();
    addresses.removeAll(u"127.0.0.1"_s);
    addresses.sort();
    addresses.prepend(u"127.0.0.1"_s);
    return addresses;
}

bool FaristolApiHost::start(const QString &address, int port)
{
    if (!librarySelected() || !m_library.apiMetadataReady()) {
        m_error = tr("Choose the current library before starting the API server.");
        Q_EMIT statusChanged();
        return false;
    }
    const auto host = address.trimmed();
    const auto requested = host.isEmpty() ? QHostAddress(QHostAddress::LocalHost) : QHostAddress(host);
    if (running() && requested == m_requestedAddress && requested.scopeId() == m_requestedAddress.scopeId() && port == m_requestedPort)
        return true;

    m_server.stop();
    finishMcpConsent();
    m_refresh.clear();
    if (port < 0 || port > std::numeric_limits<quint16>::max()) {
        m_error =
            tr("Choose an HTTPS port between 1 and 65535, or use 0 to let "
               "Faristol choose an available port.");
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

void FaristolApiHost::stop()
{
    m_server.stop();
    finishMcpConsent();
    m_error.clear();
    m_refresh.clear();
    Q_EMIT statusChanged();
}

QString FaristolApiHost::exportConnectionSettings()
{
    const auto connection = m_listener.connectionSettings();
    if (connection.isEmpty()) {
        m_error = tr("Start the API server before exporting connection settings.");
        Q_EMIT statusChanged();
        return {};
    }

    rememberConnectionExport(connection);
    return QString::fromUtf8(QJsonDocument(connection).toJson());
}

bool FaristolApiHost::saveConnectionSettings(const QUrl &destination)
{
    const auto connection = m_listener.connectionSettings();
    if (connection.isEmpty()) {
        m_error = tr("Start the API server before exporting connection settings.");
        Q_EMIT statusChanged();
        return false;
    }
    const auto json = QJsonDocument(connection).toJson();
    QSaveFile file(destination.toLocalFile());
    if (!destination.isLocalFile() || !file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit()) {
        m_error = tr("Could not save connection settings. Choose a writable local file.");
        Q_EMIT statusChanged();
        return false;
    }
    rememberConnectionExport(connection);
    return true;
}

void FaristolApiHost::rememberConnectionExport(const QJsonObject &connection)
{
    m_preferences.setValue(lastExportKey,
                           QVariantMap{{u"url"_s, connection.value(u"url"_s).toString()}, {u"fingerprint"_s, certificateFingerprint(connection)}});
    m_preferences.sync();
    m_error = m_preferences.status() == QSettings::NoError ? QString()
                                                           : tr("Could not save the export record. Check that Faristol's "
                                                                "settings are writable.");
    if (m_error.isEmpty())
        m_refresh.clear();
    Q_EMIT statusChanged();
}

QVariantList FaristolApiHost::registeredClients()
{
    // Refreshing after a library switch must not hide a preceding write or listener error.
    QString error;
    const auto clients = m_server.clientCredentials().clients(error, librarySelected() ? m_selectedIdentity : QByteArray());
    if (!error.isEmpty()) {
        m_error = error;
        Q_EMIT statusChanged();
    }
    return clients;
}

std::optional<FaristolClientCredentials::Grant> FaristolApiHost::makeGrant(const QString &notebookId, bool notesWrite, bool notebooksWrite)
{
    if (!librarySelected() || !m_library.apiMetadataReady()) {
        m_error = tr("Choose the current library before assigning client access.");
        return std::nullopt;
    }
    if (!notebookId.isEmpty() && !m_library.notebooks()->has(notebookId)) {
        m_error = tr("Select an available notebook for the client.");
        return std::nullopt;
    }
    return FaristolClientCredentials::Grant{m_selectedIdentity, notebookId, notesWrite, notebooksWrite};
}

QVariantMap FaristolApiHost::createClient(const QString &name, const QString &notebookId, bool notesWrite, bool notebooksWrite)
{
    QVariantMap client;
    if (notebookId.isEmpty())
        m_error = tr("Select an available notebook for the client.");
    else if (const auto grant = makeGrant(notebookId, notesWrite, notebooksWrite))
        client = m_server.clientCredentials().createClient(name, *grant, m_error);
    Q_EMIT statusChanged();
    if (!client.isEmpty())
        Q_EMIT clientsChanged();
    return client;
}

bool FaristolApiHost::setClientGrant(const QString &id, const QString &notebookId, bool notesWrite, bool notebooksWrite)
{
    const auto grant = makeGrant(notebookId, notesWrite, notebooksWrite);
    const auto updated = grant && m_server.clientCredentials().setGrant(id, grant, m_error);
    Q_EMIT statusChanged();
    if (updated)
        Q_EMIT clientsChanged();
    return updated;
}

QVariantMap FaristolApiHost::rotateClient(const QString &id)
{
    const auto client = m_server.clientCredentials().rotateClient(id, m_error);
    Q_EMIT statusChanged();
    return client;
}

bool FaristolApiHost::revokeClient(const QString &id)
{
    const auto revoked = m_server.clientCredentials().revokeClient(id, m_error);
    Q_EMIT statusChanged();
    if (revoked)
        Q_EMIT clientsChanged();
    return revoked;
}

QVariantList FaristolApiHost::activity() const
{
    return m_activity;
}

void FaristolApiHost::recordMutation(const FaristolApiMutation &mutation)
{
    if (!isItemId(mutation.clientId) || (!mutation.itemId.isEmpty() && !isItemId(mutation.itemId)))
        return;

    using Operation = FaristolApiMutation::Operation;
    QString operation;
    switch (mutation.operation) {
    case Operation::CreateNote:
        operation = tr("Create note");
        break;
    case Operation::UpdateNote:
        operation = tr("Update note");
        break;
    case Operation::MoveNote:
        operation = tr("Move note");
        break;
    case Operation::TrashNote:
        operation = tr("Trash note");
        break;
    case Operation::RestoreNote:
        operation = tr("Restore note");
        break;
    case Operation::CreateNotebook:
        operation = tr("Create notebook");
        break;
    case Operation::UpdateNotebook:
        operation = tr("Update notebook");
        break;
    case Operation::MoveNotebook:
        operation = tr("Move notebook");
        break;
    case Operation::TrashNotebook:
        operation = tr("Trash notebook");
        break;
    case Operation::RestoreNotebook:
        operation = tr("Restore notebook");
        break;
    case Operation::UploadAttachment:
        operation = tr("Upload attachment");
        break;
    case Operation::DeleteAttachment:
        operation = tr("Delete attachment");
        break;
    }

    using Outcome = FaristolApiMutation::Outcome;
    QString outcome;
    switch (mutation.outcome) {
    case Outcome::Succeeded:
        outcome = tr("Succeeded");
        break;
    case Outcome::Denied:
        outcome = tr("Denied");
        break;
    case Outcome::Conflict:
        outcome = tr("Conflict");
        break;
    case Outcome::Failed:
        outcome = tr("Failed");
        break;
    }

    QString error;
    QString client = mutation.clientId;
    for (const auto &entry : m_server.clientCredentials().clients(error)) {
        const auto summary = entry.toMap();
        if (summary.value(u"id"_s).toString() == mutation.clientId) {
            client = tr("%1 (%2)").arg(summary.value(u"name"_s).toString(), mutation.clientId);
            break;
        }
    }
    m_activity.prepend(QVariantMap{{u"client"_s, client},
                                   {u"operation"_s, operation},
                                   {u"itemId"_s, mutation.itemId},
                                   {u"time"_s, QDateTime::currentDateTimeUtc()},
                                   {u"outcome"_s, outcome}});
    if (m_activity.size() > maxActivityEntries)
        m_activity.removeLast();
    Q_EMIT activityChanged();
}
