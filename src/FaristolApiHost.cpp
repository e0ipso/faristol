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
#include <QSet>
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
// The listener of the last successful start (issue #41).
const auto addressKey = u"ApiServer/address"_s;
const auto portKey = u"ApiServer/port"_s;
const auto libraryKey = u"ApiServer/library"_s;
// The user's choice to start that listener at launch (issue #60).
const auto startAtLaunchKey = u"ApiServer/startAtLaunch"_s;
// Before issue #60, a successful start set this key and the user's stop cleared it.
const auto legacyEnabledKey = u"ApiServer/enabled"_s;
const auto defaultAddress = u"127.0.0.1"_s;
constexpr int defaultPort = 8443;
constexpr qsizetype maxActivityEntries = 20;

struct StoredListener {
    QString host;
    quint16 port = 0;
};

// Moves the pre-#60 start-at-launch state to its own key, so an upgrade keeps the behavior.
void migrateStartAtLaunch(QSettings &preferences)
{
    if (!preferences.contains(legacyEnabledKey))
        return;
    if (!preferences.contains(startAtLaunchKey))
        preferences.setValue(startAtLaunchKey, preferences.value(legacyEnabledKey).toBool());
    preferences.remove(legacyEnabledKey);
    preferences.sync();
}

// The stored listener, or none when its keys are missing or the port is not valid.
std::optional<StoredListener> storedListener(const QSettings &preferences)
{
    bool valid = false;
    const auto port = preferences.value(portKey).toInt(&valid);
    if (!preferences.contains(addressKey) || !valid || port < 0 || port > std::numeric_limits<quint16>::max())
        return std::nullopt;
    return StoredListener{preferences.value(addressKey).toString().trimmed(), static_cast<quint16>(port)};
}

bool isItemId(const QString &value)
{
    const auto hex = value.toLatin1();
    return hex.size() == 32 && QString::fromLatin1(QByteArray::fromHex(hex).toHex()) == value;
}

QByteArray certificateFingerprint(const QJsonObject &connection)
{
    return QCryptographicHash::hash(connection.value(u"certificate"_s).toString().toLatin1(), QCryptographicHash::Sha256);
}

// Turns the library's notebook rows into the depth-first rows of the notebook scope tree.
// Siblings sort by title, then by ID. A notebook whose parent is not in the library is a top-level
// row. A parent_id cycle has no top-level ancestor, so its first member by title becomes a
// top-level row and the rest of the cycle and its descendants go below it. Every notebook is listed
// exactly once.
class NotebookTreeRows
{
public:
    explicit NotebookTreeRows(const QVariantList &rows)
    {
        m_notebooks.reserve(rows.size());
        for (const auto &row : rows) {
            const auto notebook = row.toMap();
            m_notebooks.append({notebook.value(u"id"_s).toString(), notebook.value(u"parent_id"_s).toString(), notebook.value(u"title"_s).toString()});
        }
        for (qsizetype index = 0; index < m_notebooks.size(); ++index)
            m_indexById.insert(m_notebooks.at(index).id, index);
        for (qsizetype index = 0; index < m_notebooks.size(); ++index) {
            const auto &parentId = m_notebooks.at(index).parentId;
            if (parentId.isEmpty() || !m_indexById.contains(parentId))
                m_roots.append(index);
            else
                m_children[parentId].append(index);
        }
        for (auto &children : m_children)
            sortByTitle(children);
    }

    QVariantList build()
    {
        auto roots = m_roots;
        for (const auto root : std::as_const(m_roots))
            markReached(root);
        QList<qsizetype> unreached;
        for (qsizetype index = 0; index < m_notebooks.size(); ++index) {
            if (!m_visited.contains(m_notebooks.at(index).id))
                unreached.append(index);
        }
        for (const auto index : std::as_const(unreached)) {
            if (m_visited.contains(m_notebooks.at(index).id))
                continue;
            const auto root = firstCycleMember(index);
            roots.append(root);
            markReached(root);
        }

        m_visited.clear();
        sortByTitle(roots);
        QVariantList result;
        result.reserve(m_notebooks.size());
        for (const auto root : std::as_const(roots))
            visit(root, 0, {}, {}, result);
        return result;
    }

private:
    struct Notebook {
        QString id;
        QString parentId;
        QString title;
    };

