#pragma once

#include <QFileDevice>

class QByteArray;
class QFileInfo;
class QString;

// Files and folders that only the effective user can read or change: the API client registry, the
// HTTPS identity and the Joplin Server session fallback.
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
}
