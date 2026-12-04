#include <QApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickStyle>

#include <iostream>
#include <memory>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));

    // Aliases keep modules with the same type names from colliding.
    QByteArray qml = "import QtQml\n";
    int number = 0;
    for (const QString &module : app.arguments().mid(1)) {
        qml += "import " + module.toUtf8() + " as Module" + QByteArray::number(++number) + '\n';
    }
    qml += "QtObject {}\n";

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qml, QUrl(QStringLiteral("qrc:/package-imports.qml")));
    const std::unique_ptr<QObject> object(component.create());
    if (!object) {
        std::cerr << component.errorString().toStdString();
        return 1;
    }
    return 0;
}
