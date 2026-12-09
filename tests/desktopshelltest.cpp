#include "DesktopShell.h"
#include "FaristolApiHost.h"
#include "LibraryOperations.h"
#include "SyncFolderSource.h"
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QMenu>
#include <QPixmap>
#include <QSettings>
#include <QSignalSpy>
#include <QSystemTrayIcon>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QWindow>
#include <atomic>
#include <optional>
#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#endif

using namespace Qt::StringLiterals;

// The desktop shell decides whether closing the main window hides it or quits, and owns the
// status icon (issue #40). The offscreen platform has no system tray, so each test gives the
// shell a probe that says whether a tray is available.
namespace
{
const auto settingKey = u"Desktop/runInBackground"_s;

// A window whose close events Main's close guards would answer: refused while `refuse` is set.
class GuardedWindow final : public QWindow
{
public:
    bool refuse = false;
    int closeEvents = 0;

protected:
    void closeEvent(QCloseEvent *event) override
    {
        ++closeEvents;
        event->setAccepted(!refuse);
    }
};

std::function<bool()> trayProbe(const bool &available)
{
    return [&available] {
        return available;
    };
}

QSystemTrayIcon *statusIcon(DesktopShell &shell)
{
    return shell.findChild<QSystemTrayIcon *>();
}

QAction *menuAction(DesktopShell &shell, const QString &name)
{
    return shell.findChild<QAction *>(name);
}

// Runs the application event loop until something quits it, or until `limitMs` passes. Returns
// exec()'s exit code: 0 for a quit, `timedOut` when the time ran out.
constexpr int timedOut = 7;
int runEventLoop(const std::function<void()> &start, int limitMs = 2000)
{
    QTimer limit;
    limit.setSingleShot(true);
    QObject::connect(&limit, &QTimer::timeout, qApp, [] {
        QCoreApplication::exit(timedOut);
    });
    limit.start(limitMs);
    QTimer::singleShot(0, qApp, start);
    return QCoreApplication::exec();
}

#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
// A stand-in for the status notifier watcher, with only the property the tray probe reads.
class StandInWatcher final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ hostRegistered)

public:
    std::atomic_bool host = false;

    bool hostRegistered() const
    {
        return host;
    }
};
#endif
} // namespace

class DesktopShellTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void settingRoundTripsThroughQSettings();
    void noTrayKeepsCloseToQuit();
    void trayAndSettingHideOnClose();
    void trayLossShowsTheHiddenWindow();
    void showWindowRestoresAMinimizedWindow();
    void statusMenuFollowsTheApiServer();
    void statusMenuUsesTheStoredListener();
    void statusMenuWithoutAnApiServer();
    void quitEventRequestsAFullQuit();
    void quitClosesTheWindowFirst();
    void closeAcceptedQuitsOnlyAFullQuit();
    void statusNotifierHostFollowsTheWatcher();

private:
    std::unique_ptr<QTemporaryDir> m_settingsDir;
    std::unique_ptr<QSettings> m_settings;
};

void DesktopShellTest::initTestCase()
{
    // The status icon shows the application window icon, as the app sets it in main.cpp.
    QPixmap icon(16, 16);
    icon.fill(Qt::darkCyan);
    QApplication::setWindowIcon(QIcon(icon));
}

void DesktopShellTest::init()
{
    m_settings.reset();
    m_settingsDir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_settingsDir->isValid());
    m_settings = std::make_unique<QSettings>(QDir(m_settingsDir->path()).filePath(u"settings.ini"_s), QSettings::IniFormat);
}

void DesktopShellTest::settingRoundTripsThroughQSettings()
{
    const bool tray = true;
    {
        DesktopShell shell(*m_settings, nullptr, trayProbe(tray));
        // On by default, before anything is stored.
        QVERIFY(!m_settings->contains(settingKey));
        QVERIFY(shell.runInBackground());
        QSignalSpy changed(&shell, &DesktopShell::runInBackgroundChanged);
        shell.setRunInBackground(false);
        QVERIFY(!shell.runInBackground());
        QCOMPARE(changed.count(), 1);
        shell.setRunInBackground(false);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(m_settings->value(settingKey), QVariant(false));
    }

    // A new settings object on the same file, as the next start of Faristol reads it.
    const auto file = m_settings->fileName();
    m_settings.reset();
    QSettings reread(file, QSettings::IniFormat);
    {
        DesktopShell shell(reread, nullptr, trayProbe(tray));
        QVERIFY(!shell.runInBackground());
        shell.setRunInBackground(true);
        QVERIFY(shell.runInBackground());
    }
    QSettings last(file, QSettings::IniFormat);
    QCOMPARE(last.value(settingKey).toBool(), true);
}

