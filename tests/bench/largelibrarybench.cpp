// The large library benchmark (JOPL-0207). tst_large_library.qml opens Faristol's Main window on
// the sync folder that generate_library.py wrote, and this harness gives it the library, the
// folder's manifest, disposable settings and the process memory. run-large-library.sh runs it.
#include "Api.h"
#include "Library.h"
#include "WindowStartup.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSettings>
#include <QTemporaryDir>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuickTest/quicktest.h>
#include <cstdio>
#include <memory>

using namespace Qt::StringLiterals;

Q_IMPORT_QML_PLUGIN(com_canpicasoft_faristol_markdownPlugin)

namespace
{
// A value from /proc/self/status, such as "VmRSS:", in KiB, or -1.
double memoryStatus(const QByteArray &key)
{
    QFile status(u"/proc/self/status"_s);
    if (!status.open(QIODevice::ReadOnly))
        return -1;
    for (const auto &line : status.readAll().split('\n')) {
        if (line.startsWith(key))
            return line.mid(key.size()).trimmed().split(' ').first().toDouble();
    }
    return -1;
}
} // namespace

class BenchHarness : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap manifest READ manifest CONSTANT)
    Q_PROPERTY(int stepLimit READ stepLimit CONSTANT)

public:
    // The longest wait for one measured step, in seconds: FARISTOL_BENCH_STEP_LIMIT, or 30 minutes.
    int stepLimit() const
    {
        bool valid = false;
        const auto seconds = qEnvironmentVariableIntValue("FARISTOL_BENCH_STEP_LIMIT", &valid);
        return valid && seconds > 0 ? seconds : 30 * 60;
    }

    // FARISTOL_BENCH_LIBRARY names the generator's output directory.
    QVariantMap manifest() const
    {
        const QDir library(qEnvironmentVariable("FARISTOL_BENCH_LIBRARY"));
        QFile file(library.filePath(u"manifest.json"_s));
        if (library.path() == u"."_s || !file.open(QIODevice::ReadOnly))
            return {};
        auto values = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
        values.insert(u"syncFolder"_s, library.filePath(values.value(u"syncFolder"_s).toString()));
        return values;
    }

    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value)
    {
        QSettings().setValue(key, value);
    }

    Q_INVOKABLE void clearSettings()
    {
        QSettings().clear();
    }

    // The resident memory now, in KiB, after resetting the peak (Linux /proc/self/clear_refs).
    Q_INVOKABLE double resetPeakMemory() const
    {
        QFile clear(u"/proc/self/clear_refs"_s);
        if (!clear.open(QIODevice::WriteOnly) || clear.write("5") != 1)
            return -1;
        clear.close();
        return memoryStatus("VmRSS:");
    }

    Q_INVOKABLE double residentMemory() const
    {
        return memoryStatus("VmRSS:");
    }

    // The peak resident memory since resetPeakMemory, in KiB.
    Q_INVOKABLE double peakMemory() const
    {
        return memoryStatus("VmHWM:");
    }

    // Prints a report line on standard output, apart from QtTest's own messages.
    Q_INVOKABLE void print(const QString &line) const
    {
        std::fputs(qPrintable(line + u'\n'), stdout);
        std::fflush(stdout);
    }
};

class BenchSetup : public QObject
{
    Q_OBJECT

public:
    BenchSetup()
    {
        // The benchmark reads a local folder only. Any network request fails at this proxy.
        QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, u"127.0.0.1"_s, 9));
        if (!indexDir.isValid())
            qFatal("Could not create a disposable search index folder");
        service = std::make_unique<Api>();
        // The search index stays in a temporary directory, never the user's cache (JOPL-0209).
        library = std::make_unique<Library>(service.get(), nullptr, indexDir.path());
    }

public Q_SLOTS:
    void qmlEngineAvailable(QQmlEngine *engine)
    {
        if (!settingsDir.isValid())
            qFatal("Could not create disposable Faristol settings");
        // Faristol's settings stay in a temporary directory, never the user's.
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settingsDir.path());
        engine->rootContext()->setContextProperty(u"library"_s, library.get());
        engine->rootContext()->setContextProperty(u"harnessBench"_s, &bench);
        // The benchmark opens Main as the app does: progress first, then Main in slices (JOPL-0229).
        engine->rootContext()->setContextProperty(u"harnessStartup"_s, new WindowStartup(engine, engine));
    }

private:
    QTemporaryDir settingsDir;
    QTemporaryDir indexDir;
    BenchHarness bench;
    std::unique_ptr<Api> service;
    std::unique_ptr<Library> library;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(u"Faristol benchmark"_s);
    app.setOrganizationDomain(u"faristol.test"_s);
    BenchSetup setup;
    return quick_test_main_with_setup(argc, argv, "faristol_large_library", nullptr, &setup);
}

#include "largelibrarybench.moc"
