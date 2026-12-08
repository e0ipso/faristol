#include "DesktopShell.h"
#include "FaristolApiHost.h"
#include <QAction>
#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QIcon>
#include <QMenu>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QWindow>
#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
#include <QDBusConnection>
#include <QDBusServiceWatcher>
#endif

using namespace Qt::StringLiterals;

namespace
{
const auto runInBackgroundKey = u"Desktop/runInBackground"_s;

void quitLater(QObject *context)
{
    QMetaObject::invokeMethod(
        context,
        [] {
            QCoreApplication::quit();
        },
        Qt::QueuedConnection);
}
} // namespace

DesktopShell::DesktopShell(QSettings &preferences, FaristolApiHost *apiHost, std::function<bool()> trayProbe, QObject *parent)
    : QObject(parent)
    , m_preferences(preferences)
    , m_apiHost(apiHost)
    , m_trayProbe(trayProbe ? std::move(trayProbe) : &QSystemTrayIcon::isSystemTrayAvailable)
    , m_menu(std::make_unique<QMenu>())
    , m_runInBackground(preferences.value(runInBackgroundKey, false).toBool())
{
    // The actions are children of the shell, and the menu only lists them.
    m_showAction = new QAction(tr("Show Faristol"), this);
    m_showAction->setObjectName(u"showWindow"_s);
    connect(m_showAction, &QAction::triggered, this, &DesktopShell::showWindow);
    m_stateAction = new QAction(this);
    m_stateAction->setObjectName(u"apiServerState"_s);
    m_stateAction->setEnabled(false);
    m_startStopAction = new QAction(this);
    m_startStopAction->setObjectName(u"apiServerStartStop"_s);
    connect(m_startStopAction, &QAction::triggered, this, &DesktopShell::startOrStopApiServer);
    m_quitAction = new QAction(QIcon::fromTheme(u"application-exit"_s), tr("Quit Faristol"), this);
    m_quitAction->setObjectName(u"quit"_s);
    // macOS moves an action named "Quit ..." to the application menu unless its role says not to.
    m_quitAction->setMenuRole(QAction::NoRole);
    connect(m_quitAction, &QAction::triggered, this, &DesktopShell::requestQuit);
    m_menu->addAction(m_showAction);
    m_menu->addSeparator();
    m_menu->addAction(m_stateAction);
    m_menu->addAction(m_startStopAction);
    m_menu->addSeparator();
    m_menu->addAction(m_quitAction);

    m_trayIcon = new QSystemTrayIcon(QGuiApplication::windowIcon(), this);
    m_trayIcon->setToolTip(QGuiApplication::applicationDisplayName());
    m_trayIcon->setContextMenu(m_menu.get());
    connect(m_trayIcon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            showWindow();
    });

    if (m_apiHost) {
        connect(m_apiHost, &FaristolApiHost::statusChanged, this, &DesktopShell::updateApiServerEntries);
        connect(m_apiHost, &FaristolApiHost::libraryChanged, this, &DesktopShell::updateApiServerEntries);
        connect(m_apiHost, &FaristolApiHost::mcpConsentChanged, this, &DesktopShell::showMcpConsent);
    }
    updateApiServerEntries();

    QCoreApplication::instance()->installEventFilter(this);
    watchStatusNotifierHost();
    m_trayAvailable = m_trayProbe();
    update();
}

DesktopShell::~DesktopShell()
{
    // The status icon goes before the menu that it shows.
    delete m_trayIcon;
    QGuiApplication::setQuitOnLastWindowClosed(true);
}

bool DesktopShell::runInBackground() const
{
    return m_runInBackground;
}

void DesktopShell::setRunInBackground(bool enabled)
{
    if (m_runInBackground == enabled)
        return;
    m_runInBackground = enabled;
    m_preferences.setValue(runInBackgroundKey, enabled);
    m_preferences.sync();
    Q_EMIT runInBackgroundChanged();
    update();
}

bool DesktopShell::trayAvailable() const
{
    return m_trayAvailable;
}

bool DesktopShell::hideOnClose() const
{
    return backgroundModeEffective() && !m_quitRequested;
}

void DesktopShell::setWindow(QWindow *window)
{
    m_window = window;
}

void DesktopShell::requestQuit()
{
    setQuitRequested(true);
    quitLater(this);
}

void DesktopShell::cancelQuit()
{
    setQuitRequested(false);
}

void DesktopShell::closeAccepted()
{
    // With quitOnLastWindowClosed() true, Qt quits by itself when the window closes.
    if (m_quitRequested && !QGuiApplication::quitOnLastWindowClosed())
        quitLater(this);
}

