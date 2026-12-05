#include "MarkdownFile.h"
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QStringDecoder>

using namespace Qt::StringLiterals;

namespace
{
QVariantMap refused(const QString &fileName, const QString &reason)
{
    return {{u"fileName"_s, fileName}, {u"type"_s, QString()}, {u"text"_s, QString()}, {u"reason"_s, reason}};
}

bool markdownSuffix(const QString &suffix)
{
    static const QStringList suffixes{u"md"_s, u"markdown"_s, u"mdown"_s, u"mkd"_s, u"mkdn"_s, u"mdwn"_s, u"mdtext"_s, u"mdtxt"_s, u"text"_s, u"txt"_s};
    return suffixes.contains(suffix.toLower());
}
}

QVariantMap MarkdownFile::read(const QUrl &url) const
{
    if (!url.isLocalFile())
        return refused(QString(), tr("Choose a file on this computer."));
    const QFileInfo info(url.toLocalFile());
    // The import wizard shows the file's full path and its size in bytes (JOPL-0170).
    auto result = readFile(info);
    result.insert(u"path"_s, info.absoluteFilePath());
    result.insert(u"size"_s, info.isFile() ? info.size() : qint64(-1));
    return result;
}

QVariantMap MarkdownFile::readFile(const QFileInfo &info) const
{
    const auto fileName = info.fileName();
    if (!info.isFile())
        return refused(fileName, tr("Faristol cannot find this file."));
    if (!markdownSuffix(info.suffix())) {
        const auto kind = QMimeDatabase().mimeTypeForFile(info).comment();
        return refused(fileName, tr("Faristol imports Markdown files only. This file is: %1.").arg(kind));
    }
    if (info.size() > maxSize)
        return refused(fileName, tr("This file is larger than 16 MB, so Faristol does not import it."));
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly))
        return refused(fileName, tr("Faristol cannot read this file."));
    const auto bytes = file.read(maxSize + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > maxSize)
        return refused(fileName, tr("Faristol cannot read this file."));
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString text = decoder(bytes);
    if (decoder.hasError() || text.contains(QChar::Null))
        return refused(fileName, tr("This file is not UTF-8 text, so Faristol cannot import it as Markdown."));
    if (text.startsWith(QChar::ByteOrderMark))
        text.remove(0, 1);
    return {{u"fileName"_s, fileName}, {u"type"_s, u"markdown"_s}, {u"text"_s, text}, {u"reason"_s, QString()}};
}
