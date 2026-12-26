#include "JoplinServerCredentials.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <memory>
#include <optional>
#include <sys/stat.h>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;
using Credentials = JoplinServerCredentials::Credentials;
using Result = JoplinServerCredentials::Result;
using Status = JoplinServerCredentials::Status;
using Storage = JoplinServerCredentials::Storage;
using Keyring = JoplinServerCredentials::Keyring;
using Outcome = Keyring::Outcome;

namespace
{
const auto serverUrl = u"HTTPS://Joplin.Example.COM:443/"_s;
const auto normalizedUrl = u"https://joplin.example.com"_s;
const auto email = u"reader@example.com"_s;
const auto token = u"session-4f1c9a7e2b"_s;
const auto password = u"correct horse battery staple"_s;

struct KeyringState {
    QHash<QString, QByteArray> entries;
    int calls = 0;
    // A locked keyring answers every call with Unavailable, as a working one that refuses access.
    bool locked = false;
    // The answers that a silent keyring holds back.
    QList<Keyring::Answer> pending;
};

// A keyring in memory. A failing keyring reports Unavailable at once, and a silent one never
// answers by itself.
class FakeKeyring final : public Keyring
{
public:
    enum class Mode {
        Working,
        Failing,
        Silent
    };

    FakeKeyring(Mode mode, std::shared_ptr<KeyringState> state)
        : m_mode(mode)
        , m_state(std::move(state))
    {
    }

    void read(const QString &key, Answer answer) override
    {
        respond(std::move(answer), [this, key](const Answer &done) {
            const auto entry = m_state->entries.constFind(key);
            entry == m_state->entries.cend() ? done(Outcome::NotFound, {}) : done(Outcome::Ok, *entry);
        });
    }

    void write(const QString &key, const QByteArray &secret, Answer answer) override
    {
        respond(std::move(answer), [this, key, secret](const Answer &done) {
            m_state->entries.insert(key, secret);
            done(Outcome::Ok, {});
        });
    }

    void remove(const QString &key, Answer answer) override
    {
        respond(std::move(answer), [this, key](const Answer &done) {
            done(m_state->entries.remove(key) ? Outcome::Ok : Outcome::NotFound, {});
        });
    }

private:
    void respond(Answer answer, const std::function<void(const Answer &)> &work)
    {
        ++m_state->calls;
        if (m_mode == Mode::Failing || (m_mode == Mode::Working && m_state->locked))
            answer(Outcome::Unavailable, {});
        else if (m_mode == Mode::Working)
            work(answer);
        else
            m_state->pending.append(std::move(answer));
    }

