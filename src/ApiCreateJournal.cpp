#include "ApiCreateJournal.h"
#include "LibrarySource.h"
#include <QCborValue>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

using namespace Qt::StringLiterals;

ApiCreateJournal::ApiCreateJournal(const QString &profileDirectory)
{
    const auto root = profileDirectory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) : profileDirectory;
    if (!root.isEmpty())
        path = QDir(root).filePath(u"api-server"_s);
}

ApiCreateJournal::~ApiCreateJournal()
{
    if (!connection.isEmpty())
        QSqlDatabase::removeDatabase(connection);
}

QSqlDatabase ApiCreateJournal::database() const
{
    return QSqlDatabase::database(connection, false);
}

bool ApiCreateJournal::open()
{
    if (path.isEmpty())
        return false;
    constexpr auto privateFile = QFile::ReadOwner | QFile::WriteOwner;
    if (connection.isEmpty()) {
        if (!QDir().mkpath(path, privateFile | QFile::ExeOwner))
            return false;
        connection = u"api-creates-"_s + QUuid::createUuid().toString(QUuid::WithoutBraces);
        auto db = QSqlDatabase::addDatabase(u"QSQLITE"_s, connection);
        db.setDatabaseName(QDir(path).filePath(u"creates-v1.sqlite"_s));
        db.setConnectOptions(u"QSQLITE_BUSY_TIMEOUT=500"_s);
    }
    auto db = database();
    if (db.isOpen())
        return true;
    if (!db.open())
        return false;
    if (!QFile::setPermissions(db.databaseName(), privateFile)) {
        db.close();
        return false;
    }
    QSqlQuery query(db);
    const bool ready = query.exec(u"PRAGMA synchronous=FULL"_s)
        && query.exec(
            u"CREATE TABLE IF NOT EXISTS creates (key BLOB PRIMARY KEY, fingerprint BLOB NOT NULL, item TEXT NOT NULL, "
            u"resource_started INTEGER NOT NULL DEFAULT 0, linked_body_hash BLOB, outcome BLOB, expires INTEGER)"_s)
        && query.exec(u"CREATE INDEX IF NOT EXISTS creates_expiry ON creates(expires) WHERE expires IS NOT NULL"_s)
        && query.exec(u"CREATE TABLE IF NOT EXISTS trash_intents (library BLOB NOT NULL, key BLOB PRIMARY KEY, plan BLOB NOT NULL)"_s)
        && query.exec(u"CREATE INDEX IF NOT EXISTS trash_library ON trash_intents(library)"_s)
        && query.exec(
            u"CREATE TABLE IF NOT EXISTS trash_progress (key BLOB NOT NULL, item TEXT NOT NULL, revision BLOB NOT NULL, "
            u"PRIMARY KEY(key, item))"_s)
        && query.exec(
            u"CREATE TABLE IF NOT EXISTS trash_members (library BLOB NOT NULL, item TEXT NOT NULL, stamp INTEGER NOT NULL, batch TEXT NOT NULL, parent TEXT "
            u"NOT NULL, "
            u"PRIMARY KEY(library, item))"_s)
        && query.exec(u"CREATE INDEX IF NOT EXISTS trash_batch ON trash_members(library, batch)"_s);
    if (!ready)
        db.close();
    return ready;
}

QByteArray ApiCreateJournal::scopedKey(const QString &clientId, const QByteArray &identity, const QByteArray &key)
{
    return QCryptographicHash::hash(QCborValue::fromVariant(QVariantList{clientId, identity, key}).toCbor(), QCryptographicHash::Sha256).toHex();
}

std::optional<bool> ApiCreateJournal::holds(const QString &clientId, const QByteArray &identity, const QByteArray &key)
{
    if (!open())
        return std::nullopt;
    const auto record = find(scopedKey(clientId, identity, key));
    return record ? std::optional(!record->itemId.isEmpty()) : std::nullopt;
}

