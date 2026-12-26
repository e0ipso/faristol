#include "OwnerOnlyFile.h"
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <unistd.h>

namespace
{
constexpr auto sharedPermissions =
    QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
}

bool OwnerOnlyFile::isPrivate(const QFileInfo &info)
{
    return !info.isSymLink() && info.ownerId() == geteuid() && !(info.permissions() & sharedPermissions);
}

bool OwnerOnlyFile::makePrivateDirectory(const QString &directory)
{
    return QDir().mkpath(directory, directoryPermissions) && isPrivate(QFileInfo(directory));
}

bool OwnerOnlyFile::read(const QFileInfo &file, qsizetype maxSize, QByteArray &data)
{
    QFile in(file.filePath());
    if (!file.isFile() || !isPrivate(file) || !in.open(QIODevice::ReadOnly))
        return false;
    data = in.read(maxSize + 1);
    return data.size() <= maxSize && in.error() == QFile::NoError;
}

bool OwnerOnlyFile::write(const QString &path, const QByteArray &data)
{
    return write(path, [&data](QIODevice &out) {
        return out.write(data) == data.size();
    });
}

bool OwnerOnlyFile::write(const QString &path, const std::function<bool(QIODevice &)> &content)
{
    QSaveFile out(path);
    return out.open(QIODevice::WriteOnly) && out.setPermissions(filePermissions) && content(out) && out.commit();
}
