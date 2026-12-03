#include "Api.h"
#include "Library.h"
#include <QApplication>
#include <QDBusConnection>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTimer>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(com_canpicasoft_folio_markdownPlugin)

using namespace Qt::StringLiterals;

namespace
{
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
        QDBusConnection::sessionBus().connect({}, u"/KIconLoader"_s, u"org.kde.KIconLoader"_s, u"iconChanged"_s, this, SLOT(scheduleRefresh()));
    }

private Q_SLOTS:
    void scheduleRefresh()
    {
        // Defer the redraw until the KDE platform theme has processed the notification.
        m_refresh.start();
    }

private:
    QTimer m_refresh;
};
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(u"Joplin Folio"_s);
    app.setApplicationVersion(QStringLiteral(FOLIO_VERSION_STRING));
    app.setOrganizationDomain(u"canpicasoft.com"_s);
    app.setOrganizationName(u"Can Picasoft"_s);
    app.setDesktopFileName(u"com.canpicasoft.joplin-folio"_s);
    app.setWindowIcon(QIcon::fromTheme(u"com.canpicasoft.joplin-folio"_s, QIcon::fromTheme(u"accessories-text-editor"_s)));
    if (QQuickStyle::name().isEmpty())
        QQuickStyle::setStyle(u"org.kde.desktop"_s);
    Api service;
    Library library(&service);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(u"library"_s, &library);
    engine.loadFromModule("com.canpicasoft.folio", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    IconThemeUpdates iconThemeUpdates(engine.rootObjects().constFirst());
    return app.exec();
}

#include "main.moc"
