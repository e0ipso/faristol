#include "JoplinServerCredentials.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <memory>
#include <optional>
#include <sys/stat.h>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;
using Result = JoplinServerCredentials::Result;
using Status = JoplinServerCredentials::Status;
using Storage = JoplinServerCredentials::Storage;

namespace
{
const auto serverUrl = u"https://joplin.example.com"_s;
const auto email = u"reader@example.com"_s;
const auto token = u"session-4f1c9a7e2b"_s;
const auto password = u"correct horse battery staple"_s;

// Runs one store call. Returns its result, or nothing when the store answered during the call,
// answered more than once, or did not answer within the timeout.
template<typename Call>
std::optional<Result> callStore(Call &&call, std::chrono::milliseconds timeout = 10s)
{
    const auto received = std::make_shared<QList<Result>>();
    call([received](const Result &result) {
        received->append(result);
    });
    if (!received->isEmpty())
        return std::nullopt;
    if (!QTest::qWaitFor(
            [&received] {
                return !received->isEmpty();
            },
            timeout))
        return std::nullopt;
    QTest::qWait(20);
    return received->size() == 1 ? std::optional(received->first()) : std::nullopt;
}

std::optional<Result> save(JoplinServerCredentials &store, const QString &session, std::chrono::milliseconds timeout = 10s)
{
    return callStore(
        [&](auto done) {
            store.save({serverUrl, email, session, password}, done);
        },
        timeout);
}

std::optional<Result> load(JoplinServerCredentials &store)
{
    return callStore([&](auto done) {
        store.load(serverUrl, email, done);
    });
}

int fileMode(const QString &path)
{
    struct stat status;
    return ::lstat(QFile::encodeName(path).constData(), &status) == 0 ? int(status.st_mode & 07777) : -1;
}

// The one file that the store keeps in `directory`, or an empty string.
QString storedFile(const QString &directory)
{
    const auto files = QDir(directory).entryList(QDir::Files | QDir::System | QDir::Hidden);
    return files.size() == 1 ? QDir(directory).filePath(files.first()) : QString();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString systemStoreDirectory()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(u"joplin-server"_s);
}
}

class CredentialStoreTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void urlValidator_data();
    void urlValidator();
    void refusesUnsafeFile_data();
    void refusesUnsafeFile();
    void systemKeyringFallsBack();

private:
    QTemporaryDir m_noBus;
};

void CredentialStoreTest::initTestCase()
{
    QVERIFY(m_noBus.isValid());
    // QtKeychain reaches the Secret Service and KWallet through the session bus. An address with
    // no bus behind it makes the system keyring unavailable, so no test touches a real keyring.
    const QByteArray noBus = "unix:path=" + QFile::encodeName(QDir(m_noBus.path()).filePath(u"no-bus"_s));
    qputenv("DBUS_SESSION_BUS_ADDRESS", noBus);
    QStandardPaths::setTestModeEnabled(true);
    QDir(systemStoreDirectory()).removeRecursively();
}

void CredentialStoreTest::cleanupTestCase()
{
    QDir(systemStoreDirectory()).removeRecursively();
}

void CredentialStoreTest::urlValidator_data()
{
    QTest::addColumn<QString>("url");
    // Empty when Faristol must refuse the address.
    QTest::addColumn<QString>("normalized");

    QTest::newRow("https in capitals with the default port") << u"HTTPS://Joplin.Example.COM:443//"_s << u"https://joplin.example.com"_s;
    QTest::newRow("https with a port and a path") << u"https://example.com:8443/joplin/"_s << u"https://example.com:8443/joplin"_s;
    QTest::newRow("http to localhost") << u"http://localhost:22300"_s << u"http://localhost:22300"_s;
    QTest::newRow("http to 127.0.0.0/8") << u"http://127.45.6.7"_s << u"http://127.45.6.7"_s;
    QTest::newRow("http to ::1") << u"http://[::1]:22300"_s << u"http://[::1]:22300"_s;

    QTest::newRow("http to a remote host") << u"http://joplin.example.com"_s << QString();
    QTest::newRow("http to a private address") << u"http://192.168.1.10:22300"_s << QString();
    QTest::newRow("http to a name that starts with localhost") << u"http://localhost.example.com"_s << QString();
    QTest::newRow("ftp") << u"ftp://joplin.example.com"_s << QString();
    QTest::newRow("no scheme") << u"joplin.example.com"_s << QString();
    QTest::newRow("https with no host") << u"https://"_s << QString();
    QTest::newRow("user name and password") << u"https://reader:secret@joplin.example.com"_s << QString();
}