    const Mode m_mode;
    const std::shared_ptr<KeyringState> m_state;
};

// Runs one store call. Returns its result, or nothing when the store answered during the call,
// answered more than once, or did not answer within the timeout.
template<typename Call>
std::optional<Result> callStore(Call &&call, std::chrono::milliseconds timeout = 10s)
{
    const auto received = std::make_shared<QList<Result>>();
    call([received](const Result &result) {
        received->append(result);
    });
    if (!received->isEmpty()) {
        qWarning("The store answered during the call.");
        return std::nullopt;
    }
    if (!QTest::qWaitFor(
            [&received] {
                return !received->isEmpty();
            },
            timeout))
        return std::nullopt;
    QTest::qWait(20);
    return received->size() == 1 ? std::optional(received->first()) : std::nullopt;
}

int fileMode(const QString &path)
{
    struct stat status;
    return ::lstat(QFile::encodeName(path).constData(), &status) == 0 ? int(status.st_mode & 07777) : -1;
}

QStringList storedFiles(const QString &directory)
{
    return QDir(directory).entryList(QDir::Files | QDir::System | QDir::Hidden, QDir::Name);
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
    void fileRoundTrip();
    void refusesUnsafeFile_data();
    void refusesUnsafeFile();
    void keyringRoundTrip();
    void unavailableKeyringFallsBack_data();
    void unavailableKeyringFallsBack();
    void systemKeyringFallsBack();
    void clearReportsAKeyringThatMayKeepTheEntry();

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

    QTest::newRow("https") << u"https://joplin.example.com"_s << u"https://joplin.example.com"_s;
    QTest::newRow("https in capitals with the default port") << u"HTTPS://Joplin.Example.COM:443//"_s << u"https://joplin.example.com"_s;
    QTest::newRow("https with a port and a path") << u"https://example.com:8443/joplin/"_s << u"https://example.com:8443/joplin"_s;
    QTest::newRow("surrounding spaces") << u"  https://example.com  "_s << u"https://example.com"_s;
    QTest::newRow("http to localhost") << u"http://localhost:22300"_s << u"http://localhost:22300"_s;
    QTest::newRow("http to LOCALHOST on port 80") << u"http://LOCALHOST:80/"_s << u"http://localhost"_s;
    QTest::newRow("http to 127.0.0.1") << u"http://127.0.0.1:22300/"_s << u"http://127.0.0.1:22300"_s;
    QTest::newRow("http to 127.0.0.0/8") << u"http://127.45.6.7"_s << u"http://127.45.6.7"_s;
    QTest::newRow("http to ::1") << u"http://[::1]:22300"_s << u"http://[::1]:22300"_s;

    QTest::newRow("http to a remote host") << u"http://joplin.example.com"_s << QString();
    QTest::newRow("http to a private address") << u"http://192.168.1.10:22300"_s << QString();
    QTest::newRow("http to 128.0.0.1") << u"http://128.0.0.1"_s << QString();
    QTest::newRow("http to another IPv6 address") << u"http://[::2]"_s << QString();
    QTest::newRow("http to a name that starts with localhost") << u"http://localhost.example.com"_s << QString();
    QTest::newRow("http to a localhost subdomain") << u"http://joplin.localhost"_s << QString();
    QTest::newRow("ftp") << u"ftp://joplin.example.com"_s << QString();
    QTest::newRow("file") << u"file:///home/reader/joplin"_s << QString();
    QTest::newRow("no scheme") << u"joplin.example.com"_s << QString();
    QTest::newRow("empty") << QString() << QString();
    QTest::newRow("https with no host") << u"https://"_s << QString();
    QTest::newRow("https with a path and no host") << u"https:///joplin"_s << QString();
    QTest::newRow("user name and password") << u"https://reader:secret@joplin.example.com"_s << QString();
    QTest::newRow("query") << u"https://joplin.example.com/?user=reader"_s << QString();
    QTest::newRow("fragment") << u"https://joplin.example.com/#top"_s << QString();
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

void CredentialStoreTest::fileRoundTrip()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto directory = QDir(root.path()).filePath(u"credentials"_s);
    JoplinServerCredentials store(directory, nullptr);
    QVERIFY(!store.keyringAvailable());

    const auto saved = callStore([&](auto done) {
        store.save({serverUrl, email, token, password}, done);
    });
    QVERIFY(saved);
    QCOMPARE(saved->status, Status::Ok);
    QCOMPARE(saved->storage, Storage::File);
    QVERIFY(saved->problem.isEmpty());

    QCOMPARE(fileMode(directory), 0700);
    const auto files = storedFiles(directory);
    QCOMPARE(files.size(), 1);
    const auto path = QDir(directory).filePath(files.first());
    QCOMPARE(fileMode(path), 0600);
    const auto data = readFile(path);
    QVERIFY(!data.contains(password.toUtf8()));
    const auto stored = QJsonDocument::fromJson(data).object();
    QCOMPARE(stored.keys(), (QStringList{u"email"_s, u"serverUrl"_s, u"sessionToken"_s}));
    QCOMPARE(stored.value(u"serverUrl"_s).toString(), normalizedUrl);
    QCOMPARE(stored.value(u"email"_s).toString(), email);
    QCOMPARE(stored.value(u"sessionToken"_s).toString(), token);

    // A new store, as after a restart, finds the session under any spelling of the same URL.
    JoplinServerCredentials restarted(directory, nullptr);
    const auto loaded = callStore([&](auto done) {
        restarted.load(u"https://JOPLIN.example.com/"_s, email, done);
    });
    QVERIFY(loaded);
    QCOMPARE(loaded->status, Status::Ok);
    QCOMPARE(loaded->storage, Storage::File);
    QCOMPARE(loaded->credentials.serverUrl, normalizedUrl);
    QCOMPARE(loaded->credentials.email, email);
    QCOMPARE(loaded->credentials.sessionToken, token);
    QVERIFY(loaded->credentials.password.isEmpty());
    QVERIFY(loaded->passwordRequired());

    // The server URL and the email identify the account.
    for (const auto &[otherUrl, otherEmail] : {std::pair(serverUrl, u"writer@example.com"_s), std::pair(u"https://other.example.com"_s, email)}) {
        const auto missing = callStore([&](auto done) {
            restarted.load(otherUrl, otherEmail, done);
        });
        QVERIFY(missing);
        QCOMPARE(missing->status, Status::NotFound);
        QCOMPARE(missing->storage, Storage::None);
    }

    const auto second = callStore([&](auto done) {
        restarted.save({serverUrl, u"writer@example.com"_s, u"session-second"_s, {}}, done);
    });
    QVERIFY(second);
    QCOMPARE(second->status, Status::Ok);
    QCOMPARE(storedFiles(directory).size(), 2);

    const auto cleared = callStore([&](auto done) {
        restarted.clear(serverUrl, email, done);
    });
    QVERIFY(cleared);
    QCOMPARE(cleared->status, Status::Ok);
    QCOMPARE(storedFiles(directory).size(), 1);
    const auto gone = callStore([&](auto done) {
        restarted.load(serverUrl, email, done);
    });
    QVERIFY(gone);
    QCOMPARE(gone->status, Status::NotFound);
    const auto kept = callStore([&](auto done) {
        restarted.load(serverUrl, u"writer@example.com"_s, done);
    });
    QVERIFY(kept);
    QCOMPARE(kept->status, Status::Ok);
    QCOMPARE(kept->credentials.sessionToken, u"session-second"_s);

    // Calls with a refused URL, no email or no session token fail and write nothing.
    const QList<Credentials> refused{{u"http://joplin.example.com"_s, email, token, password},
                                     {serverUrl, u"  "_s, token, password},
                                     {serverUrl, u"third@example.com"_s, {}, password}};
    for (const auto &credentials : refused) {
        const auto result = callStore([&](auto done) {
            restarted.save(credentials, done);
        });
        QVERIFY(result);
        QCOMPARE(result->status, Status::Failed);
        QVERIFY(!result->problem.isEmpty());
        QVERIFY(!result->problem.contains(token));
        QVERIFY(!result->problem.contains(password));
    }
    QCOMPARE(storedFiles(directory).size(), 1);
    const auto badLoad = callStore([&](auto done) {
        restarted.load(u"ftp://joplin.example.com"_s, email, done);
    });
    QVERIFY(badLoad);
    QCOMPARE(badLoad->status, Status::Failed);
    QVERIFY(!badLoad->problem.isEmpty());
}

void CredentialStoreTest::refusesUnsafeFile_data()
{
    QTest::addColumn<QString>("change");
    QTest::newRow("group-readable file") << u"group-readable"_s;
    QTest::newRow("symbolic link") << u"symlink"_s;
    QTest::newRow("shared folder") << u"shared-folder"_s;
}

void CredentialStoreTest::refusesUnsafeFile()
{
    QFETCH(QString, change);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto directory = QDir(root.path()).filePath(u"credentials"_s);
    JoplinServerCredentials store(directory, nullptr);
    const auto saved = callStore([&](auto done) {
        store.save({serverUrl, email, token, {}}, done);
    });
    QVERIFY(saved);
    QCOMPARE(saved->status, Status::Ok);
    const auto files = storedFiles(directory);
    QCOMPARE(files.size(), 1);
    const auto path = QDir(directory).filePath(files.first());
    const auto target = QDir(root.path()).filePath(u"elsewhere.json"_s);

    if (change == u"group-readable"_s) {
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup));
    } else if (change == u"symlink"_s) {
        QVERIFY(QFile::rename(path, target));
        QVERIFY(QFile::link(target, path));
        QVERIFY(QFileInfo(path).isSymLink());
    } else {
        QVERIFY(QFile::setPermissions(directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup));
    }

    const auto loaded = callStore([&](auto done) {
        store.load(serverUrl, email, done);
    });
    QVERIFY(loaded);
    QCOMPARE(loaded->status, Status::Failed);
    QVERIFY(loaded->credentials.sessionToken.isEmpty());
    QVERIFY(!loaded->problem.isEmpty());
    QVERIFY(!loaded->problem.contains(token));

    if (change == u"group-readable"_s)
        return;
    // A save never writes through a link or into a shared folder.
    const auto before = readFile(change == u"symlink"_s ? target : path);
    const auto overwritten = callStore([&](auto done) {
        store.save({serverUrl, email, u"session-new"_s, {}}, done);
    });
    QVERIFY(overwritten);
    QCOMPARE(overwritten->status, Status::Failed);
    QVERIFY(!overwritten->problem.isEmpty());
    QCOMPARE(readFile(change == u"symlink"_s ? target : path), before);
}

