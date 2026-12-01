#include "Api.h"
#include <QApplication>
#include <QFontDatabase>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>

using namespace Qt::StringLiterals;

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(u"Joplin Folio"_s);
    app.setOrganizationDomain(u"canpicasoft.com"_s);
    app.setOrganizationName(u"Can Picasoft"_s);
    app.setDesktopFileName(u"com.canpicasoft.joplin-folio"_s);
    app.setWindowIcon(QIcon::fromTheme(u"com.canpicasoft.joplin-folio"_s, QIcon::fromTheme(u"accessories-text-editor"_s)));
    if (QQuickStyle::name().isEmpty())
        QQuickStyle::setStyle(u"org.kde.desktop"_s);
    Api api;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(u"service"_s, &api);
    engine.rootContext()->setContextProperty(u"mono"_s, QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
    engine.loadFromModule("com.canpicasoft.folio", "Main");
    return engine.rootObjects().isEmpty() ? 1 : app.exec();
}
