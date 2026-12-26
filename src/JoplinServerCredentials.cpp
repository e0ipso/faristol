#include "JoplinServerCredentials.h"
#include "OwnerOnlyFile.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <optional>
#include <qt6keychain/keychain.h>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
using Credentials = JoplinServerCredentials::Credentials;
using Keyring = JoplinServerCredentials::Keyring;
using Outcome = Keyring::Outcome;
using Result = JoplinServerCredentials::Result;
using Status = JoplinServerCredentials::Status;
using Storage = JoplinServerCredentials::Storage;

// A session file holds three short strings. Anything larger is not one.
constexpr qsizetype maxFileSize = 64 * 1024;
constexpr auto serverUrlKey = "serverUrl"_L1;
constexpr auto emailKey = "email"_L1;
constexpr auto sessionTokenKey = "sessionToken"_L1;
constexpr auto passwordKey = "password"_L1;

struct Account {
    QString serverUrl;
    QString email;

    QString key() const
    {
        // A fully encoded URL has no "|", so the key splits at its first "|".
        return serverUrl + u'|' + email;
    }
};

bool isLoopbackHost(const QString &host)
{
    if (host == "localhost"_L1)
        return true;
    QHostAddress address;
    if (!address.setAddress(host))
        return false;
    if (address.protocol() == QAbstractSocket::IPv4Protocol)
        return address.toIPv4Address() >> 24 == 127;
    return address == QHostAddress(QHostAddress::LocalHostIPv6);
}

QUrl parsedUrl(const QString &url)
{
    return QUrl(url.trimmed());
}

Result finished(Status status, Storage storage = Storage::None, Credentials credentials = {})
{
    Result result;
    result.status = status;
    result.storage = storage;
    result.credentials = std::move(credentials);
    return result;
}

Result failed(const QString &problem)
{
    auto result = finished(Status::Failed);
    result.problem = problem;
    return result;
}

std::optional<Account> accountFor(const QString &serverUrl, const QString &email, QString &problem)
{
    const auto normalized = normalizedJoplinServerUrl(serverUrl);
    const auto address = email.trimmed();
    if (normalized.isEmpty())
        problem = joplinServerUrlProblem(serverUrl);
    else if (address.isEmpty())
        problem = JoplinServerCredentials::tr("Enter the email address of your Joplin Server account.");
    else
        return Account{normalized, address};
    return std::nullopt;
}

QString unusableProblem(const QString &path)
{
    return JoplinServerCredentials::tr(
               "Faristol cannot use the saved Joplin Server sign-in at %1. Give only your account access to it, or remove it and sign in "
               "again.")
        .arg(path);
}

QString saveProblem(const QString &directory)
{
    if (directory.isEmpty())
        return JoplinServerCredentials::tr("Faristol cannot find a folder for the Joplin Server sign-in.");
    return JoplinServerCredentials::tr(
               "Faristol cannot save the Joplin Server sign-in in %1. Give only your account access to this folder, and make sure that "
               "Faristol can write to it.")
        .arg(directory);
}

// The owner-only session file of an account. The name is a digest, so no URL or email reaches
// the file system as a path.
QString sessionFile(const QString &directory, const Account &account)
{
    const auto digest = QCryptographicHash::hash(account.key().toUtf8(), QCryptographicHash::Sha256).toHex();
    return QDir(directory).filePath(QString::fromLatin1(digest) + u".json"_s);
}

