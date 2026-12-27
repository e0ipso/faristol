#pragma once
#include <QCoreApplication>
#include <QString>

// Checks a Joplin File system sync target before Faristol reads or writes it.
// docs/research/joplin-filesystem-sync.md is the format contract.
class SyncTarget
{
    Q_DECLARE_TR_FUNCTIONS(SyncTarget)
public:
    // The only sync version Faristol reads and writes.
    static constexpr int supportedVersion = 3;
    // The Joplin version that Faristol's sync-folder support is validated against. A target whose
    // appMinVersion is newer needs a Joplin that Faristol does not know yet.
    static constexpr auto validatedJoplinVersion = "3.7.24";

    // info.json holds a few keys and the encrypted master keys. Anything larger is not sync data.
    static constexpr qint64 maxSyncInfoSize = 4 * 1024 * 1024;

    struct Status {
        // Why Faristol must not open the folder, or an empty string.
        QString problem;
        // End-to-end encryption is on: Faristol may read plaintext items but must not write.
        bool encrypted = false;
    };

    // What info.json says about a target. Every sync target stores the same file.
    enum class InfoProblem {
        None,
        // Not valid Joplin sync data.
        Invalid,
        // An older sync version, which a current Joplin upgrades.
        Older,
        // A newer sync version than supportedVersion.
        Newer,
        // appMinVersion is newer than validatedJoplinVersion.
        NewerJoplin,
    };
    struct Info {
        InfoProblem problem = InfoProblem::Invalid;
        // End-to-end encryption is on. Set only when problem is None.
        bool encrypted = false;
    };
    // Checks the content of an info.json file: its sync version, appMinVersion and e2ee flag.
    static Info checkInfo(const QByteArray &data);
    // Why Faristol does not use a target with this problem, or an empty string for None. `target`
    // starts the sentence, such as "The sync folder /x"; `invalid` is the text for Invalid.
    static QString infoProblemReason(InfoProblem problem, const QString &target, const QString &invalid);

    // Reads info.json, or .sync/version.txt for an older target. Messages name the folder but
    // never quote file contents.
    static Status inspect(const QString &path);
    // Makes a completely empty, writable folder a Joplin version 3 target with encryption off. It
    // never overwrites a file. Returns why the folder was refused or fails inspect, or an empty
    // string.
    static QString initialize(const QString &path);
    // Returns why Faristol must not write to the target, or an empty string.
    static QString writeProblem(const QString &path);
};
