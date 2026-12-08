#include "MarkdownSourceText.h"
#include <QQmlContext>
#include <QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuickTest/quicktest.h>

using namespace Qt::StringLiterals;

Q_IMPORT_QML_PLUGIN(com_canpicasoft_faristol_markdownPlugin)

// Gives tst_markdown_editor.qml the helpers of raw Markdown mode as `harnessSourceText`. The app
// calls them from C++ only.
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

public Q_SLOTS:
    void qmlEngineAvailable(QQmlEngine *engine)
    {
        engine->rootContext()->setContextProperty(u"harnessSourceText"_s, this);
    }
};

QUICK_TEST_MAIN_WITH_SETUP(faristol, Setup)

#include "quicktest.moc"
