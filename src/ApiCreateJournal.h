#pragma once

#include "LibrarySource.h"
#include <QHash>
#include <QLockFile>
#include <QString>
#include <QVariantMap>
#include <memory>
#include <optional>

class QSqlDatabase;

// Lives in Faristol's profile, outside the selected backend. Only confirmed or terminal
// outcomes expire. An ambiguous write keeps its planned ID until it can be resolved.
class ApiCreateJournal
{
public:
    struct Record {
        QByteArray fingerprint;
        QString itemId;
        // The operation interprets its proof using the request fingerprint.
        bool writeStarted = false;
        QByteArray writeProof;
        QVariantMap outcome;
    };

    struct Admission {
        QByteArray key;
        std::unique_ptr<QLockFile> lock;
        Record record;
        LibrarySource::WriteStatus status;
        QString reason;
    };
    Admission admit(const QString &clientId,
                    const QByteArray &identity,
                    const QByteArray &key,
                    const QByteArray &fingerprint,
                    QString itemId = {},
                    bool reserveNew = true);

    explicit ApiCreateJournal(const QString &profileDirectory);
    ~ApiCreateJournal();

    // Whether a mutation holds the client's key in the library, finished or not. nullopt means the read failed.
    std::optional<bool> holds(const QString &clientId, const QByteArray &identity, const QByteArray &key);

    bool open();
    std::unique_ptr<QLockFile> lock(const QByteArray &key) const;
    // A missing record has an empty item ID. nullopt means the read failed.
    std::optional<Record> find(const QByteArray &key) const;
    bool reserve(const QByteArray &key, const Record &record) const;
    bool saveProgress(const QByteArray &key, const Record &record) const;
    bool complete(const QByteArray &key, const QVariantMap &outcome) const;

    using TrashIntents = QHash<QByteArray, QVariantMap>;
    std::optional<TrashIntents> trashIntents(const QByteArray &library) const;
    // Keys are prefixed with the item kind to keep note and notebook IDs distinct.
    std::optional<QVariantMap> trashBatch(const QByteArray &library, const QString &item, qint64 deletedTime) const;
    bool beginTrash(const QByteArray &library, const QByteArray &key, Record record, const QVariantMap &plan) const;
    using TrashProgress = QHash<QString, QByteArray>;
    std::optional<TrashProgress> trashProgress(const QByteArray &key) const;
    bool recordTrashStep(const QByteArray &key, const QString &item, const QByteArray &revision) const;
    bool finishTrash(const QByteArray &library, const QByteArray &key, const QVariantMap &plan, const QVariantMap &outcome) const;

private:
    // Each client's keys are separate in each library.
    static QByteArray scopedKey(const QString &clientId, const QByteArray &identity, const QByteArray &key);

    QString path;
    QString connection;
    QSqlDatabase database() const;
};
