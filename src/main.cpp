#include "AboutInfo.h"
#include "Api.h"
#include "DesktopShell.h"
#include "FaristolApiHost.h"
#include "Library.h"
#include "WindowStartup.h"
#ifdef FARISTOL_FLATPAK_THEME
#include "FlatpakTheme.h"
#endif
#include <QApplication>
#ifdef FARISTOL_SINGLE_INSTANCE
#include <KDBusService>
#endif
#ifdef FARISTOL_DBUS
#include <QDBusConnection>
#endif
#include <QDir>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickStyle>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QWindow>
#include <QtQml/QQmlExtensionPlugin>
#include <memory>

Q_IMPORT_QML_PLUGIN(com_canpicasoft_faristol_markdownPlugin)

using namespace Qt::StringLiterals;

namespace
{
FaristolServerPaths apiServerPaths()
{
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (data.isEmpty())
        return {};
    const QDir storage(data + u"/api-server"_s);
    return {storage.filePath(u"clients.json"_s), storage.filePath(u"certificate.pem"_s), storage.filePath(u"private-key.pem"_s)};
}

class IconThemeUpdates final : public QObject
{
    Q_OBJECT

public:
    explicit IconThemeUpdates(QObject *window)
    {
        m_refresh.setSingleShot(true);
        connect(&m_refresh, &QTimer::timeout, window, [window] {
            QMetaObject::invokeMethod(window, "refreshIcons");
        });
#ifdef FARISTOL_DBUS
        QDBusConnection::sessionBus().connect({}, u"/KIconLoader"_s, u"org.kde.KIconLoader"_s, u"iconChanged"_s, this, SLOT(scheduleRefresh()));
#endif
    }

public Q_SLOTS:
    void scheduleRefresh()
    {
        // Defer the redraw until the KDE platform theme has processed the
        // notification.
        m_refresh.start();
    }

private:
    QTimer m_refresh;
};
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(u"Faristol"_s);
    app.setApplicationVersion(QStringLiteral(FARISTOL_VERSION_STRING));
    app.setOrganizationDomain(u"canpicasoft.com"_s);
    app.setOrganizationName(u"Can Picasoft"_s);
    app.setDesktopFileName(u"com.canpicasoft.faristol"_s);
#ifndef Q_OS_LINUX
    // Without a freedesktop icon theme, the Breeze icons and the app icon come from the resources
    // that src/CMakeLists.txt compiles in. The theme is set before QML loads.
    QIcon::setThemeSearchPaths({u":/icons"_s});
    QIcon::setThemeName(u"breeze"_s);
    app.setWindowIcon(QIcon(u":/faristol/icons/com.canpicasoft.faristol.svg"_s));
    if (QQuickStyle::name().isEmpty())
        QQuickStyle::setStyle(u"Fusion"_s);
#else
    app.setWindowIcon(QIcon::fromTheme(u"com.canpicasoft.faristol"_s, QIcon::fromTheme(u"accessories-text-editor"_s)));
    if (QQuickStyle::name().isEmpty())
        QQuickStyle::setStyle(u"org.kde.desktop"_s);
#endif
#ifdef FARISTOL_SINGLE_INSTANCE
    // One Faristol per session (issue #40). A second launch asks the running one to show its
    // window and exits here, before it opens the library or the API port. Without a session bus,
    // the app keeps running with no single-instance check.
    KDBusService singleInstance(KDBusService::Unique | KDBusService::NoExitOnFailure);
#endif
    Api service;
    Library library(&service);
    QSettings preferences;
    FaristolApiHost apiServer(library, apiServerPaths(), preferences);
    // Quitting is not the user's stop. The next launch starts a server that was running (issue #41).
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &apiServer, &FaristolApiHost::stopForQuit);
    AboutInfo aboutInfo;
    // Background mode and the status icon (issue #40). Main reads it when it closes.
    DesktopShell desktopShell(preferences, &apiServer);
#ifdef FARISTOL_SINGLE_INSTANCE
    QObject::connect(&singleInstance, &KDBusService::activateRequested, &desktopShell, &DesktopShell::showWindow);
#endif
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(u"library"_s, &library);
    engine.rootContext()->setContextProperty(u"apiServer"_s, &apiServer);
    engine.rootContext()->setContextProperty(u"aboutInfo"_s, &aboutInfo);
    engine.rootContext()->setContextProperty(u"desktopShell"_s, &desktopShell);
    // A small progress window shows at once while Main builds in slices
    // (JOPL-0229).
    QQmlComponent progress(&engine, u"com.canpicasoft.faristol"_s, u"StartupProgress"_s);
    QQmlComponent main(&engine, u"com.canpicasoft.faristol"_s, u"Main"_s, QQmlComponent::Asynchronous);
    WindowStartup startup(&engine);
    std::unique_ptr<QObject> window;
    std::unique_ptr<IconThemeUpdates> iconThemeUpdates;
#ifdef FARISTOL_FLATPAK_THEME
    monitorFlatpakTheme(app, [&iconThemeUpdates] {
        if (iconThemeUpdates)
            iconThemeUpdates->scheduleRefresh();
    });
#endif
    QObject::connect(&startup, &WindowStartup::ready, &app, [&window, &iconThemeUpdates, &desktopShell](QObject *built) {
        window.reset(built);
        iconThemeUpdates = std::make_unique<IconThemeUpdates>(built);
        // The status icon and an MCP approval request restore this window (issue #40).
        desktopShell.setWindow(qobject_cast<QWindow *>(built));
    });
    QObject::connect(&startup, &WindowStartup::failed, &app, [] {
        QCoreApplication::exit(1);
    });
    if (!startup.start(&progress, &main))
        return 1;
    return app.exec();
}

#include "main.moc"