    bool before(qsizetype left, qsizetype right) const
    {
        const auto &a = m_notebooks.at(left);
        const auto &b = m_notebooks.at(right);
        const auto order = a.title.localeAwareCompare(b.title);
        return order != 0 ? order < 0 : a.id < b.id;
    }

    void sortByTitle(QList<qsizetype> &indexes) const
    {
        std::ranges::sort(indexes, [this](qsizetype left, qsizetype right) {
            return before(left, right);
        });
    }

    // Follows the parents of an unreached notebook to the cycle above it and returns the cycle's
    // first member by title.
    qsizetype firstCycleMember(qsizetype index) const
    {
        QList<qsizetype> chain;
        auto current = index;
        while (!chain.contains(current)) {
            chain.append(current);
            const auto parent = m_indexById.constFind(m_notebooks.at(current).parentId);
            if (parent == m_indexById.cend())
                return current;
            current = *parent;
        }
        const auto cycle = chain.mid(chain.indexOf(current));
        return *std::ranges::min_element(cycle, [this](qsizetype left, qsizetype right) {
            return before(left, right);
        });
    }

    void markReached(qsizetype root)
    {
        QList<qsizetype> pending{root};
        while (!pending.isEmpty()) {
            const auto &notebook = m_notebooks.at(pending.takeLast());
            if (m_visited.contains(notebook.id))
                continue;
            m_visited.insert(notebook.id);
            pending.append(m_children.value(notebook.id));
        }
    }

    void visit(qsizetype index, int depth, const QString &parent, const QString &parentPath, QVariantList &result)
    {
        const auto &notebook = m_notebooks.at(index);
        if (m_visited.contains(notebook.id))
            return;
        m_visited.insert(notebook.id);
        const auto path = depth == 0 ? notebook.title : parentPath + u"  ›  "_s + notebook.title;
        result.append(QVariantMap{{u"value"_s, notebook.id}, {u"text"_s, notebook.title}, {u"depth"_s, depth}, {u"parent"_s, parent}, {u"path"_s, path}});
        for (const auto child : m_children.value(notebook.id))
            visit(child, depth + 1, notebook.id, path, result);
    }

