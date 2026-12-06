#include "SyncTarget.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVersionNumber>

using namespace Qt::StringLiterals;

namespace
{
// info.json holds a few keys and the encrypted master keys. Anything larger is not sync data.
constexpr qint64 maxSyncInfoSize = 4 * 1024 * 1024;

enum class FileRead {
    Missing,
    Unreadable,
    Invalid,
    Read
};

FileRead readSyncFile(const QString &path, QByteArray &data)
{
    const QFileInfo info(path);
    if (!info.exists())
        return FileRead::Missing;
    if (!info.isFile())
        return FileRead::Invalid;
    if (info.size() > maxSyncInfoSize)
        return FileRead::Invalid;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return FileRead::Unreadable;
    data = file.read(maxSyncInfoSize + 1);
    return data.size() > maxSyncInfoSize ? FileRead::Invalid : FileRead::Read;
}

// Joplin writes `version` as a positive whole number.
int syncVersion(const QJsonValue &value)
{
    if (!value.isDouble())
        return 0;
    const auto version = value.toDouble();
    return version >= 1 && version <= 1000000 && version == static_cast<int>(version) ? static_cast<int>(version) : 0;
}
}

SyncTarget::Status SyncTarget::inspect(const QString &path)
{
    const QFileInfo folder(path);
    const auto shown = QDir::toNativeSeparators(path);
    if (path.isEmpty() || folder.isRelative())
        return {tr("The stored sync folder is not a full path. Choose the Joplin sync folder again.")};
    if (!folder.exists())
        return {tr("Faristol cannot find the sync folder %1. Connect its drive or choose the folder again.").arg(shown)};
    if (!folder.isDir())
        return {tr("%1 is not a folder. Choose the Joplin sync folder again.").arg(shown)};
    if (!folder.isReadable() || !folder.isExecutable())
        return {tr("Faristol cannot read the sync folder %1. Check its permissions.").arg(shown)};

    const QDir dir(path);
    const auto older =
        tr("The sync folder %1 uses an older Joplin sync format. Sync it once with a current Joplin Desktop to upgrade it, then try again.").arg(shown);
    const auto newer = tr("The sync folder %1 uses a newer Joplin sync format than Faristol supports. Update Faristol, then try again.").arg(shown);
    const auto invalid =
        tr("The info.json file in the sync folder %1 is not valid Joplin sync data. Sync the folder with Joplin Desktop, then try again.").arg(shown);
    const auto unreadable = tr("Faristol cannot read the Joplin sync data in %1. Check the permissions of the folder’s files.").arg(shown);

    QByteArray data;
    switch (readSyncFile(dir.filePath(u"info.json"_s), data)) {
    case FileRead::Unreadable:
        return {unreadable};
    case FileRead::Invalid:
        return {invalid};
    case FileRead::Missing: {
        // Joplin treats a target with only .sync/version.txt as version 1, which needs an upgrade.
        switch (readSyncFile(dir.filePath(u".sync/version.txt"_s), data)) {
        case FileRead::Missing:
            return {tr("%1 has no Joplin sync data. Choose the folder that Joplin Desktop syncs to, or sync it once in Joplin Desktop.").arg(shown)};
        case FileRead::Unreadable:
            return {unreadable};
        case FileRead::Invalid:
        case FileRead::Read:
            break;
        }
        bool number = false;
        const auto version = QString::fromLatin1(data).trimmed().toInt(&number);
        return {number && version > supportedVersion ? newer : older};
    }
    case FileRead::Read:
        break;
    }

    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return {invalid};
    const auto info = document.object();

    const auto version = syncVersion(info[u"version"_s]);
    if (!version)
        return {invalid};
    if (version < supportedVersion)
        return {older};
    if (version > supportedVersion)
        return {newer};

    // Joplin treats a missing appMinVersion as 0.0.0.
    const auto appMinVersion = info[u"appMinVersion"_s];
    if (!appMinVersion.isUndefined() && !appMinVersion.isNull()) {
        if (!appMinVersion.isString())
            return {invalid};
        const auto required = QVersionNumber::fromString(appMinVersion.toString());
        if (required.isNull())
            return {invalid};
        if (QVersionNumber::compare(required, QVersionNumber::fromString(QLatin1StringView(validatedJoplinVersion))) > 0)
            return {tr("The sync folder %1 needs a Joplin version newer than %2, the latest Faristol supports. Update Faristol, then try again.")
                        .arg(shown, QLatin1StringView(validatedJoplinVersion))};
    }

    // Joplin stores the flag as {"value": true|false, "updatedTime": …}.
    bool encrypted = false;
    const auto e2ee = info[u"e2ee"_s];
    if (e2ee.isObject()) {
        const auto value = e2ee.toObject()[u"value"_s];
        if (!value.isBool())
            return {invalid};
        encrypted = value.toBool();
    } else if (!e2ee.isUndefined() && !e2ee.isNull()) {
        return {invalid};
    }
    return {{}, encrypted};
}

QString SyncTarget::writeProblem(const QString &path)
{
    const auto status = inspect(path);
    if (!status.problem.isEmpty())
        return status.problem;
    if (status.encrypted)
        return tr("The sync folder %1 uses end-to-end encryption, so Faristol opens it read-only. Edit these notes in Joplin Desktop.")
            .arg(QDir::toNativeSeparators(path));
    return {};
}