ApiCreateJournal::Admission
ApiCreateJournal::admit(const QString &clientId, const QByteArray &identity, const QByteArray &key, const QByteArray &hash, QString itemId, bool reserveNew)
{
    using Status = LibrarySource::WriteStatus;
    const auto unavailable = [](const QString &reason) -> Admission {
        return {{}, {}, {}, Status::BackendUnavailable, reason};
    };
    if (!open())
        return unavailable(QCoreApplication::translate("LibraryOperations", "Faristol could not open the request journal."));
    const auto scoped = scopedKey(clientId, identity, key);
    auto entryLock = lock(scoped);
    const bool acquired = entryLock->tryLock(0);
    auto previous = find(scoped);
    if (!previous)
        return unavailable(QCoreApplication::translate("LibraryOperations", "Faristol could not read the request journal."));
    if (!previous->itemId.isEmpty() && previous->fingerprint != hash)
        return {{},
                {},
                {},
                Status::IdempotencyKeyReused,
                QCoreApplication::translate("LibraryOperations", "This request key belongs to a different mutation.")};
    if (!acquired) {
        if (entryLock->error() == QLockFile::LockFailedError)
            return {{}, {}, {}, Status::OperationInProgress, QCoreApplication::translate("LibraryOperations", "This mutation is still running.")};
        return unavailable(QCoreApplication::translate("LibraryOperations", "Faristol could not lock the request journal."));
    }
    if (previous->itemId.isEmpty()) {
        previous->itemId = itemId.isEmpty() ? QUuid::createUuid().toString(QUuid::Id128) : std::move(itemId);
        previous->fingerprint = hash;
        if (reserveNew && !reserve(scoped, *previous))
            return unavailable(QCoreApplication::translate("LibraryOperations", "Faristol could not record the planned item."));
    }
    return {scoped, std::move(entryLock), std::move(*previous), Status::Confirmed, {}};
}

std::unique_ptr<QLockFile> ApiCreateJournal::lock(const QByteArray &key) const
{
    auto lock = std::make_unique<QLockFile>(QDir(path).filePath(u"create-"_s + QString::fromLatin1(key) + u".lock"_s));
    lock->setStaleLockTime(0);
    return lock;
}

std::optional<ApiCreateJournal::Record> ApiCreateJournal::find(const QByteArray &key) const
{
    QSqlQuery query(database());
    if (!query.prepare(u"DELETE FROM creates WHERE expires <= ?"_s))
        return std::nullopt;
    query.addBindValue(QDateTime::currentMSecsSinceEpoch());
    if (!query.exec() || !query.prepare(u"SELECT fingerprint, item, resource_started, linked_body_hash, outcome FROM creates WHERE key = ?"_s))
        return std::nullopt;
    query.addBindValue(key);
    if (!query.exec())
        return std::nullopt;
    if (!query.next())
        return Record{};
    Record record{query.value(0).toByteArray(), query.value(1).toString(), query.value(2).toBool(), query.value(3).toByteArray(), {}};
    if (!LibrarySource::validResourceId(record.itemId) || record.fingerprint.size() != 32)
        return std::nullopt;
    if (!query.isNull(4)) {
        record.outcome = QCborValue::fromCbor(query.value(4).toByteArray()).toVariant().toMap();
        if (!record.outcome.contains(u"status"_s))
            return std::nullopt;
    }
    return record;
}

bool ApiCreateJournal::reserve(const QByteArray &key, const Record &record) const
{
    QSqlQuery query(database());
    if (!query.prepare(u"INSERT INTO creates (key, fingerprint, item) VALUES (?, ?, ?)"_s))
        return false;
    query.addBindValue(key);
    query.addBindValue(record.fingerprint);
    query.addBindValue(record.itemId);
    return query.exec();
}

bool ApiCreateJournal::saveProgress(const QByteArray &key, const Record &record) const
{
    QSqlQuery query(database());
    if (!query.prepare(u"UPDATE creates SET resource_started = ?, linked_body_hash = ? WHERE key = ? AND outcome IS NULL"_s))
        return false;
    query.addBindValue(record.writeStarted);
    query.addBindValue(record.writeProof);
    query.addBindValue(key);
    return query.exec() && query.numRowsAffected() == 1;
}

bool ApiCreateJournal::complete(const QByteArray &key, const QVariantMap &outcome) const
{
    QSqlQuery query(database());
    if (!query.prepare(u"UPDATE creates SET outcome = ?, expires = ? WHERE key = ? AND outcome IS NULL"_s))
        return false;
    query.addBindValue(QCborValue::fromVariant(outcome).toCbor());
    query.addBindValue(QDateTime::currentDateTimeUtc().addDays(1).toMSecsSinceEpoch());
    query.addBindValue(key);
    return query.exec() && query.numRowsAffected() == 1;
}

std::optional<ApiCreateJournal::TrashIntents> ApiCreateJournal::trashIntents(const QByteArray &library) const
{
    QSqlQuery query(database());
    if (!query.prepare(u"SELECT key, plan FROM trash_intents WHERE library = ?"_s))
        return std::nullopt;
    query.addBindValue(library);
    if (!query.exec())
        return std::nullopt;
    TrashIntents plans;
    while (query.next()) {
        const auto plan = QCborValue::fromCbor(query.value(1).toByteArray()).toVariant().toMap();
        if (!plan.contains(u"steps"_s) || !plan.contains(u"sourcePath"_s) || !plan.contains(u"destinationPath"_s))
            return std::nullopt;
        plans.insert(query.value(0).toByteArray(), plan);
    }
    return plans;
}