void CredentialStoreTest::keyringRoundTrip()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto directory = QDir(root.path()).filePath(u"credentials"_s);
    {
        // An earlier session that had no keyring left a session file.
        JoplinServerCredentials fileOnly(directory, nullptr);
        const auto saved = callStore([&](auto done) {
            fileOnly.save({serverUrl, email, u"session-old"_s, password}, done);
        });
        QVERIFY(saved);
        QCOMPARE(saved->storage, Storage::File);
    }
    QCOMPARE(storedFiles(directory).size(), 1);

    const auto state = std::make_shared<KeyringState>();
    JoplinServerCredentials store(directory, std::make_unique<FakeKeyring>(FakeKeyring::Mode::Working, state));
    const auto fromFile = callStore([&](auto done) {
        store.load(serverUrl, email, done);
    });
    QVERIFY(fromFile);
    QCOMPARE(fromFile->status, Status::Ok);
    QCOMPARE(fromFile->storage, Storage::File);
    QCOMPARE(fromFile->credentials.sessionToken, u"session-old"_s);
    QVERIFY(fromFile->passwordRequired());

    const auto saved = callStore([&](auto done) {
        store.save({serverUrl, email, token, password}, done);
    });
    QVERIFY(saved);
    QCOMPARE(saved->status, Status::Ok);
    QCOMPARE(saved->storage, Storage::Keyring);
    // The keyring now holds the session, so the store removed the file.
    QVERIFY(storedFiles(directory).isEmpty());
    const auto key = normalizedUrl + u'|' + email;
    QCOMPARE(state->entries.keys(), QStringList{key});
    const auto secret = QJsonDocument::fromJson(state->entries.value(key)).object();
    QCOMPARE(secret.value(u"password"_s).toString(), password);
    QCOMPARE(secret.value(u"sessionToken"_s).toString(), token);

    const auto loaded = callStore([&](auto done) {
        store.load(u"https://joplin.example.com"_s, email, done);
    });
    QVERIFY(loaded);
    QCOMPARE(loaded->status, Status::Ok);
    QCOMPARE(loaded->storage, Storage::Keyring);
    QCOMPARE(loaded->credentials.serverUrl, normalizedUrl);
    QCOMPARE(loaded->credentials.email, email);
    QCOMPARE(loaded->credentials.sessionToken, token);
    QCOMPARE(loaded->credentials.password, password);
    QVERIFY(!loaded->passwordRequired());

    const auto cleared = callStore([&](auto done) {
        store.clear(serverUrl, email, done);
    });
    QVERIFY(cleared);
    QCOMPARE(cleared->status, Status::Ok);
    QVERIFY(state->entries.isEmpty());
    const auto gone = callStore([&](auto done) {
        store.load(serverUrl, email, done);
    });
    QVERIFY(gone);
    QCOMPARE(gone->status, Status::NotFound);
    QVERIFY(store.keyringAvailable());
}