    QList<Notebook> m_notebooks;
    QHash<QString, qsizetype> m_indexById;
    QList<qsizetype> m_roots;
    QHash<QString, QList<qsizetype>> m_children;
    QSet<QString> m_visited;
};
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
              [this](const FaristolMcpOAuth::ConsentRequest &request) {
                  return requestMcpConsent(request);
              },
          })
    , m_server(library, m_listener, {}, std::move(paths))
    , m_preferences(preferences)
    , m_mcpEnabled(preferences.value(mcpEnabledKey, false).toBool())
{
    migrateStartAtLaunch(preferences);
    m_listener.setMcpEnabled(m_mcpEnabled);
    // startWithLastSettings() and the next start at launch use the stored listener. The selection
    // and m_requestedAddress stay empty until a library is listed and a start is requested.
    if (const auto listener = storedListener(preferences)) {
        m_requestedHost = listener->host;
        m_requestedPort = listener->port;
        m_startRequested = true;
        if (preferences.value(startAtLaunchKey, false).toBool())
            m_autoStartIdentity = QByteArray::fromHex(preferences.value(libraryKey).toString().toLatin1());
    }
    m_mcpConsentTimer.setSingleShot(true);
    connect(&m_mcpConsentTimer, &QTimer::timeout, this, [this] {
        finishMcpConsent();
    });
    connect(&library, &LibraryOperations::sourceChanged, this, &FaristolApiHost::checkLibrary);
    connect(&library, &LibraryOperations::libraryReady, this, &FaristolApiHost::checkLibrary);
    connect(&library, &LibraryOperations::libraryListed, this, &FaristolApiHost::checkLibrary);
    // After checkLibrary, so the selection already matches the listed library.
    connect(&library, &LibraryOperations::libraryListed, this, &FaristolApiHost::startStoredListener);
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

bool FaristolApiHost::listeningOnLoopback() const
{
    return m_requestedAddress.isNull() || m_requestedAddress.isLoopback();
}

QString FaristolApiHost::storedAddress() const
{
    const auto listener = storedListener(m_preferences);
    return listener && !listener->host.isEmpty() ? listener->host : defaultAddress;
}

int FaristolApiHost::storedPort() const
{
    const auto listener = storedListener(m_preferences);
    return listener ? listener->port : defaultPort;
}

bool FaristolApiHost::listenerStored() const
{
    return storedListener(m_preferences).has_value();
}

bool FaristolApiHost::startAtLaunch() const
{
    return listenerStored() && m_preferences.value(startAtLaunchKey, false).toBool();
}

void FaristolApiHost::setStartAtLaunch(bool enabled)
{
    if (enabled && !listenerStored()) {
        m_error = tr("Start the API server once before choosing to start it when Faristol opens.");
        Q_EMIT statusChanged();
        return;
    }
    if (startAtLaunch() == enabled)
        return;
    m_preferences.setValue(startAtLaunchKey, enabled);
    if (!enabled)
        m_autoStartIdentity.clear();
    m_error.clear();
    saveListenerSettings();
    Q_EMIT statusChanged();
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

QVariantMap FaristolApiHost::mcpConsentRequest() const
{
    return m_mcpConsentRequest;
}

QFuture<std::optional<FaristolApiHost::Grant>> FaristolApiHost::requestMcpConsent(const FaristolMcpOAuth::ConsentRequest &request)
{
    // The prompt shows a registered client's stored grant, so that grant must be for the selected library.
    const auto otherLibrary = request.registered && (!request.grant || request.grant->library != m_selectedIdentity);
    if (mcpUrl().isEmpty() || !librarySelected() || !m_library.apiMetadataReady() || mcpConsentPending() || otherLibrary)
        return QtFuture::makeReadyValueFuture(std::optional<Grant>());

    m_mcpConsentRequest = describeMcpConsent(request);
    m_mcpConsent.emplace();
    m_mcpConsent->start();
    auto future = m_mcpConsent->future();
    m_mcpConsentTimer.start(90s);
    Q_EMIT mcpConsentChanged();
    return future;
}

QVariantMap FaristolApiHost::describeMcpConsent(const FaristolMcpOAuth::ConsentRequest &request) const
{
    // A dual-stack socket reports an IPv4 peer as an IPv4-mapped IPv6 address. Show it as IPv4.
    bool ipv4 = false;
    const auto address = request.peer.toIPv4Address(&ipv4);
    QVariantMap description{{u"registered"_s, request.registered},
                            {u"name"_s, request.name},
                            {u"clientId"_s, request.clientId},
                            {u"peer"_s, ipv4 ? QHostAddress(address).toString() : request.peer.toString()}};
    if (const auto &grant = request.grant) {
        auto notebook = tr("All notebooks");
        if (!grant->root.isEmpty()) {
            const auto rows = notebooks();
            const auto row = std::ranges::find_if(rows, [&grant](const QVariant &entry) {
                return entry.toMap().value(u"value"_s).toString() == grant->root;
            });
            notebook = row == rows.cend() ? grant->root : row->toMap().value(u"path"_s).toString();
        }
        description.insert(u"root"_s, grant->root);
        description.insert(u"notebook"_s, notebook);
        description.insert(u"notesWrite"_s, grant->notesWrite);
        description.insert(u"notebooksWrite"_s, grant->notebooksWrite);
    }
    return description;
}

void FaristolApiHost::resolveMcpConsent(const QString &notebookId)
{
    if (!mcpConsentPending())
        return;
    // A notebook choice never approves a registered client. Its access is the stored grant.
    if (m_mcpConsentRequest.value(u"registered"_s).toBool()) {
        finishMcpConsent();
        return;
    }
    finishMcpConsent(notebookId.isEmpty() || mcpUrl().isEmpty() ? std::nullopt : makeGrant(notebookId, false, false));
}

void FaristolApiHost::resolveRegisteredMcpConsent(bool approve)
{
    if (!mcpConsentPending() || !m_mcpConsentRequest.value(u"registered"_s).toBool())
        return;
    if (!approve || mcpUrl().isEmpty() || !librarySelected()) {
        finishMcpConsent();
        return;
    }
    // Read the registry again, so a grant edit, rotation or revocation made while the prompt was open applies.
    const auto current = m_server.clientCredentials().registration(m_mcpConsentRequest.value(u"clientId"_s).toString());
    finishMcpConsent(current && current->grant && current->grant->library == m_selectedIdentity ? current->grant : std::nullopt);
}

void FaristolApiHost::finishMcpConsent(std::optional<Grant> grant)
{
    if (!m_mcpConsent)
        return;
    m_mcpConsentTimer.stop();
    auto promise = std::move(*m_mcpConsent);
    m_mcpConsent.reset();
    m_mcpConsentRequest.clear();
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

QString FaristolApiHost::libraryName(const QByteArray &identity)
{
    if (identity.startsWith("folder:"))
        return QFile::decodeName(identity.sliced(7));
    return tr("Joplin Web Clipper library");
}

QString FaristolApiHost::currentLibrary() const
{
    if (!m_library.apiMetadataReady())
        return {};
    return libraryName(activeLibraryIdentity());
}

QString FaristolApiHost::storedLibrary() const
{
    const auto identity = QByteArray::fromHex(m_preferences.value(libraryKey).toString().toLatin1());
    return identity.isEmpty() ? QString() : libraryName(identity);
}

QString FaristolApiHost::selectedLibrary() const
{
    return librarySelected() ? currentLibrary() : QString();
}

void FaristolApiHost::checkLibrary()
{
    if (!m_selectedIdentity.isEmpty() && !librarySelected()) {
        m_selectedIdentity.clear();
        // A library switch writes no settings.
        stopServer();
        Q_EMIT statusChanged();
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
    return NotebookTreeRows(m_library.notebooks()->rows()).build();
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
        // An address that does not parse is null, so keep the text for startWithLastSettings() (issue #40).
        m_requestedHost = host;
        m_startRequested = true;
        m_error = m_server.start({m_requestedAddress, m_requestedPort});
    }

    if (running()) {
        rememberListener();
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

bool FaristolApiHost::startWithLastSettings()
{
    if (!m_startRequested)
        return start();
    return start(m_requestedHost, m_requestedPort);
}

// Runs once per launch, when the first library is listed. A start that the checks refuse or that
// fails writes no settings and leaves the reason in errorString (issue #41).
void FaristolApiHost::startStoredListener()
{
    if (m_autoStartIdentity.isEmpty() || !m_library.apiMetadataReady())
        return;
    // Api lists the Web Clipper library again after each reload. Only the first listing decides.
    const auto identity = std::exchange(m_autoStartIdentity, {});
    if (activeLibraryIdentity() != identity) {
        m_error =
            tr("The API server did not start because the library that it served is not open. "
               "To serve this library, select it and start the server.");
    } else {
        selectCurrentLibrary();
        // Bind only an address that the user chose and that this computer still has.
        if (m_requestedHost.isEmpty() || localAddresses().contains(m_requestedHost)) {
            start(m_requestedHost, m_requestedPort);
            return;
        }
        m_error = tr("The API server did not start because %1 is not an address of this computer now. "
                     "Select a listen address and start the server.")
                      .arg(m_requestedHost);
    }
    Q_EMIT statusChanged();
}

// Called only after a successful start. If start at launch is on, the next launch starts the same
// listener for the same library.
void FaristolApiHost::rememberListener()
{
    m_preferences.setValue(addressKey, m_requestedHost);
    m_preferences.setValue(portKey, static_cast<int>(m_requestedPort));
    m_preferences.setValue(libraryKey, QString::fromLatin1(m_selectedIdentity.toHex()));
    saveListenerSettings();
}

void FaristolApiHost::saveListenerSettings()
{
    m_preferences.sync();
    if (m_preferences.status() != QSettings::NoError)
        m_error = tr("Could not save the API server settings. Check that Faristol's settings are writable.");
}

void FaristolApiHost::stop()
{
    stopServer();
    Q_EMIT statusChanged();
}

void FaristolApiHost::stopForQuit()
{
    stopServer();
    Q_EMIT statusChanged();
}

// Stops the server and writes no settings.
void FaristolApiHost::stopServer()
{
    m_server.stop();
    finishMcpConsent();
    m_error.clear();
    m_refresh.clear();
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
    if (const auto grant = makeGrant(notebookId, notesWrite, notebooksWrite))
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