std::optional<QVariantMap> ApiCreateJournal::trashBatch(const QByteArray &library, const QString &item, qint64 deletedTime) const
{
    QSqlQuery query(database());
    if (!query.prepare(u"SELECT item, stamp, parent FROM trash_members WHERE library = ? AND batch = "
                       u"(SELECT batch FROM trash_members WHERE library = ? AND item = ? AND stamp = ?)"_s))
        return std::nullopt;
    query.addBindValue(library);
    query.addBindValue(library);
    query.addBindValue(item);
    query.addBindValue(deletedTime);
    if (!query.exec())
        return std::nullopt;
    QVariantMap members;
    while (query.next())
        members.insert(query.value(0).toString(), QVariantMap{{u"stamp"_s, query.value(1)}, {u"parent"_s, query.value(2)}});
    return members;
}

bool ApiCreateJournal::beginTrash(const QByteArray &library, const QByteArray &key, Record record, const QVariantMap &plan) const
{
    auto db = database();
    if (!db.transaction())
        return false;
    record.writeStarted = true;
    record.writeProof = QCborValue::fromVariant(plan).toCbor();
    QSqlQuery query(db);
    if (reserve(key, record) && saveProgress(key, record) && query.prepare(u"INSERT INTO trash_intents (library, key, plan) VALUES (?, ?, ?)"_s)) {
        query.addBindValue(library);
        query.addBindValue(key);
        query.addBindValue(record.writeProof);
        if (query.exec() && db.commit())
            return true;
    }
    db.rollback();
    return false;
}

std::optional<ApiCreateJournal::TrashProgress> ApiCreateJournal::trashProgress(const QByteArray &key) const
{
    QSqlQuery query(database());
    if (!query.prepare(u"SELECT item, revision FROM trash_progress WHERE key = ?"_s))
        return std::nullopt;
    query.addBindValue(key);
    if (!query.exec())
        return std::nullopt;
    TrashProgress progress;
    while (query.next())
        progress.insert(query.value(0).toString(), query.value(1).toByteArray());
    return progress;
}

bool ApiCreateJournal::recordTrashStep(const QByteArray &key, const QString &item, const QByteArray &revision) const
{
    QSqlQuery query(database());
    if (!query.prepare(u"INSERT INTO trash_progress (key, item, revision) VALUES (?, ?, ?)"_s))
        return false;
    query.addBindValue(key);
    query.addBindValue(item);
    query.addBindValue(revision);
    return query.exec();
}

bool ApiCreateJournal::finishTrash(const QByteArray &library, const QByteArray &key, const QVariantMap &plan, const QVariantMap &outcome) const
{
    auto db = database();
    if (!db.transaction())
        return false;
    const auto commit = [&] {
        QSqlQuery query(db);
        const auto batch = plan.value(u"batch"_s).toString();
        for (const auto &value : plan.value(u"steps"_s).toList()) {
            const auto step = value.toMap();
            const QString item = (step.value(u"notebook"_s).toBool() ? u"f"_s : u"n"_s) + step.value(u"id"_s).toString();
            const auto deletedTime = step.value(u"deletedTime"_s).toLongLong();
            const auto statement = deletedTime ? u"INSERT OR REPLACE INTO trash_members (library, item, stamp, batch, parent) VALUES (?, ?, ?, ?, ?)"_s
                                               : u"DELETE FROM trash_members WHERE library = ? AND item = ?"_s;
            if (!query.prepare(statement))
                return false;
            query.addBindValue(library);
            query.addBindValue(item);
            if (deletedTime) {
                query.addBindValue(deletedTime);
                query.addBindValue(batch);
                query.addBindValue(step.value(u"parent"_s).toString());
            }
            if (!query.exec())
                return false;
        }
        if (!query.prepare(u"DELETE FROM trash_progress WHERE key = ?"_s))
            return false;
        query.addBindValue(key);
        if (!query.exec() || !query.prepare(u"DELETE FROM trash_intents WHERE key = ?"_s))
            return false;
        query.addBindValue(key);
        return query.exec() && query.numRowsAffected() == 1 && complete(key, outcome) && db.commit();
    };
    if (commit())
        return true;
    db.rollback();
    return false;
}
