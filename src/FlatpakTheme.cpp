#include "FlatpakTheme.h"

#include <KColorScheme>
#include <KConfigGroup>
#include <KIconLoader>
#include <KIconTheme>
#include <KSharedConfig>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QEvent>
#include <QTemporaryDir>
#include <QTimer>

#include <memory>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
using PortalSettings = QMap<QString, QVariantMap>;
const auto portalService = u"org.freedesktop.portal.Desktop"_s;
const auto portalPath = u"/org/freedesktop/portal/desktop"_s;
const auto settingsInterface = u"org.freedesktop.portal.Settings"_s;
const auto kdeSettings = u"org.kde.kdeglobals."_s;

bool paletteGroup(const QString &group)
{
    return group.startsWith(u"Colors:"_s) || group.startsWith(u"ColorEffects:"_s) || group == u"WM"_s || group == u"KDE"_s;
}

// Flatpak shares $XDG_RUNTIME_DIR/app/$FLATPAK_ID with the host at the same path.
// KWin reads KDE_COLOR_SCHEME_PATH on the host to color the window decoration,
// so a snapshot in the sandbox /tmp gives the title bar fallback colors.
std::unique_ptr<QTemporaryDir> createPaletteSnapshot()
{
    const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const auto appId = qEnvironmentVariable("FLATPAK_ID");
    if (QDir::isAbsolutePath(runtime) && !appId.isEmpty() && !appId.contains(u'/')) {
        const QDir shared(runtime + u"/app/"_s + appId);
        if (shared.exists()) {
            auto snapshot = std::make_unique<QTemporaryDir>(shared.filePath(u"palette-XXXXXX"_s));
            if (snapshot->isValid())
                return snapshot;
        }
    }
    return std::make_unique<QTemporaryDir>();
}

class FlatpakTheme final : public QObject
{
    Q_OBJECT

public:
    FlatpakTheme(QApplication &app, std::function<void()> refreshIcons)
        : QObject(&app)
        , application(app)
        , redrawIcons(std::move(refreshIcons))
    {
        qDBusRegisterMetaType<PortalSettings>();
        refreshTimer.setSingleShot(true);
        connect(&refreshTimer, &QTimer::timeout, this, &FlatpakTheme::refresh);
        connect(&app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            // Some portal versions omit notifications from the separate Icons settings page.
            if (state == Qt::ApplicationActive)
                scheduleRefresh();
        });
        QDBusConnection::sessionBus()
            .connect(portalService, portalPath, settingsInterface, u"SettingChanged"_s, this, SLOT(settingChanged(QString, QString, QDBusVariant)));
        refreshTimer.start(0);
    }

private Q_SLOTS:
    void settingChanged(const QString &group, const QString &key, const QDBusVariant &)
    {
        if (group == u"org.freedesktop.appearance"_s
            || (group.startsWith(kdeSettings) && (paletteGroup(group.mid(kdeSettings.size())) || key == u"ColorScheme"_s || key == u"Theme"_s)))
            scheduleRefresh();
    }

private:
    void scheduleRefresh()
    {
        ++settingsVersion;
        // Plasma writes the palette and icon settings in consecutive steps.
        refreshTimer.start(150);
    }

    void refresh()
    {
        const auto version = settingsVersion;
        auto request = QDBusMessage::createMethodCall(portalService, portalPath, settingsInterface, u"ReadAll"_s);
        request << QStringList{kdeSettings + u'*'};
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 1500), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, version](QDBusPendingCallWatcher *finished) {
            const QDBusPendingReply<PortalSettings> reply = *finished;
            finished->deleteLater();
            if (!reply.isValid() || version != settingsVersion)
                return;
            const auto settings = reply.value();
            applyPalette(settings);
            applyIcons(settings.value(kdeSettings + u"Icons"_s).value(u"Theme"_s).toString());
        });
    }

    void applyPalette(const PortalSettings &settings)
    {
        PortalSettings colors;
        for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
            const auto group = it.key().mid(kdeSettings.size());
            if (it.key().startsWith(kdeSettings) && paletteGroup(group))
                colors.insert(group, it.value());
        }
        if (!colors.value(u"Colors:View"_s).contains(u"BackgroundNormal"_s) || colors == activeColors)
            return;

        auto snapshot = createPaletteSnapshot();
        if (!snapshot->isValid())
            return;
        const auto path = snapshot->filePath(u"palette.colors"_s);
        const auto config = KSharedConfig::openConfig(path, KConfig::SimpleConfig);
        for (auto group = colors.cbegin(); group != colors.cend(); ++group) {
            KConfigGroup output(config, group.key());
            const auto &values = group.value();
            for (auto value = values.cbegin(); value != values.cend(); ++value)
                output.writeEntry(value.key(), value.value());
        }
        if (!config->sync())
            return;

        // Plasma replaces kdeglobals atomically and the Flatpak mount keeps the old file.
        // Give KColorScheme, the desktop style and the KWin decoration the same settings as the Qt palette.
        // A new path on each change makes KWin reload it; replacing the snapshot removes the old directory.
        application.setProperty("KDE_COLOR_SCHEME_PATH", path);
        paletteSnapshot = std::move(snapshot);
        activeColors = std::move(colors);
        QApplication::setPalette(KColorScheme::createApplicationPalette(config));
        QEvent paletteChange(QEvent::ApplicationPaletteChange);
        QCoreApplication::sendEvent(&application, &paletteChange);
    }

    void applyIcons(const QString &theme)
    {
        if (theme.isEmpty() || theme == KIconTheme::current())
            return;

        // Keep the theme in this process only and preserve KDE's recoloring icon engine.
        KConfigGroup(iconConfig, u"Icons"_s).writeEntry("Theme", theme, {});
        KIconTheme::reconfigure();
        auto *loader = KIconLoader::global();
        loader->reconfigure(loader->objectName());
        redrawIcons();
    }

    QApplication &application;
    std::function<void()> redrawIcons;
    QTimer refreshTimer;
    quint64 settingsVersion = 0;
    PortalSettings activeColors;
    std::unique_ptr<QTemporaryDir> paletteSnapshot;
    KSharedConfig::Ptr iconConfig = KSharedConfig::openConfig(QString(), KConfig::NoGlobals);
};
} // namespace

void monitorFlatpakTheme(QApplication &app, std::function<void()> refreshIcons)
{
    new FlatpakTheme(app, std::move(refreshIcons));
}

#include "FlatpakTheme.moc"