void DesktopShellTest::noTrayKeepsCloseToQuit()
{
    m_settings->setValue(settingKey, true);
    const bool tray = false;
    DesktopShell shell(*m_settings, nullptr, trayProbe(tray));
    // The stored "on" stays stored, but close quits without a tray to come back from.
    QVERIFY(shell.runInBackground());
    QVERIFY(!shell.trayAvailable());
    QVERIFY(!shell.hideOnClose());
    QVERIFY(QGuiApplication::quitOnLastWindowClosed());
    QVERIFY(statusIcon(shell));
    QVERIFY(!statusIcon(shell)->isVisible());

    shell.setRunInBackground(false);
    shell.setRunInBackground(true);
    QVERIFY(!shell.hideOnClose());
    QVERIFY(QGuiApplication::quitOnLastWindowClosed());
}

void DesktopShellTest::trayAndSettingHideOnClose()
{
    m_settings->setValue(settingKey, false);
    const bool tray = true;
    {
        DesktopShell shell(*m_settings, nullptr, trayProbe(tray));
        QVERIFY(shell.trayAvailable());
        QVERIFY(!shell.hideOnClose());
        QVERIFY(QGuiApplication::quitOnLastWindowClosed());
        QVERIFY(!statusIcon(shell)->isVisible());

        QSignalSpy hideChanged(&shell, &DesktopShell::hideOnCloseChanged);
        shell.setRunInBackground(true);
        QVERIFY(shell.hideOnClose());
        QCOMPARE(hideChanged.count(), 1);
        QVERIFY(!QGuiApplication::quitOnLastWindowClosed());
        QVERIFY(statusIcon(shell)->isVisible());

        shell.setRunInBackground(false);
        QVERIFY(!shell.hideOnClose());
        QCOMPARE(hideChanged.count(), 2);
        QVERIFY(QGuiApplication::quitOnLastWindowClosed());
        QVERIFY(!statusIcon(shell)->isVisible());

        shell.setRunInBackground(true);
        QVERIFY(!QGuiApplication::quitOnLastWindowClosed());
    }
    // The shell gives Qt's default back when it goes.
    QVERIFY(QGuiApplication::quitOnLastWindowClosed());
}

void DesktopShellTest::trayLossShowsTheHiddenWindow()
{
    m_settings->setValue(settingKey, true);
    bool tray = true;
    DesktopShell shell(*m_settings, nullptr, trayProbe(tray));
    QWindow window;
    shell.setWindow(&window);
    QVERIFY(shell.hideOnClose());
    QVERIFY(!window.isVisible());

    // The D-Bus watcher runs the probe again when the status notifier watcher or host changes.
    QSignalSpy trayChanged(&shell, &DesktopShell::trayAvailableChanged);
    tray = false;
    QVERIFY(QMetaObject::invokeMethod(&shell, "refreshTrayAvailability"));
    QCOMPARE(trayChanged.count(), 1);
    QVERIFY(!shell.trayAvailable());
    QVERIFY(!shell.hideOnClose());
    QVERIFY(QGuiApplication::quitOnLastWindowClosed());
    QVERIFY(!statusIcon(shell)->isVisible());
    QVERIFY(window.isVisible());

    tray = true;
    QVERIFY(QMetaObject::invokeMethod(&shell, "refreshTrayAvailability"));
    QCOMPARE(trayChanged.count(), 2);
    QVERIFY(shell.hideOnClose());
    QVERIFY(window.isVisible());
}

void DesktopShellTest::showWindowRestoresAMinimizedWindow()
{
    const bool tray = true;
    DesktopShell shell(*m_settings, nullptr, trayProbe(tray));
    shell.showWindow();

    QWindow window;
    window.setWindowStates(Qt::WindowMinimized | Qt::WindowMaximized);
    shell.setWindow(&window);
    shell.showWindow();
    QVERIFY(window.isVisible());
    QCOMPARE(window.windowStates(), Qt::WindowStates(Qt::WindowMaximized));

    // A destroyed window is not shown.
    {
        QWindow gone;
        shell.setWindow(&gone);
    }
    shell.showWindow();
}

