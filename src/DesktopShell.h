#pragma once

#include <QObject>
#include <QPointer>
#include <functional>
#include <memory>
#include <optional>
#ifdef Q_OS_MACOS
#include "AppNap.h"
#endif

class FaristolApiHost;
class QAction;
class QMenu;
class QSettings;
class QSystemTrayIcon;
class QWindow;

#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
class QDBusConnection;

// The IsStatusNotifierHostRegistered property of the status notifier watcher on `bus`, or no value
// when the bus is not connected or no watcher answers (issue #40). Qt counts the watcher alone as a
// system tray, but a panel shows the status icon only while it has a host registered.
std::optional<bool> statusNotifierHostRegistered(const QDBusConnection &bus);
#endif

// Background mode (issue #40). With the "run in background" setting on and a system tray (a
// status notifier host on Linux, the menu bar on macOS) available, closing the main window hides
// it, and the HTTPS API and the MCP listener keep running. A status icon then shows the API
// server state with Start or Stop, brings the window back, and quits.
//
// Main asks hideOnClose at its final accepted close pass: true means hide, false means quit.
// A full quit (the status icon's Quit, QCoreApplication::quit(), Cmd+Q, the Dock's Quit) clears
// hideOnClose until a close guard refuses the close and calls cancelQuit().
//
// On macOS, a Dock click while the window is hidden shows it again, the menu bar icon is a template
// image, and App Nap is held off while the API server runs with the window hidden.
class DesktopShell final : public QObject
{
    Q_OBJECT
    // The stored setting, Desktop/runInBackground. It stays stored when no tray is available.
    Q_PROPERTY(bool runInBackground READ runInBackground WRITE setRunInBackground NOTIFY runInBackgroundChanged)
    Q_PROPERTY(bool trayAvailable READ trayAvailable NOTIFY trayAvailableChanged)
    // runInBackground && trayAvailable && no full quit requested.
    Q_PROPERTY(bool hideOnClose READ hideOnClose NOTIFY hideOnCloseChanged)

public:
    // An empty trayProbe uses QSystemTrayIcon::isSystemTrayAvailable(). On Linux it first asks the
    // session bus's status notifier watcher whether a host is registered (issue #40). apiHost may be
    // null; the status icon then has no API server entries.
    DesktopShell(QSettings &preferences, FaristolApiHost *apiHost, std::function<bool()> trayProbe = {}, QObject *parent = nullptr);
    ~DesktopShell() override;

    bool runInBackground() const;
    void setRunInBackground(bool enabled);
    bool trayAvailable() const;
    bool hideOnClose() const;

    // The main window, which showWindow() restores.
    void setWindow(QWindow *window);

    // Sets the full-quit flag and asks Qt to quit. The quit closes the window first, so Main's
    // close guards run.
    Q_INVOKABLE void requestQuit();
    // Clears the full-quit flag when a close guard refused the close.
    Q_INVOKABLE void cancelQuit();
    // Main calls it when its final close pass quits. While background mode keeps Qt from
    // quitting on the last window, it finishes a full quit that a close guard deferred.
    Q_INVOKABLE void closeAccepted();
    // Shows, un-minimizes, raises and activates the main window.
    Q_INVOKABLE void showWindow();

Q_SIGNALS:
    void runInBackgroundChanged();
    void trayAvailableChanged();
    void hideOnCloseChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private Q_SLOTS:
    // Runs the tray probe again. The status notifier watcher and host changes on D-Bus call it.
    void refreshTrayAvailability();

private:
    bool backgroundModeEffective() const;
    void setQuitRequested(bool requested);
    void update();
    void updateApiServerEntries();
    void startOrStopApiServer();
    void showMcpConsent();
    void watchStatusNotifierHost();
#ifdef Q_OS_MACOS
    void updateAppNap();
#endif

    QSettings &m_preferences;
    QPointer<FaristolApiHost> m_apiHost;
    std::function<bool()> m_trayProbe;
    QPointer<QWindow> m_window;
    std::unique_ptr<QMenu> m_menu;
    QSystemTrayIcon *m_trayIcon = nullptr;
    QAction *m_showAction = nullptr;
    QAction *m_stateAction = nullptr;
    QAction *m_startStopAction = nullptr;
    QAction *m_quitAction = nullptr;
    bool m_runInBackground = false;
    bool m_trayAvailable = false;
    bool m_quitRequested = false;
    bool m_hideOnClose = false;
    bool m_effective = false;
#ifdef Q_OS_MACOS
    AppNapActivity m_appNap;
#endif
};