Result readSessionFile(const QString &directory, const Account &account)
{
    if (!QDir::isAbsolutePath(directory))
        return failed(saveProblem(directory));
    const QFileInfo folder(directory);
    if (!folder.exists() && !folder.isSymLink())
        return finished(Status::NotFound);
    if (!folder.isDir() || !OwnerOnlyFile::isPrivate(folder))
        return failed(unusableProblem(directory));
    const QFileInfo file(sessionFile(directory, account));
    if (!file.exists() && !file.isSymLink())
        return finished(Status::NotFound);

    QByteArray data;
    if (!OwnerOnlyFile::read(file, maxFileSize, data))
        return failed(unusableProblem(file.filePath()));
    const auto stored = QJsonDocument::fromJson(data).object();
    const auto token = stored.value(sessionTokenKey).toString();
    if (stored.value(serverUrlKey).toString() != account.serverUrl || stored.value(emailKey).toString() != account.email || token.isEmpty())
        return failed(unusableProblem(file.filePath()));
    return finished(Status::Ok, Storage::File, {account.serverUrl, account.email, token, {}});
}

// Writes the server URL, the email and the session token. Never the password.
Result writeSessionFile(const QString &directory, const Account &account, const QString &token)
{
    if (!QDir::isAbsolutePath(directory) || !OwnerOnlyFile::makePrivateDirectory(directory))
        return failed(saveProblem(directory));
    const auto path = sessionFile(directory, account);
    const QFileInfo file(path);
    // QSaveFile writes to the target of a link. Refuse a link instead of following it.
    if (file.isSymLink() || (file.exists() && !file.isFile()))
        return failed(unusableProblem(path));
    const QJsonObject stored{{serverUrlKey, account.serverUrl}, {emailKey, account.email}, {sessionTokenKey, token}};
    if (!OwnerOnlyFile::write(path, QJsonDocument(stored).toJson(QJsonDocument::Compact)))
        return failed(saveProblem(directory));
    return finished(Status::Ok, Storage::File);
}

bool removeSessionFile(const QString &directory, const Account &account)
{
    if (!QDir::isAbsolutePath(directory))
        return true;
    const auto path = sessionFile(directory, account);
    const QFileInfo file(path);
    return (!file.exists() && !file.isSymLink()) || QFile::remove(path);
}

std::optional<Credentials> keyringCredentials(const Account &account, const QByteArray &secret)
{
    const auto stored = QJsonDocument::fromJson(secret).object();
    const auto token = stored.value(sessionTokenKey).toString();
    if (token.isEmpty())
        return std::nullopt;
    return Credentials{account.serverUrl, account.email, token, stored.value(passwordKey).toString()};
}

QString defaultDirectory()
{
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return data.isEmpty() ? QString() : QDir(data).filePath(u"joplin-server"_s);
}

class SystemKeyring final : public Keyring
{
public:
    void read(const QString &key, Answer answer) override
    {
        start(new QKeychain::ReadPasswordJob(service()), key, [answer = std::move(answer)](QKeychain::Job *job) {
            const auto outcome = outcomeOf(job->error());
            answer(outcome, outcome == Outcome::Ok ? static_cast<QKeychain::ReadPasswordJob *>(job)->textData().toUtf8() : QByteArray());
        });
    }

    void write(const QString &key, const QByteArray &secret, Answer answer) override
    {
        auto *job = new QKeychain::WritePasswordJob(service());
        job->setTextData(QString::fromUtf8(secret));
        start(job, key, [answer = std::move(answer)](QKeychain::Job *done) {
            answer(outcomeOf(done->error()), {});
        });
    }

    void remove(const QString &key, Answer answer) override
    {
        start(new QKeychain::DeletePasswordJob(service()), key, [answer = std::move(answer)](QKeychain::Job *job) {
            // KWallet reports a missing entry as CouldNotDeleteEntry. That is no reason to stop
            // using a keyring that answered.
            const auto error = job->error();
            answer(error == QKeychain::CouldNotDeleteEntry ? Outcome::NotFound : outcomeOf(error), {});
        });
    }

private:
    static QString service()
    {
        return QString::fromLatin1(JoplinServerCredentials::keyringService);
    }

    static Outcome outcomeOf(QKeychain::Error error)
    {
        switch (error) {
        case QKeychain::NoError:
            return Outcome::Ok;
        case QKeychain::EntryNotFound:
            return Outcome::NotFound;
        default:
            return Outcome::Unavailable;
        }
    }

