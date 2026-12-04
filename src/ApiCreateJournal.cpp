#include "ApiCreateJournal.h"
#include "LibrarySource.h"
#include <QCborValue>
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
        && query.exec(u"CREATE INDEX IF NOT EXISTS creates_expiry ON creates(expires) WHERE expires IS NOT NULL"_s);
    if (!ready)
        db.close();
    return ready;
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
    query.addBindValue(record.resourceStarted);
    query.addBindValue(record.linkedBodyHash);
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