void DesktopShellTest::statusMenuFollowsTheApiServer()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    QVERIFY(root.mkpath(u"library"_s));
    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        FaristolApiHost host(library,
                             {root.filePath(u"api/clients.json"_s), root.filePath(u"api/certificate.pem"_s), root.filePath(u"api/private-key.pem"_s)},
                             *m_settings);
        const bool tray = true;
        DesktopShell shell(*m_settings, &host, trayProbe(tray));
        auto *show = menuAction(shell, u"showWindow"_s);
        auto *state = menuAction(shell, u"apiServerState"_s);
        auto *startStop = menuAction(shell, u"apiServerStartStop"_s);
        auto *quit = menuAction(shell, u"quit"_s);
        QVERIFY(show && state && startStop && quit);
        auto *menu = statusIcon(shell)->contextMenu();
        QVERIFY(menu);
        QList<QAction *> entries;
        for (auto *action : menu->actions()) {
            if (!action->isSeparator())
                entries.append(action);
        }
        QCOMPARE(entries, QList<QAction *>({show, state, startStop, quit}));
        QCOMPARE(show->text(), u"Show Faristol"_s);
        QCOMPARE(quit->text(), u"Quit Faristol"_s);
        QVERIFY(state->isVisible() && startStop->isVisible());

        // The state line is information, not a command.
        QVERIFY(!state->isEnabled());
        QCOMPARE(state->text(), u"API server: stopped"_s);
        QCOMPARE(startStop->text(), u"Start API server"_s);
        QVERIFY(!startStop->isEnabled());

        source.open(root.filePath(u"library"_s), false);
        QVERIFY(QTest::qWaitFor([&library] {
            return library.apiMetadataReady();
        }));
        QVERIFY(!startStop->isEnabled());
        QVERIFY(host.selectCurrentLibrary());
        QVERIFY(startStop->isEnabled());
        QCOMPARE(startStop->text(), u"Start API server"_s);

        QVERIFY2(host.start(u"127.0.0.1"_s, 0), qPrintable(host.errorString()));
        QCOMPARE(state->text(), u"API server: running at %1"_s.arg(host.listeningUrl().toString()));
        QCOMPARE(startStop->text(), u"Stop API server"_s);
        QVERIFY(startStop->isEnabled());

        startStop->trigger();
        QVERIFY(!host.running());
        QCOMPARE(state->text(), u"API server: stopped"_s);
        QCOMPARE(startStop->text(), u"Start API server"_s);

        // Start uses the last address and port. Port 0 lets Faristol choose a port again.
        startStop->trigger();
        QVERIFY2(host.running(), qPrintable(host.errorString()));
        QCOMPARE(host.listeningUrl().host(), u"127.0.0.1"_s);
        QCOMPARE(state->text(), u"API server: running at %1"_s.arg(host.listeningUrl().toString()));
        QCOMPARE(startStop->text(), u"Stop API server"_s);
        host.stop();
    }
    QVERIFY(fixture.remove());
}

