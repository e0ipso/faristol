#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <chrono>
#include <functional>
#include <memory>

// Returns why Faristol must not use url as a Joplin Server address, or an empty string. Faristol
// accepts https:// with a host, and http:// only to localhost, 127.0.0.0/8 or ::1. It refuses an
// address with a user name, a password, a query or a fragment.
QString joplinServerUrlProblem(const QString &url);
// Returns the canonical form of an accepted address: lower-case scheme and host, no default port
// and no trailing slash. Returns an empty string when joplinServerUrlProblem refuses url.
QString normalizedJoplinServerUrl(const QString &url);

// Stores the Joplin Server sign-in of each account. The normalized server URL and the email
// identify an account. The OS keyring keeps the session token and the password. When no keyring
// answers, an owner-only file in the store folder keeps the server URL, the email and the session
// token. That file never holds the password.
//
// Use the store on its owner thread. Every call returns at once. Its result comes later, through
// the callback, never during the call, and never after the store is destroyed. Nothing in this
// class logs a token or a password, and no problem text contains one.
class JoplinServerCredentials : public QObject
{
    Q_OBJECT

public:
    struct Credentials {
        QString serverUrl;
        QString email;
        // The id from POST api/sessions, sent as X-API-AUTH.
        QString sessionToken;
        // Empty when the store has no password for the account.
        QString password;
    };
    enum class Status {
        Ok,
        NotFound,
        Failed
    };
    enum class Storage {
        None,
        Keyring,
        File
    };
    struct Result {
        Status status = Status::Failed;
        // Where load found the credentials, or where save put them. File storage holds no password.
        Storage storage = Storage::None;
        // Set by load only. serverUrl is the normalized URL.
        Credentials credentials;
        // Why the call failed, for the user. Empty unless status is Failed.
        QString problem;

        // True when load found a session token but no password. When that session expires, ask
        // the user for the password again.
        bool passwordRequired() const
        {
            return status == Status::Ok && credentials.password.isEmpty();
        }
    };
    using Done = std::function<void(const Result &)>;

    // The OS keyring: one secret for each key. Each call gives its answer once, on the owner
    // thread. A call may also never answer, and the store then stops waiting after keyringTimeout.
    class Keyring
    {
    public:
        enum class Outcome {
            Ok,
            NotFound,
            // Missing service, locked collection, refused access or any other error.
            Unavailable
        };
        using Answer = std::function<void(Outcome, const QByteArray &secret)>;

        virtual ~Keyring() = default;
        virtual void read(const QString &key, Answer answer) = 0;
        virtual void write(const QString &key, const QByteArray &secret, Answer answer) = 0;
        virtual void remove(const QString &key, Answer answer) = 0;
    };

    // The longest time that the store waits for one keyring call.
    static constexpr std::chrono::milliseconds keyringTimeout{3000};
    // The keyring service name. Each entry key is "<normalized server URL>|<email>".
    static constexpr auto keyringService = "faristol-joplin-server";

    // The OS keyring through QtKeychain: Secret Service or KWallet on Linux, Keychain on macOS.
    static std::unique_ptr<Keyring> systemKeyring();

    // Uses systemKeyring() and the joplin-server folder in QStandardPaths::AppDataLocation.
    explicit JoplinServerCredentials(QObject *parent = nullptr);
    // directory is the folder for the owner-only files. With no keyring, the store uses only the
    // files.
    JoplinServerCredentials(QString directory, std::unique_ptr<Keyring> keyring, QObject *parent = nullptr);
    ~JoplinServerCredentials() override;

    // Finds the credentials of an account: first in the keyring, then in the owner-only file.
    void load(const QString &serverUrl, const QString &email, Done done);
    // Stores the session token, and the password when it is not empty. The new entry replaces the
    // earlier one, so give the loaded password again when only the session token changes. When the
    // keyring accepts them, the store removes the owner-only file of the account. When the keyring
    // is unavailable, the store writes the owner-only file without the password and reports
    // Storage::File.
    void save(const Credentials &credentials, Done done);
    // Removes the credentials of an account from the keyring and the owner-only file. Each clear
    // asks the keyring, also after a keyring failure in this session. When the keyring does not
    // answer, it can still keep the password and the session, so clear removes the file and then
    // fails with a problem that tells the person to unlock the keyring and sign out again.
    void clear(const QString &serverUrl, const QString &email, Done done);

    // False after a keyring call failed or timed out. From then on, load and save use only the
    // files until the store is destroyed.
    bool keyringAvailable() const;

private:
    using KeyringCall = std::function<void(Keyring &, Keyring::Answer)>;

    // Asks the keyring, unless an earlier keyring call failed (see keyringAvailable).
    void callKeyring(const KeyringCall &call, Keyring::Answer next);
    // Asks the keyring, also after an earlier failure. Without a keyring, answers Unavailable.
    void askKeyring(const KeyringCall &call, Keyring::Answer next);
    void deliver(const Done &done, Result result);

    const QString m_directory;
    const std::unique_ptr<Keyring> m_keyring;
    bool m_keyringAvailable;
};