void CredentialStoreTest::unavailableKeyringFallsBack_data()
{
    QTest::addColumn<bool>("silent");
    QTest::newRow("keyring error") << false;
    QTest::newRow("keyring never answers") << true;
}

void CredentialStoreTest::unavailableKeyringFallsBack()
{
    QFETCH(bool, silent);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto directory = QDir(root.path()).filePath(u"credentials"_s);
    const auto state = std::make_shared<KeyringState>();
    JoplinServerCredentials store(directory, std::make_unique<FakeKeyring>(silent ? FakeKeyring::Mode::Silent : FakeKeyring::Mode::Failing, state));
    QVERIFY(store.keyringAvailable());

    const auto received = std::make_shared<QList<Result>>();
    QElapsedTimer timer;
    timer.start();
    store.save({serverUrl, email, token, password}, [received](const Result &result) {
        received->append(result);
    });
    QVERIFY(QTest::qWaitFor(
        [&received] {
            return !received->isEmpty();
        },
        JoplinServerCredentials::keyringTimeout + 2s));
    const auto elapsed = std::chrono::milliseconds(timer.elapsed());
    QVERIFY2(elapsed <= JoplinServerCredentials::keyringTimeout + 500ms, qPrintable(QString::number(elapsed.count())));
    if (silent) {
        // Qt may fire a long single-shot timer up to 5% early.
        QVERIFY2(elapsed >= JoplinServerCredentials::keyringTimeout * 9 / 10, qPrintable(QString::number(elapsed.count())));
        // An answer after the timeout changes nothing.
        QCOMPARE(state->pending.size(), 1);
        state->pending.takeFirst()(Outcome::Ok, {});
    }
    QTest::qWait(20);
    QCOMPARE(received->size(), 1);
    QCOMPARE(received->first().status, Status::Ok);
    QCOMPARE(received->first().storage, Storage::File);
    QVERIFY(!store.keyringAvailable());

    const auto files = storedFiles(directory);
    QCOMPARE(files.size(), 1);
    const auto path = QDir(directory).filePath(files.first());
    QCOMPARE(fileMode(path), 0600);
    QVERIFY(!readFile(path).contains(password.toUtf8()));

    // The store does not ask the keyring again in this session.
    timer.restart();
    const auto loaded = callStore([&](auto done) {
        store.load(serverUrl, email, done);
    });
    QVERIFY(loaded);
    QVERIFY(timer.elapsed() < 1000);
    QCOMPARE(loaded->status, Status::Ok);
    QCOMPARE(loaded->storage, Storage::File);
    QCOMPARE(loaded->credentials.sessionToken, token);
    QVERIFY(loaded->passwordRequired());
    QCOMPARE(state->calls, 1);
    // Clear asks the keyring again. The keyring may still keep an entry, so clear fails after it
    // removes the file.
    const auto cleared = callStore([&](auto done) {
        store.clear(serverUrl, email, done);
    });
    QVERIFY(cleared);
    QCOMPARE(cleared->status, Status::Failed);
    QVERIFY2(cleared->problem.contains(u"keyring"_s), qPrintable(cleared->problem));
    QVERIFY(storedFiles(directory).isEmpty());
    QCOMPARE(state->calls, 2);
}