void DesktopShell::showWindow()
{
    if (!m_window)
        return;
    m_window->setWindowStates(m_window->windowStates() & ~Qt::WindowMinimized);
    m_window->setVisible(true);
    m_window->raise();
    m_window->requestActivate();
}

bool DesktopShell::eventFilter(QObject *watched, QEvent *event)
{
    // QCoreApplication::quit(), Cmd+Q and the Dock's Quit reach the application as QEvent::Quit.
    // Each of them is a full quit.
    if (event->type() == QEvent::Quit && watched == QCoreApplication::instance()) {
        setQuitRequested(true);
        // QApplication quits without closing a QQuickWindow, so Main's close guards (an unsaved
        // draft, the import cleanup, pending deletes) would not run. Close the window first. A
        // guard that refuses the close cancels this quit; when the guard finishes, Main's final
        // close pass quits through closeAccepted() or Qt's last-window quit.
        if (m_window && m_window->isVisible() && !m_window->close()) {
            event->ignore();
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

void DesktopShell::refreshTrayAvailability()
{
    const auto available = m_trayProbe();
    if (available == m_trayAvailable)
        return;
    m_trayAvailable = available;
    Q_EMIT trayAvailableChanged();
    update();
}

bool DesktopShell::backgroundModeEffective() const
{
    return m_runInBackground && m_trayAvailable;
}

void DesktopShell::setQuitRequested(bool requested)
{
    if (m_quitRequested == requested)
        return;
    m_quitRequested = requested;
    update();
}

void DesktopShell::update()
{
    const auto effective = backgroundModeEffective();
    const auto lost = m_effective && !effective;
    m_effective = effective;
    // Hiding the window must not end the process while the status icon is the way back.
    QGuiApplication::setQuitOnLastWindowClosed(!effective);
    m_trayIcon->setVisible(effective);
    if (const auto hide = hideOnClose(); hide != m_hideOnClose) {
        m_hideOnClose = hide;
        Q_EMIT hideOnCloseChanged();
    }
    // Without the status icon, a hidden window has no way back.
    if (lost && m_window && !m_window->isVisible())
        showWindow();
}

void DesktopShell::updateApiServerEntries()
{
    const auto hasHost = !m_apiHost.isNull();
    m_stateAction->setVisible(hasHost);
    m_startStopAction->setVisible(hasHost);
    if (!hasHost)
        return;
    const auto running = m_apiHost->running();
    m_stateAction->setText(running ? tr("API server: running at %1").arg(m_apiHost->listeningUrl().toString()) : tr("API server: stopped"));
    m_startStopAction->setText(running ? tr("Stop API server") : tr("Start API server"));
    m_startStopAction->setIcon(QIcon::fromTheme(running ? u"media-playback-stop"_s : u"media-playback-start"_s));
    // Start serves the library chosen on the API Server page, once it has loaded.
    m_startStopAction->setEnabled(running || !m_apiHost->selectedLibrary().isEmpty());
}

void DesktopShell::startOrStopApiServer()
{
    if (!m_apiHost)
        return;
    if (m_apiHost->running()) {
        m_apiHost->stop();
        return;
    }
    // With the window hidden, the status icon is the only place to tell why Start failed.
    if (!m_apiHost->startWithLastSettings() && m_trayIcon->isVisible())
        m_trayIcon->showMessage(tr("Faristol: the API server did not start"), m_apiHost->errorString(), QSystemTrayIcon::Warning);
}

void DesktopShell::showMcpConsent()
{
    // The approval dialog is in the main window. A request that arrives while the window is
    // hidden brings the window back. The notification helps where the desktop refuses to raise
    // it, as Wayland can. An unanswered request still times out and is refused.
    if (!m_apiHost || !m_apiHost->mcpConsentPending() || !m_window || m_window->isVisible())
        return;
    showWindow();
    if (m_trayIcon->isVisible())
        m_trayIcon->showMessage(tr("Faristol: MCP approval needed"),
                                tr("An MCP client asks for access to your library. Approve or deny it in Faristol."),
                                QSystemTrayIcon::Information);
}

void DesktopShell::watchStatusNotifierHost()
{
#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
    // The status icon is a StatusNotifierItem, shown by a host (the Plasma panel) through the
    // watcher service. The watcher can outlive a panel restart, so its host signals count too.
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;
    const auto service = u"org.kde.StatusNotifierWatcher"_s;
    auto *watcher = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &DesktopShell::refreshTrayAvailability);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, &DesktopShell::refreshTrayAvailability);
    const auto path = u"/StatusNotifierWatcher"_s;
    bus.connect(service, path, service, u"StatusNotifierHostRegistered"_s, this, SLOT(refreshTrayAvailability()));
    bus.connect(service, path, service, u"StatusNotifierHostUnregistered"_s, this, SLOT(refreshTrayAvailability()));
#endif
}
