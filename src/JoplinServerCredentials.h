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

// Stores the Joplin Server sign-in of each account (normalized server URL and email). The OS
// keyring keeps the session token and the password. When no keyring answers, an owner-only file
// keeps the session token, never the password.
//
// Use the store on its owner thread. Every result comes through the callback after the call
// returns, and never after the store is destroyed. Nothing in this class logs a token or a
// password, and no problem text contains one.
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
        // Where load found the credentials, or where save put them.
        Storage storage = Storage::None;
        // Set by load only.
        Credentials credentials;
        // For the user. Empty unless status is Failed.
        QString problem;

        // A session without a password: when it expires, ask the user for the password again.
        bool passwordRequired() const
        {
            return status == Status::Ok && credentials.password.isEmpty();
        }
    };
    using Done = std::function<void(const Result &)>;

    // One secret for each key. Each call answers once, on the owner thread, or never; the store
    // stops waiting after keyringTimeout.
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

    static constexpr std::chrono::milliseconds keyringTimeout{3000};
    // The keyring service name. Each entry key is "<normalized server URL>|<email>".
    static constexpr auto keyringService = "faristol-joplin-server";

    // The OS keyring through QtKeychain: Secret Service or KWallet on Linux, Keychain on macOS.
    static std::unique_ptr<Keyring> systemKeyring();

    // Uses systemKeyring() and the joplin-server folder in QStandardPaths::AppDataLocation.
    explicit JoplinServerCredentials(QObject *parent = nullptr);
    // `directory` holds the owner-only files. With no keyring, the store uses only the files.
    JoplinServerCredentials(QString directory, std::unique_ptr<Keyring> keyring, QObject *parent = nullptr);
    ~JoplinServerCredentials() override;

    // The keyring first, then the owner-only file.
    void load(const QString &serverUrl, const QString &email, Done done);
    // The new entry replaces the earlier one, so give the loaded password again when only the
    // session token changes. When the keyring accepts it, the owner-only file goes. Otherwise the
    // file gets the session token without the password, and the result is Storage::File.
    void save(const Credentials &credentials, Done done);
    // Asks the keyring even after an earlier failure. When it does not answer, it may still keep
    // the secrets, so clear removes the file and fails with a problem that tells the person to
    // unlock the keyring and sign out again.
    void clear(const QString &serverUrl, const QString &email, Done done);

    // False after a keyring call failed or timed out; load and save then use only the files.
    bool keyringAvailable() const;

private:
    using KeyringCall = std::function<void(Keyring &, Keyring::Answer)>;

    // Answers Unavailable after an earlier keyring failure.
    void callKeyring(const KeyringCall &call, Keyring::Answer next);
    // Asks even after an earlier failure.
    void askKeyring(const KeyringCall &call, Keyring::Answer next);
    void deliver(const Done &done, Result result);

    const QString m_directory;
    const std::unique_ptr<Keyring> m_keyring;
    bool m_keyringAvailable;
};