void CredentialStoreTest::systemKeyringFallsBack()
{
#ifndef Q_OS_LINUX
    QSKIP("Only Linux reaches the keyring through the D-Bus session bus that initTestCase disables.");
#endif
    JoplinServerCredentials store;
    QElapsedTimer timer;
    timer.start();
    const auto saved = callStore(
        [&](auto done) {
            store.save({serverUrl, email, token, password}, done);
        },
        JoplinServerCredentials::keyringTimeout + 2s);
    const auto elapsed = timer.elapsed();
    qInfo("The system keyring was unavailable after %lld ms.", static_cast<long long>(elapsed));
    QVERIFY(saved);
    QVERIFY(elapsed <= (JoplinServerCredentials::keyringTimeout + 500ms).count());
    QCOMPARE(saved->status, Status::Ok);
    QCOMPARE(saved->storage, Storage::File);
    QVERIFY(!store.keyringAvailable());

    const auto directory = systemStoreDirectory();
    QCOMPARE(fileMode(directory), 0700);
    const auto files = storedFiles(directory);
    QCOMPARE(files.size(), 1);
    const auto path = QDir(directory).filePath(files.first());
    QCOMPARE(fileMode(path), 0600);
    QVERIFY(!readFile(path).contains(password.toUtf8()));

    const auto loaded = callStore([&](auto done) {
        store.load(serverUrl, email, done);
    });
    QVERIFY(loaded);
    QCOMPARE(loaded->status, Status::Ok);
    QCOMPARE(loaded->credentials.sessionToken, token);
    QVERIFY(loaded->passwordRequired());
    // The store cannot show that the unavailable keyring keeps no entry from an earlier session.
    const auto cleared = callStore(
        [&](auto done) {
            store.clear(serverUrl, email, done);
        },
        JoplinServerCredentials::keyringTimeout + 2s);
    QVERIFY(cleared);
    QCOMPARE(cleared->status, Status::Failed);
    QVERIFY(storedFiles(directory).isEmpty());
}