// The status icon's Stop stops this session only, so the next launch follows the start-at-launch
// setting. Its Start after a relaunch uses the stored address and port (issues #41 and #60).
void DesktopShellTest::statusMenuUsesTheStoredListener()
{
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir root(fixture.path());
    QVERIFY(root.mkpath(u"library"_s));
    const auto settingsFile = m_settings->fileName();
    const FaristolServerPaths paths{root.filePath(u"api/clients.json"_s), root.filePath(u"api/certificate.pem"_s), root.filePath(u"api/private-key.pem"_s)};
    quint16 port = 0;
    {
        QTcpServer probe;
        QVERIFY(probe.listen(QHostAddress::LocalHost, 0));
        port = probe.serverPort();
    }
    QVERIFY(port > 0 && port != 8443);
    const auto storedEnabled = [&settingsFile] {
        return QSettings(settingsFile, QSettings::IniFormat).value(u"ApiServer/startAtLaunch"_s).toString();
    };
    const bool tray = true;

    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(settingsFile, QSettings::IniFormat);
        FaristolApiHost host(library, paths, settings);
        DesktopShell shell(*m_settings, &host, trayProbe(tray));
        auto *startStop = menuAction(shell, u"apiServerStartStop"_s);
        QVERIFY(startStop);
        source.open(root.filePath(u"library"_s), false);
        QVERIFY(QTest::qWaitFor([&library] {
            return library.apiMetadataReady();
        }));
        QVERIFY(host.selectCurrentLibrary());
        QVERIFY2(host.start(u"127.0.0.1"_s, port), qPrintable(host.errorString()));
        QCOMPARE(storedEnabled(), QString());
        host.setStartAtLaunch(true);
        QCOMPARE(storedEnabled(), u"true"_s);

        startStop->trigger();
        QVERIFY(!host.running());
        QCOMPARE(storedEnabled(), u"true"_s);
        // Turned off here, so the next launch checks the status icon's Start on a stopped server.
        host.setStartAtLaunch(false);
        host.stopForQuit();
        QCOMPARE(storedEnabled(), u"false"_s);
    }

    {
        SyncFolderSource source;
        LibraryOperations library(source, root.filePath(u"search"_s), u"fixture"_s);
        QSettings settings(settingsFile, QSettings::IniFormat);
        FaristolApiHost host(library, paths, settings);
        DesktopShell shell(*m_settings, &host, trayProbe(tray));
        auto *startStop = menuAction(shell, u"apiServerStartStop"_s);
        QVERIFY(startStop);
        source.open(root.filePath(u"library"_s), false);
        QVERIFY(QTest::qWaitFor([&library] {
            return library.apiMetadataReady();
        }));
        // Start at launch is off, so the launch leaves the server stopped.
        QVERIFY(!host.running());
        QVERIFY(host.selectCurrentLibrary());
        QCOMPARE(startStop->text(), u"Start API server"_s);

        startStop->trigger();
        QVERIFY2(host.running(), qPrintable(host.errorString()));
        QCOMPARE(host.listeningUrl().host(), u"127.0.0.1"_s);
        QCOMPARE(host.listeningUrl().port(), int(port));
        QCOMPARE(storedEnabled(), u"false"_s);
        host.stopForQuit();
    }
    QVERIFY(fixture.remove());
}

void DesktopShellTest::statusMenuWithoutAnApiServer()
{
    const bool tray = true;
    DesktopShell shell(*m_settings, nullptr, trayProbe(tray));
    QVERIFY(menuAction(shell, u"showWindow"_s)->isVisible());
    QVERIFY(menuAction(shell, u"quit"_s)->isVisible());
    QVERIFY(!menuAction(shell, u"apiServerState"_s)->isVisible());
    QVERIFY(!menuAction(shell, u"apiServerStartStop"_s)->isVisible());
}

// These two tests run the application event loop, so they come last. They quit only that loop.
void DesktopShellTest::quitEventRequestsAFullQuit()
{
    m_settings->setValue(settingKey, true);
    const bool tray = true;
    DesktopShell shell(*m_settings, nullptr, trayProbe(tray));
    QVERIFY(shell.hideOnClose());
    QSignalSpy hideChanged(&shell, &DesktopShell::hideOnCloseChanged);

    // QCoreApplication::quit(), Cmd+Q and the Dock's Quit send QEvent::Quit to the application.
    QCOMPARE(runEventLoop([] {
                 QCoreApplication::quit();
             }),
             0);
    QVERIFY(!shell.hideOnClose());
    QCOMPARE(hideChanged.count(), 1);
    // Background mode stays effective, so the window that a close guard keeps open is not
    // the last one to close.
    QVERIFY(!QGuiApplication::quitOnLastWindowClosed());
    QVERIFY(statusIcon(shell)->isVisible());

    // A close guard refused the close.
    shell.cancelQuit();
    QVERIFY(shell.hideOnClose());
    QCOMPARE(hideChanged.count(), 2);
}

void DesktopShellTest::quitClosesTheWindowFirst()
{
    const bool tray = false;
    DesktopShell shell(*m_settings, nullptr, trayProbe(tray));
    GuardedWindow window;
    shell.setWindow(&window);
    window.show();
    QVERIFY(window.isVisible());

    // QApplication quits without closing a QQuickWindow, so the shell closes it first and a
    // refused close (an unsaved draft, pending deletes) cancels the quit.
    window.refuse = true;
    QEvent refused(QEvent::Quit);
    QVERIFY(QCoreApplication::sendEvent(qApp, &refused));
    QVERIFY(!refused.isAccepted());
    QCOMPARE(window.closeEvents, 1);
    QVERIFY(window.isVisible());
    shell.cancelQuit();

    // An accepted close lets the quit go on.
    window.refuse = false;
    QCOMPARE(runEventLoop([] {
                 QCoreApplication::quit();
             }),
             0);
    QCOMPARE(window.closeEvents, 2);
    QVERIFY(!window.isVisible());
}

