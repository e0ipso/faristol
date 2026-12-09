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

    struct Status {
        // Why Faristol must not open the folder, or an empty string.
        QString problem;
        // End-to-end encryption is on: Faristol may read plaintext items but must not write.
        bool encrypted = false;
    };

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
