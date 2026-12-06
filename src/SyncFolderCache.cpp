#include "SyncFolderCache.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QSaveFile>

using namespace Qt::StringLiterals;

namespace
{
// The first bytes of a cache file. A change to the entries or to what the scan reads changes
// `format`, so an older cache reads as nothing.
constexpr quint32 magic = 0x464f4d43; // "FOMC"
constexpr quint32 format = 1;
constexpr auto streamVersion = QDataStream::Qt_6_5;
// A larger cache file is not one that Faristol wrote for a sync folder.
constexpr qint64 maxCacheSize = qint64(1) << 31;

QString folderKey(const QString &folder)
{
    const auto canonical = QFileInfo(folder).canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(folder) : canonical;
}

QByteArray digest(const QByteArray &payload)
{
    return QCryptographicHash::hash(payload, QCryptographicHash::Sha256);
}
}

QString SyncFolderCache::fileFor(const QString &directory, const QString &folder)
{
    if (directory.isEmpty())
        return {};
    const auto name = QCryptographicHash::hash(folderKey(folder).toUtf8(), QCryptographicHash::Sha1).toHex();
    return QDir(directory).filePath(u"folder-"_s + QString::fromLatin1(name) + u".cache"_s);
}

std::optional<SyncFolderCache::Entries> SyncFolderCache::read(const QString &file, const QString &folder)
{
    QFile input(file);
    if (file.isEmpty() || !input.open(QIODevice::ReadOnly) || input.size() > maxCacheSize)
        return std::nullopt;
    QDataStream header(&input);
    header.setVersion(streamVersion);
    quint32 fileMagic = 0, fileFormat = 0;
    QByteArray payload, check;
    header >> fileMagic >> fileFormat;
    if (header.status() != QDataStream::Ok || fileMagic != magic || fileFormat != format)
        return std::nullopt;
    header >> payload >> check;
    // The digest covers every entry, so a damaged file never shows wrong rows.
    if (header.status() != QDataStream::Ok || !input.atEnd() || check != digest(payload))
        return std::nullopt;

    QDataStream stream(payload);
    stream.setVersion(streamVersion);
    QString storedFolder;
    quint32 count = 0;
    stream >> storedFolder >> count;
    if (stream.status() != QDataStream::Ok || storedFolder != folderKey(folder))
        return std::nullopt;
    Entries entries;
    entries.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        QString id;
        Entry entry;
        qint32 type = 0;
        stream >> id >> entry.size >> entry.modified >> type >> entry.fields;
        if (stream.status() != QDataStream::Ok)
            return std::nullopt;
        entry.type = type;
        entries.insert(id, std::move(entry));
    }
    if (!stream.atEnd())
        return std::nullopt;
    return entries;
}

bool SyncFolderCache::write(const QString &file, const QString &folder, const Entries &entries)
{
    if (file.isEmpty())
        return false;
    const auto directory = QFileInfo(file).absolutePath();
    if (!QDir(directory).exists()) {
        if (!QDir().mkpath(directory))
            return false;
        QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
    QByteArray payload;
    {
        QDataStream stream(&payload, QIODevice::WriteOnly);
        stream.setVersion(streamVersion);
        stream << folderKey(folder) << quint32(entries.size());
        for (auto entry = entries.cbegin(); entry != entries.cend(); ++entry)
            stream << entry.key() << entry->size << entry->modified << qint32(entry->type) << entry->fields;
        if (stream.status() != QDataStream::Ok)
            return false;
    }
    QSaveFile output(file);
    if (!output.open(QIODevice::WriteOnly))
        return false;
    output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QDataStream stream(&output);
    stream.setVersion(streamVersion);
    stream << magic << format << payload << digest(payload);
    return stream.status() == QDataStream::Ok && output.commit();
}