void DesktopShellTest::closeAcceptedQuitsOnlyAFullQuit()
{
    m_settings->setValue(settingKey, true);
    const bool tray = true;
    DesktopShell shell(*m_settings, nullptr, trayProbe(tray));

    // Without a full quit, the final close pass hides the window and Faristol keeps running.
    QCOMPARE(runEventLoop(
                 [&shell] {
                     shell.closeAccepted();
                 },
                 200),
             timedOut);

    // A full quit whose first close pass a guard deferred: the final pass quits.
    QCOMPARE(runEventLoop([] {
                 QCoreApplication::quit();
             }),
             0);
    QCOMPARE(runEventLoop([&shell] {
                 shell.closeAccepted();
             }),
             0);

    // With the setting off, Qt quits when the last window closes, so the shell does nothing.
    shell.setRunInBackground(false);
    QVERIFY(QGuiApplication::quitOnLastWindowClosed());
    QCOMPARE(runEventLoop(
                 [&shell] {
                     shell.closeAccepted();
                 },
                 200),
             timedOut);
}

// On Linux, Qt reports a tray when the status notifier watcher is on the bus, also with no host
// registered. The default tray probe reads the watcher's IsStatusNotifierHostRegistered property
// instead, so a panel that drops its last host brings the hidden window back (issue #40). The test
// runs a private session bus with a stand-in watcher.
void DesktopShellTest::statusNotifierHostFollowsTheWatcher()
{
#if defined(FARISTOL_DBUS) && defined(Q_OS_LINUX)
    const auto daemon = QStandardPaths::findExecutable(u"dbus-daemon"_s);
    if (daemon.isEmpty())
        QSKIP("dbus-daemon is unavailable.");
    QProcess busProcess;
    busProcess.start(daemon, {u"--session"_s, u"--nofork"_s, u"--print-address"_s});
    QVERIFY(busProcess.waitForStarted());
    QTRY_VERIFY(busProcess.canReadLine());
    const auto address = QString::fromUtf8(busProcess.readLine()).trimmed();
    {
        auto client = QDBusConnection::connectToBus(address, u"faristol-test-client"_s);
        auto owner = QDBusConnection::connectToBus(address, u"faristol-test-owner"_s);
        QVERIFY(client.isConnected());
        QVERIFY(owner.isConnected());

        // Without a watcher on the bus the probe has no answer and falls back to Qt.
        QCOMPARE(statusNotifierHostRegistered(client), std::nullopt);

        // The client blocks on its call, so the watcher answers from its own thread.
        QThread thread;
        StandInWatcher watcher;
        watcher.moveToThread(&thread);
        thread.start();
        QVERIFY(owner.registerObject(u"/StatusNotifierWatcher"_s, &watcher, QDBusConnection::ExportAllProperties));
        QVERIFY(owner.registerService(u"org.kde.StatusNotifierWatcher"_s));

        QCOMPARE(statusNotifierHostRegistered(client), std::optional(false));
        watcher.host = true;
        QCOMPARE(statusNotifierHostRegistered(client), std::optional(true));
        watcher.host = false;
        QCOMPARE(statusNotifierHostRegistered(client), std::optional(false));

        owner.unregisterService(u"org.kde.StatusNotifierWatcher"_s);
        owner.unregisterObject(u"/StatusNotifierWatcher"_s);
        // Only the watcher's own thread can hand it back to the test thread.
        auto *testThread = QThread::currentThread();
        QMetaObject::invokeMethod(
            &watcher,
            [&watcher, testThread] {
                watcher.moveToThread(testThread);
            },
            Qt::BlockingQueuedConnection);
        thread.quit();
        QVERIFY(thread.wait());

        // A session bus that is not connected has no answer either.
        QCOMPARE(statusNotifierHostRegistered(QDBusConnection(u"faristol-test-missing"_s)), std::nullopt);
    }
    QDBusConnection::disconnectFromBus(u"faristol-test-client"_s);
    QDBusConnection::disconnectFromBus(u"faristol-test-owner"_s);
    busProcess.terminate();
    QVERIFY(busProcess.waitForFinished());
#else
    QSKIP("The status notifier watcher is a Linux D-Bus service.");
#endif
}

QTEST_MAIN(DesktopShellTest)
#include "desktopshelltest.moc"
