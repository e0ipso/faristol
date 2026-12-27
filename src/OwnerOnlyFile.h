#pragma once

#include <QFileDevice>
#include <functional>
#include <optional>

class QByteArray;
class QFileInfo;
class QIODevice;
class QString;

// Files and folders that only the effective user can read or change: the API client registry, the
// HTTPS identity, the Joplin Server session fallback, and the library caches (SyncFolderCache and
// JoplinServerCache).
namespace OwnerOnlyFile
{
constexpr QFileDevice::Permissions filePermissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
constexpr QFileDevice::Permissions directoryPermissions = filePermissions | QFileDevice::ExeOwner;

// True when info is not a symbolic link, the effective user owns it, and it has no group or other
// permission bits.
bool isPrivate(const QFileInfo &info);
// Makes directory and its missing parents with owner-only permissions. Returns true only when
// directory then exists and isPrivate accepts it. An existing folder keeps its permissions.
bool makePrivateDirectory(const QString &directory);
// Reads at most maxSize bytes from a private regular file. Returns false when the file is not a
// regular file, isPrivate refuses it, it is larger than maxSize, or a read fails.
bool read(const QFileInfo &file, qsizetype maxSize, QByteArray &data);
// Replaces path atomically with data, through QSaveFile, and gives the file owner-only
// permissions before it writes data.
bool write(const QString &path, const QByteArray &data);
// Like write, but `content` writes the new file to the device it gets, so a large file streams.
// Returns false when `content` returns false or a step fails; the previous file then stays.
bool write(const QString &path, const std::function<bool(QIODevice &)> &content);
// A cache file: `magic`, `format`, `payload` and the SHA-256 of `payload`, written with write.
bool writeChecked(const QString &path, quint32 magic, quint32 format, const QByteArray &payload);
// The payload of a file that writeChecked wrote with the same magic and format, or nothing when
// the file is damaged, so a damaged cache never shows wrong rows.
std::optional<QByteArray> readChecked(QIODevice &input, quint32 magic, quint32 format);
}