    // A job has no parent and deletes itself when it finishes. Nothing deletes a running job: with
    // QtKeychain 0.15, a libsecret callback that comes later still uses the job. When this keyring
    // is destroyed, m_context goes with it, so a late job reports to no one.
    void start(QKeychain::Job *job, const QString &key, std::function<void(QKeychain::Job *)> finished)
    {
        job->setAutoDelete(true);
        job->setInsecureFallback(false);
        job->setKey(key);
        QObject::connect(job, &QKeychain::Job::finished, &m_context, std::move(finished));
        job->start();
    }

    QObject m_context;
};
}

QString joplinServerUrlProblem(const QString &url)
{
    const auto parsed = parsedUrl(url);
    const auto scheme = parsed.scheme().toLower();
    if (!parsed.isValid() || (scheme != "https"_L1 && scheme != "http"_L1) || parsed.host().isEmpty())
        return JoplinServerCredentials::tr("Enter the full Joplin Server address, for example https://joplin.example.com.");
    if (!parsed.userName().isEmpty() || !parsed.password().isEmpty())
        return JoplinServerCredentials::tr("Remove the user name and password from the Joplin Server address. Enter them in the sign-in fields.");
    if (parsed.hasQuery() || parsed.hasFragment())
        return JoplinServerCredentials::tr("Remove the part that starts with ? or # from the Joplin Server address.");
    if (scheme == "http"_L1 && !isLoopbackHost(parsed.host().toLower()))
        return JoplinServerCredentials::tr(
            "Use an https:// address. Faristol permits http:// only for a Joplin Server on this computer: localhost, 127.0.0.1 or ::1.");
    return {};
}

QString normalizedJoplinServerUrl(const QString &url)
{
    if (!joplinServerUrlProblem(url).isEmpty())
        return {};
    auto normalized = parsedUrl(url).adjusted(QUrl::RemoveUserInfo | QUrl::NormalizePathSegments);
    const auto scheme = normalized.scheme().toLower();
    normalized.setScheme(scheme);
    normalized.setHost(normalized.host().toLower());
    if (normalized.port() == (scheme == "https"_L1 ? 443 : 80))
        normalized.setPort(-1);
    auto path = normalized.path(QUrl::FullyEncoded);
    while (path.endsWith(u'/'))
        path.chop(1);
    normalized.setPath(path, QUrl::TolerantMode);
    return normalized.toString(QUrl::FullyEncoded);
}

std::unique_ptr<JoplinServerCredentials::Keyring> JoplinServerCredentials::systemKeyring()
{
    return std::make_unique<SystemKeyring>();
}

JoplinServerCredentials::JoplinServerCredentials(QObject *parent)
    : JoplinServerCredentials(defaultDirectory(), systemKeyring(), parent)
{
}

JoplinServerCredentials::JoplinServerCredentials(QString directory, std::unique_ptr<Keyring> keyring, QObject *parent)
    : QObject(parent)
    , m_directory(std::move(directory))
    , m_keyring(std::move(keyring))
    , m_keyringAvailable(m_keyring != nullptr)
{
}

JoplinServerCredentials::~JoplinServerCredentials() = default;

void JoplinServerCredentials::load(const QString &serverUrl, const QString &email, Done done)
{
    QString problem;
    const auto account = accountFor(serverUrl, email, problem);
    if (!account) {
        deliver(done, failed(problem));
        return;
    }
    callKeyring(
        [key = account->key()](Keyring &keyring, Keyring::Answer answer) {
            keyring.read(key, std::move(answer));
        },
        [this, account = *account, done](Outcome outcome, const QByteArray &secret) {
            if (outcome == Outcome::Ok) {
                if (const auto credentials = keyringCredentials(account, secret)) {
                    deliver(done, finished(Status::Ok, Storage::Keyring, *credentials));
                    return;
                }
            }
            deliver(done, readSessionFile(m_directory, account));
        });
}