// Sign-out must not report success while the keyring can still give the password and the session
// to the next sign-in. A locked keyring makes clear fail, after clear removes the file. Each clear
// asks the keyring again, also after a keyring failure, so a clear after the unlock removes the
// entry.
void CredentialStoreTest::clearReportsAKeyringThatMayKeepTheEntry()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto directory = QDir(root.path()).filePath(u"credentials"_s);
    const auto state = std::make_shared<KeyringState>();
    const auto key = normalizedUrl + u'|' + email;
    {
        // An earlier session put the sign-in in the keyring.
        JoplinServerCredentials earlier(directory, std::make_unique<FakeKeyring>(FakeKeyring::Mode::Working, state));
        const auto saved = callStore([&](auto done) {
            earlier.save({serverUrl, email, token, password}, done);
        });
        QVERIFY(saved);
        QCOMPARE(saved->storage, Storage::Keyring);
    }
    QCOMPARE(state->entries.keys(), QStringList{key});

    // The keyring is locked now, so the new session goes to the file.
    state->locked = true;
    JoplinServerCredentials store(directory, std::make_unique<FakeKeyring>(FakeKeyring::Mode::Working, state));
    const auto saved = callStore([&](auto done) {
        store.save({serverUrl, email, u"session-new"_s, password}, done);
    });
    QVERIFY(saved);
    QCOMPARE(saved->storage, Storage::File);
    QVERIFY(!store.keyringAvailable());
    QCOMPARE(storedFiles(directory).size(), 1);

    const auto refused = callStore([&](auto done) {
        store.clear(serverUrl, email, done);
    });
    QVERIFY(refused);
    QCOMPARE(refused->status, Status::Failed);
    QCOMPARE(refused->storage, Storage::None);
    QVERIFY2(refused->problem.contains(u"keyring"_s), qPrintable(refused->problem));
    for (const auto &secret : {password, token, u"session-new"_s})
        QVERIFY(!refused->problem.contains(secret));
    QVERIFY(storedFiles(directory).isEmpty());
    QCOMPARE(state->entries.keys(), QStringList{key});

    state->locked = false;
    const auto cleared = callStore([&](auto done) {
        store.clear(serverUrl, email, done);
    });
    QVERIFY(cleared);
    QCOMPARE(cleared->status, Status::Ok);
    QVERIFY(cleared->problem.isEmpty());
    QVERIFY(state->entries.isEmpty());
    // Load and save still use only the file in this session.
    QVERIFY(!store.keyringAvailable());
}

QTEST_GUILESS_MAIN(CredentialStoreTest)
#include "credentialstoretest.moc"
