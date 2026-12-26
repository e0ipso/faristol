#include "OwnerOnlyFile.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <unistd.h>

namespace
{
constexpr auto sharedPermissions =
    QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
constexpr auto streamVersion = QDataStream::Qt_6_5;

QByteArray digest(const QByteArray &payload)
{
    return QCryptographicHash::hash(payload, QCryptographicHash::Sha256);
}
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

bool OwnerOnlyFile::writeChecked(const QString &path, quint32 magic, quint32 format, const QByteArray &payload)
{
    return write(path, [&](QIODevice &output) {
        QDataStream stream(&output);
        stream.setVersion(streamVersion);
        stream << magic << format << payload << digest(payload);
        return stream.status() == QDataStream::Ok;
    });
}

std::optional<QByteArray> OwnerOnlyFile::readChecked(QIODevice &input, quint32 magic, quint32 format)
{
    QDataStream stream(&input);
    stream.setVersion(streamVersion);
    quint32 fileMagic = 0, fileFormat = 0;
    QByteArray payload, check;
    stream >> fileMagic >> fileFormat;
    if (stream.status() != QDataStream::Ok || fileMagic != magic || fileFormat != format)
        return std::nullopt;
    stream >> payload >> check;
    if (stream.status() != QDataStream::Ok || !input.atEnd() || check != digest(payload))
        return std::nullopt;
    return payload;
}