void JoplinServerCredentials::save(const Credentials &credentials, Done done)
{
    QString problem;
    const auto account = accountFor(credentials.serverUrl, credentials.email, problem);
    if (!account) {
        deliver(done, failed(problem));
        return;
    }
    if (credentials.sessionToken.isEmpty()) {
        deliver(done, failed(tr("Faristol has no Joplin Server session to save. Sign in again.")));
        return;
    }
    QJsonObject secret{{sessionTokenKey, credentials.sessionToken}};
    if (!credentials.password.isEmpty())
        secret.insert(passwordKey, credentials.password);
    callKeyring(
        [key = account->key(), secret = QJsonDocument(secret).toJson(QJsonDocument::Compact)](Keyring &keyring, Keyring::Answer answer) {
            keyring.write(key, secret, std::move(answer));
        },
        [this, account = *account, token = credentials.sessionToken, done](Outcome outcome, const QByteArray &) {
            if (outcome != Outcome::Ok) {
                deliver(done, writeSessionFile(m_directory, account, token));
                return;
            }
            // The keyring holds the session now. An older session file is only a stale copy, so a
            // failed removal does not fail the save.
            removeSessionFile(m_directory, account);
            deliver(done, finished(Status::Ok, Storage::Keyring));
        });
}

void JoplinServerCredentials::clear(const QString &serverUrl, const QString &email, Done done)
{
    QString problem;
    const auto account = accountFor(serverUrl, email, problem);
    if (!account) {
        deliver(done, failed(problem));
        return;
    }
    // A keyring that failed earlier may answer now, for example after the person unlocked it.
    askKeyring(
        [key = account->key()](Keyring &keyring, Keyring::Answer answer) {
            keyring.remove(key, std::move(answer));
        },
        [this, account = *account, done](Outcome outcome, const QByteArray &) {
            QStringList problems;
            // Only a keyring that answers shows that it keeps no entry of the account.
            if (m_keyring && outcome == Outcome::Unavailable)
                problems.append(
                    tr("Faristol cannot reach the system keyring to remove the saved Joplin Server password and session. Unlock "
                       "the keyring, then sign in and sign out again."));
            if (!removeSessionFile(m_directory, account))
                problems.append(tr("Faristol cannot remove the saved Joplin Server sign-in at %1. Remove the file, then try again.")
                                    .arg(sessionFile(m_directory, account)));
            deliver(done, problems.isEmpty() ? finished(Status::Ok) : failed(problems.join(u' ')));
        });
}

bool JoplinServerCredentials::keyringAvailable() const
{
    return m_keyringAvailable;
}

void JoplinServerCredentials::callKeyring(const KeyringCall &call, Keyring::Answer next)
{
    if (!m_keyringAvailable) {
        next(Outcome::Unavailable, {});
        return;
    }
    askKeyring(call, std::move(next));
}

void JoplinServerCredentials::askKeyring(const KeyringCall &call, Keyring::Answer next)
{
    if (!m_keyring) {
        next(Outcome::Unavailable, {});
        return;
    }
    // The first of the answer and the timeout settles the call. The other one changes nothing.
    auto settled = std::make_shared<bool>(false);
    auto finish = [self = QPointer(this), settled, next = std::move(next)](Outcome outcome, const QByteArray &secret) {
        if (!self || std::exchange(*settled, true))
            return;
        if (outcome == Outcome::Unavailable)
            self->m_keyringAvailable = false;
        next(outcome, secret);
    };
    // A precise timer, because a coarse one can fire up to 5% after keyringTimeout.
    QTimer::singleShot(keyringTimeout, Qt::PreciseTimer, this, [finish] {
        finish(Outcome::Unavailable, {});
    });
    call(*m_keyring, finish);
}

void JoplinServerCredentials::deliver(const Done &done, Result result)
{
    QMetaObject::invokeMethod(
        this,
        [done, result = std::move(result)] {
            done(result);
        },
        Qt::QueuedConnection);
}
