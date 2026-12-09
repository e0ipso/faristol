#include "MarkdownSourceText.h"
#include <QBuffer>
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QQmlContext>
#include <QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuickTest/quicktest.h>

using namespace Qt::StringLiterals;

Q_IMPORT_QML_PLUGIN(com_canpicasoft_faristol_markdownPlugin)

// Gives tst_markdown_editor.qml the helpers of raw Markdown mode as `harnessSourceText`. The app
// calls them from C++ only. It also fills the clipboard for the paste tests.
class Setup : public QObject
{
    Q_OBJECT

public:
    Q_INVOKABLE static QString normalise(const QString &text)
    {
        return MarkdownSourceText::normalise(text);
    }

    Q_INVOKABLE static QString restoreSource(const QString &original, const QString &edited)
    {
        return MarkdownSourceText::restoreSource(original, edited);
    }

    // Puts a 4 x 3 px PNG on the clipboard, with the plain text `text` when it is not empty.
    Q_INVOKABLE static void setClipboardImage(const QString &text)
    {
        QImage image(4, 3, QImage::Format_RGB32);
        image.fill(Qt::red);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        auto *data = new QMimeData;
        data->setData(u"image/png"_s, png);
        if (!text.isEmpty())
            data->setText(text);
        QGuiApplication::clipboard()->setMimeData(data);
    }

    // Puts the file URLs `urls` on the clipboard, as a file manager copies files.
    Q_INVOKABLE static void setClipboardUrls(const QList<QUrl> &urls)
    {
        auto *data = new QMimeData;
        data->setUrls(urls);
        QGuiApplication::clipboard()->setMimeData(data);
    }

    Q_INVOKABLE static void setClipboardText(const QString &text)
    {
        QGuiApplication::clipboard()->setText(text);
    }

    Q_INVOKABLE static bool isFile(const QUrl &url)
    {
        return url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile();
    }

public Q_SLOTS:
    void qmlEngineAvailable(QQmlEngine *engine)
    {
        engine->rootContext()->setContextProperty(u"harnessSourceText"_s, this);
    }
};

QUICK_TEST_MAIN_WITH_SETUP(faristol, Setup)

#include "quicktest.moc"
