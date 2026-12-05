#include "Library.h"
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>

using namespace Qt::StringLiterals;

class AttachmentCacheTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void cleansAbandonedCopiesAndKeepsLiveOnes()
    {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(u"XDG_CACHE_HOME"_s, fixture.filePath(u"cache"_s));
        environment.insert(u"XDG_DATA_HOME"_s, fixture.filePath(u"data"_s));
        environment.insert(u"FLATPAK_ID"_s, u"com.canpicasoft.joplin-folio"_s);

        QProcess abandoned;
        QProcess active;
        for (auto *process : {&abandoned, &active}) {
            process->setProcessEnvironment(environment);
            process->start(QCoreApplication::applicationFilePath(), {u"--hold-copy"_s});
            QVERIFY2(process->waitForReadyRead(), qPrintable(QString::fromUtf8(process->readAllStandardError())));
        }
        const auto abandonedCopy = QString::fromUtf8(abandoned.readLine()).trimmed();
        const auto activeCopy = QString::fromUtf8(active.readLine()).trimmed();
        QVERIFY(abandonedCopy.startsWith(fixture.filePath(u"cache/"_s)));
        QVERIFY(activeCopy.startsWith(fixture.filePath(u"cache/"_s)));
        QVERIFY(QFileInfo::exists(abandonedCopy));
        QVERIFY(QFileInfo::exists(activeCopy));

        abandoned.kill();
        QVERIFY(abandoned.waitForFinished());
        QVERIFY(QFileInfo::exists(abandonedCopy));

        QProcess restarted;
        restarted.setProcessEnvironment(environment);
        restarted.start(QCoreApplication::applicationFilePath(), {u"--clean-cache"_s});
        QVERIFY2(restarted.waitForFinished(), qPrintable(restarted.errorString()));
        QCOMPARE(restarted.exitStatus(), QProcess::NormalExit);
        QCOMPARE(restarted.exitCode(), 0);
        active.kill();
        QVERIFY(active.waitForFinished());
        QVERIFY(QFileInfo::exists(activeCopy));
        QVERIFY(!QFileInfo::exists(abandonedCopy));
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto arguments = app.arguments();
    if (arguments.contains(u"--clean-cache"_s)) {
        Library library(nullptr);
        return 0;
    }
    if (arguments.contains(u"--hold-copy"_s)) {
        const auto id = u"c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3"_s;
        Library library(nullptr);
        library.openFixture({}, {});
        QSignalSpy changed(&library, &Library::resourceChanged);
        auto resource = library.resource(id);
        if (resource.value(u"state"_s) == u"loading"_s && (changed.count() > 0 || changed.wait()))
            resource = library.resource(id);
        if (resource.value(u"state"_s) != u"ready"_s)
            return 1;
        QTextStream stream(stdout);
        stream << QUrl(resource.value(u"source"_s).toString()).toLocalFile() << Qt::endl;
        return app.exec();
    }
    AttachmentCacheTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "attachmentcachetest.moc"
