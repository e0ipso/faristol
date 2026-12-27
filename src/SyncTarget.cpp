#include "SyncTarget.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QVersionNumber>
#ifdef Q_OS_UNIX
#include <cerrno>
#include <unistd.h>
#endif

using namespace Qt::StringLiterals;

namespace
{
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
    if (info.size() > SyncTarget::maxSyncInfoSize)
        return FileRead::Invalid;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return FileRead::Unreadable;
    data = file.read(SyncTarget::maxSyncInfoSize + 1);
    return data.size() > SyncTarget::maxSyncInfoSize ? FileRead::Invalid : FileRead::Read;
}

// Joplin's SyncInfo defaults for a version 3 target with encryption off, in Joplin's key order.
constexpr char defaultSyncInfo[] =
    R"({"version":3,"e2ee":{"value":false,"updatedTime":0},"activeMasterKeyId":{"value":"","updatedTime":0},"masterKeys":[],"ppk":{"value":null,"updatedTime":0},"appMinVersion":"3.7.0"})";

// Writes `content` to an open new file, syncs it to disk and closes it.
bool writeNewFile(QFile &file, const QByteArray &content)
{
    bool written = file.write(content) == content.size() && file.flush();
#ifdef Q_OS_UNIX
    written = written && ::fsync(file.handle()) == 0;
#endif
    file.close();
    return written;
}

// Gives the finished temporary file `from` the name `to`, but never replaces a file at `to`.
bool publishNewFile(const QString &from, const QString &to, const QByteArray &content)
{
#ifdef Q_OS_UNIX
    // QFile::rename can fall back to rename(2), which replaces the target, after it checked that the
    // target is absent. link(2) fails with EEXIST instead.
    if (::link(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0)
        return true;
    if (errno == EEXIST)
        return false;
    // The file system has no hard links. An exclusive create never replaces a file either.
    QFile target(to);
    if (!target.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return false;
    if (writeNewFile(target, content))
        return true;
    target.remove();
    return false;
#else
    // QFile::rename refuses when the target exists.
    Q_UNUSED(content)
    return QFile::rename(from, to);
#endif
}

// Creates `name` in the empty folder `root` through Joplin's temp/ folder. It never replaces a
// file, so a concurrent Joplin sync that writes the same name first wins. A failure leaves the
// folder empty, so the user can try again.
bool createFile(const QDir &root, const QString &name, const QByteArray &content)
{
    const auto tempDirName = u"temp"_s;
    if (!root.mkdir(tempDirName))
        return false;

    // A random suffix keeps the name unique. NewOnly never opens a file that exists.
    QFile temp;
    bool opened = false;
    for (int attempt = 0; attempt < 8 && !opened; ++attempt) {
        temp.setFileName(root.filePath(tempDirName + u'/' + name + u".tmp-"_s + QString::number(QRandomGenerator::global()->generate(), 16)));
        opened = temp.open(QIODevice::WriteOnly | QIODevice::NewOnly);
    }
    const bool created = opened && writeNewFile(temp, content) && publishNewFile(temp.fileName(), root.filePath(name), content);
    // Joplin never clears temp/, so Faristol removes its own temporary file. rmdir removes temp/
    // only while it is empty.
    if (opened)
        QFile::remove(temp.fileName());
    if (!created)
        root.rmdir(tempDirName);
    return created;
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
    const auto target = tr("The sync folder %1").arg(shown);
    const auto older = infoProblemReason(InfoProblem::Older, target, {});
    const auto newer = infoProblemReason(InfoProblem::Newer, target, {});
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

    const auto info = checkInfo(data);
    if (auto reason = infoProblemReason(info.problem, target, invalid); !reason.isEmpty())
        return {std::move(reason)};
    return {{}, info.encrypted};
}

QString SyncTarget::infoProblemReason(InfoProblem problem, const QString &target, const QString &invalid)
{
    switch (problem) {
    case InfoProblem::None:
        break;
    case InfoProblem::Invalid:
        return invalid;
    case InfoProblem::Older:
        return tr("%1 uses an older Joplin sync format. Sync it once with a current Joplin Desktop to upgrade it, then try again.").arg(target);
    case InfoProblem::Newer:
        return tr("%1 uses a newer Joplin sync format than Faristol supports. Update Faristol, then try again.").arg(target);
    case InfoProblem::NewerJoplin:
        return tr("%1 needs a Joplin version newer than %2, the latest Faristol supports. Update Faristol, then try again.")
            .arg(target, QLatin1StringView(validatedJoplinVersion));
    }
    return {};
}

SyncTarget::Info SyncTarget::checkInfo(const QByteArray &data)
{
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return {InfoProblem::Invalid};
    const auto info = document.object();

    const auto version = syncVersion(info[u"version"_s]);
    if (!version)
        return {InfoProblem::Invalid};
    if (version < supportedVersion)
        return {InfoProblem::Older};
    if (version > supportedVersion)
        return {InfoProblem::Newer};

    // Joplin treats a missing appMinVersion as 0.0.0.
    const auto appMinVersion = info[u"appMinVersion"_s];
    if (!appMinVersion.isUndefined() && !appMinVersion.isNull()) {
        if (!appMinVersion.isString())
            return {InfoProblem::Invalid};
        const auto required = QVersionNumber::fromString(appMinVersion.toString());
        if (required.isNull())
            return {InfoProblem::Invalid};
        if (QVersionNumber::compare(required, QVersionNumber::fromString(QLatin1StringView(validatedJoplinVersion))) > 0)
            return {InfoProblem::NewerJoplin};
    }

    // Joplin stores the flag as {"value": true|false, "updatedTime": …}.
    bool encrypted = false;
    const auto e2ee = info[u"e2ee"_s];
    if (e2ee.isObject()) {
        const auto value = e2ee.toObject()[u"value"_s];
        if (!value.isBool())
            return {InfoProblem::Invalid};
        encrypted = value.toBool();
    } else if (!e2ee.isUndefined() && !e2ee.isNull()) {
        return {InfoProblem::Invalid};
    }
    return {InfoProblem::None, encrypted};
}

QString SyncTarget::initialize(const QString &path)
{
    const QFileInfo folder(path);
    const auto shown = QDir::toNativeSeparators(path);
    if (path.isEmpty())
        return tr("Choose a folder for the new library.");
    if (folder.isRelative())
        return tr("%1 is not a full path. Choose a full path for the new library.").arg(shown);
    if (!folder.exists())
        return tr("Faristol cannot find the folder %1. Create it or choose another folder.").arg(shown);
    if (!folder.isDir())
        return tr("%1 is not a folder. Choose an empty folder for the new library.").arg(shown);
    // A folder that Faristol cannot list would look empty.
    if (!folder.isReadable())
        return tr("Faristol cannot read the folder %1. Check its permissions or choose another folder.").arg(shown);
    const QDir dir(path);
    if (!dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot).isEmpty())
        return tr("The folder %1 is not empty. Choose an empty folder for the new library.").arg(shown);
    if (!folder.isWritable() || !folder.isExecutable())
        return tr("Faristol cannot write to the folder %1. Check its permissions or choose another folder.").arg(shown);
    if (!createFile(dir, u"info.json"_s, QByteArray(defaultSyncInfo)))
        return tr("Faristol could not create the Joplin sync data in %1. Check the folder’s permissions, then try again.").arg(shown);
    return inspect(path).problem;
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