void CredentialStoreTest::urlValidator()
{
    QFETCH(QString, url);
    QFETCH(QString, normalized);

    const auto problem = joplinServerUrlProblem(url);
    QCOMPARE(normalizedJoplinServerUrl(url), normalized);
    QCOMPARE(problem.isEmpty(), !normalized.isEmpty());
    QVERIFY(!problem.contains(u"secret"_s));
}

void CredentialStoreTest::refusesUnsafeFile_data()
{
    QTest::addColumn<QString>("change");
    QTest::newRow("group-readable file") << u"group-readable"_s;
    QTest::newRow("symbolic link") << u"symlink"_s;
    QTest::newRow("shared folder") << u"shared-folder"_s;
}

// A session file that others can read or replace is never read, and a save never writes through a
// link or into a shared folder.
void CredentialStoreTest::refusesUnsafeFile()
{
    QFETCH(QString, change);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto directory = QDir(root.path()).filePath(u"credentials"_s);
    JoplinServerCredentials store(directory, nullptr);
    const auto saved = save(store, token);
    QVERIFY(saved && saved->status == Status::Ok);
    const auto path = storedFile(directory);
    QVERIFY(!path.isEmpty());
    const auto target = QDir(root.path()).filePath(u"elsewhere.json"_s);

    if (change == u"group-readable"_s) {
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup));
    } else if (change == u"symlink"_s) {
        QVERIFY(QFile::rename(path, target));
        QVERIFY(QFile::link(target, path));
    } else {
        QVERIFY(QFile::setPermissions(directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup));
    }

    const auto loaded = load(store);
    QVERIFY(loaded);
    QCOMPARE(loaded->status, Status::Failed);
    QVERIFY(loaded->credentials.sessionToken.isEmpty());
    QVERIFY(!loaded->problem.isEmpty());
    QVERIFY(!loaded->problem.contains(token));

    if (change == u"group-readable"_s)
        return;
    const auto before = readFile(change == u"symlink"_s ? target : path);
    const auto overwritten = save(store, u"session-new"_s);
    QVERIFY(overwritten);
    QCOMPARE(overwritten->status, Status::Failed);
    QCOMPARE(readFile(change == u"symlink"_s ? target : path), before);
}

// Without a keyring, the session goes to an owner-only file that never holds the password, so the
// next session that ends asks for the password again.
void CredentialStoreTest::systemKeyringFallsBack()
{
#ifndef Q_OS_LINUX
    QSKIP("Only Linux reaches the keyring through the D-Bus session bus that initTestCase disables.");
#endif
    JoplinServerCredentials store;
    QElapsedTimer timer;
    timer.start();
    const auto saved = save(store, token, JoplinServerCredentials::keyringTimeout + 2s);
    QVERIFY(saved);
    QVERIFY(timer.elapsed() <= (JoplinServerCredentials::keyringTimeout + 500ms).count());
    QCOMPARE(saved->status, Status::Ok);
    QCOMPARE(saved->storage, Storage::File);
    QVERIFY(!store.keyringAvailable());

    const auto directory = systemStoreDirectory();
    QCOMPARE(fileMode(directory), 0700);
    const auto path = storedFile(directory);
    QVERIFY(!path.isEmpty());
    QCOMPARE(fileMode(path), 0600);
    QVERIFY(!readFile(path).contains(password.toUtf8()));

    const auto loaded = load(store);
    QVERIFY(loaded);
    QCOMPARE(loaded->status, Status::Ok);
    QCOMPARE(loaded->credentials.sessionToken, token);
    QVERIFY(loaded->passwordRequired());
}

QTEST_GUILESS_MAIN(CredentialStoreTest)
#include "credentialstoretest.moc"
