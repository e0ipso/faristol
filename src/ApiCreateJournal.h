#pragma once

#include <QLockFile>
#include <QString>
#include <QVariantMap>
#include <memory>
#include <optional>

class QSqlDatabase;

// Lives in Folio's profile, outside the selected backend. Only confirmed or terminal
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

    explicit ApiCreateJournal(const QString &profileDirectory);
    ~ApiCreateJournal();

    bool open();
    std::unique_ptr<QLockFile> lock(const QByteArray &key) const;
    // A missing record has an empty item ID. nullopt means the read failed.
    std::optional<Record> find(const QByteArray &key) const;
    bool reserve(const QByteArray &key, const Record &record) const;
    bool saveProgress(const QByteArray &key, const Record &record) const;
    bool complete(const QByteArray &key, const QVariantMap &outcome) const;

private:
    QString path;
    QString connection;
    QSqlDatabase database() const;
};
