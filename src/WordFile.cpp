#include "WordFile.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStringDecoder>
#include <optional>

using namespace Qt::StringLiterals;

namespace
{
QVariantMap refused(const QString &fileName, const QString &reason)
{
    return {{u"fileName"_s, fileName},
            {u"type"_s, QString()},
            {u"text"_s, QString()},
            {u"reason"_s, reason},
            {u"images"_s, QVariantList()},
            {u"skippedImages"_s, 0}};
}

// An image in pandoc's GitHub Markdown: ![alt](target "title") or <img src="target" ...>. The
// first or second group is the target.
const QRegularExpression &imagePattern()
{
    static const QRegularExpression images(uR"re(!\[[^\]]*\]\(([^)\s]+)(?:\s+"[^"]*")?\)|<img\b[^>]*\bsrc\s*=\s*"([^"]*)"[^>]*>)re"_s);
    return images;
}

// Calls `replace` with the target of every image in `text` and puts its answer in the target's
// place. An empty answer removes the whole image; no answer keeps it as it is.
template<typename Replace>
QString replaceImages(const QString &text, Replace replace)
{
    static const QRegularExpression emptyLines(u"\\n[ \\t]*\\n(?:[ \\t]*\\n)+"_s);
    QString out;
    qsizetype from = 0;
    bool removed = false;
    for (auto it = imagePattern().globalMatch(text); it.hasNext();) {
        const auto match = it.next();
        const int group = match.hasCaptured(1) ? 1 : 2;
        const auto target = match.captured(group);
        const std::optional<QString> answer = replace(target);
        out += QStringView(text).sliced(from, match.capturedStart() - from);
        if (!answer)
            out += match.captured();
        else if (answer->isEmpty())
            removed = true;
        else
            out += QStringView(text).sliced(match.capturedStart(), match.capturedStart(group) - match.capturedStart()) + *answer
                + QStringView(text).sliced(match.capturedEnd(group), match.capturedEnd() - match.capturedEnd(group));
        from = match.capturedEnd();
    }
    out += QStringView(text).sliced(from);
    if (removed)
        out.replace(emptyLines, u"\n\n"_s);
    return out;
}

// The first line of pandoc's error output, short enough to show in the wizard.
QString firstLine(const QByteArray &bytes)
{
    const auto line = QString::fromUtf8(bytes.left(4096)).trimmed().section(u'\n', 0, 0).trimmed();
    return line.size() > 200 ? line.left(200) + u'…' : line;
}

// pandoc on PATH. An app opened from Finder gets a minimal PATH, so on macOS look in the
// Homebrew folders too.
QString findPandoc()
{
    auto found = QStandardPaths::findExecutable(u"pandoc"_s);
#ifdef Q_OS_MACOS
    if (found.isEmpty())
        found = QStandardPaths::findExecutable(u"pandoc"_s, {u"/opt/homebrew/bin"_s, u"/usr/local/bin"_s});
#endif
    return found;
}
}

WordFile::WordFile(QObject *parent)
    : QObject(parent)
{
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &WordFile::timedOut);
    pandoc = findPandoc();
}

WordFile::~WordFile()
{
    // The destructor kills pandoc and waits for it.
    if (process)
        process->disconnect(this);
}

bool WordFile::available() const
{
    return !pandoc.isEmpty();
}

bool WordFile::converting() const
{
    return process != nullptr;
}

int WordFile::timeout() const
{
    return timeoutMs;
}

void WordFile::setTimeout(int milliseconds)
{
    milliseconds = qMax(1, milliseconds);
    if (milliseconds == timeoutMs)
        return;
    timeoutMs = milliseconds;
    Q_EMIT timeoutChanged();
}

QString WordFile::mediaFolder() const
{
    return media ? media->path() : QString();
}

bool WordFile::accepts(const QUrl &url) const
{
    return QFileInfo(url.path()).suffix().compare(u"docx"_s, Qt::CaseInsensitive) == 0;
}

void WordFile::refresh()
{
    const auto found = findPandoc();
    if (found == pandoc)
        return;
    const bool was = available();
    pandoc = found;
    if (was != available())
        Q_EMIT availableChanged();
}

void WordFile::convert(const QUrl &url)
{
    cancel();
    if (!url.isLocalFile()) {
        finish(refused(QString(), tr("Choose a file on this computer.")));
        return;
    }
    const QFileInfo info(url.toLocalFile());
    fileName = info.fileName();
    filePath = info.absoluteFilePath();
    fileSize = info.isFile() ? info.size() : -1;
    if (!info.isFile()) {
        finish(refused(fileName, tr("Faristol cannot find this file.")));
        return;
    }
    if (!available()) {
        finish(refused(fileName, tr("Faristol needs pandoc to import Word documents. Install pandoc, then choose the file again.")));
        return;
    }
    // pandoc writes the images into a folder that only this user can read, named in the links.
    // The folder is under the canonical temporary folder, as the image URLs are canonical paths
    // (collectImages): on macOS $TMPDIR is under /var, a symbolic link to /private/var.
    media = std::make_unique<QTemporaryDir>(QDir(QDir::tempPath()).canonicalPath() + u"/faristol-word-XXXXXX"_s);
    if (!media->isValid()) {
        media.reset();
        finish(refused(fileName, tr("Faristol could not make a temporary folder for this document's images.")));
        return;
    }
    Q_EMIT mediaFolderChanged();
    output.clear();
    process = std::make_unique<QProcess>();
    process->setProgram(pandoc);
    process->setWorkingDirectory(media->path());
    // Absolute paths never start with "-", so pandoc cannot read them as options.
    process->setArguments({u"--from=docx"_s, u"--to=gfm"_s, u"--wrap=none"_s, u"--extract-media="_s + media->path(), info.absoluteFilePath()});
    process->setStandardInputFile(QProcess::nullDevice());
    connect(process.get(), &QProcess::readyReadStandardOutput, this, &WordFile::readOutput);
    connect(process.get(), &QProcess::finished, this, &WordFile::processEnded);
    connect(process.get(), &QProcess::errorOccurred, this, &WordFile::processFailed);
    Q_EMIT convertingChanged();
    timer.start(timeoutMs);
    process->start(QIODevice::ReadOnly);
}

void WordFile::cancel()
{
    stop();
    removeMedia();
}

QString WordFile::linkImages(const QString &text, const QVariantMap &targets) const
{
    return replaceImages(text, [&targets](const QString &target) -> std::optional<QString> {
        if (!target.startsWith(u"media/"_s))
            return std::nullopt;
        return targets.value(target).toString();
    });
}

void WordFile::stop()
{
    timer.stop();
    if (!process)
        return;
    // This can run in a handler of the process's own signals, so the process is deleted later.
    // Disconnect first: nothing reports the end of a process that Faristol stopped.
    auto *stopped = process.release();
    stopped->disconnect(this);
    stopped->kill();
    stopped->deleteLater();
    output.clear();
    Q_EMIT convertingChanged();
}

void WordFile::removeMedia()
{
    if (!media)
        return;
    // stop() has already sent SIGKILL to a running pandoc. QTemporaryDir removes the folder.
    media.reset();
    Q_EMIT mediaFolderChanged();
}

void WordFile::finish(const QVariantMap &result)
{
    stop();
    // Only a converted document keeps its images, until the import ends.
    if (result.value(u"type"_s).toString().isEmpty())
        removeMedia();
    // The import wizard shows the file's full path and its size in bytes (JOPL-0170).
    auto described = result;
    if (!result.value(u"fileName"_s).toString().isEmpty()) {
        described.insert(u"path"_s, filePath);
        described.insert(u"size"_s, fileSize);
    }
    Q_EMIT finished(described);
}

QVariantList WordFile::collectImages(QString &text, int &skipped) const
{
    const auto folder = media->path();
    const QDir root(QFileInfo(folder).canonicalFilePath());
    QVariantList images;
    QSet<QString> listed;
    text = replaceImages(text, [&](const QString &target) -> std::optional<QString> {
        QString relative;
        if (target.startsWith(folder + u'/'))
            relative = target.mid(folder.size() + 1);
        else if (target.startsWith(u"./media/"_s))
            relative = target.mid(2);
        else if (target.startsWith(u"media/"_s))
            relative = target;
        else
            return std::nullopt;
        // pandoc may percent-encode a file name in a Markdown link.
        const QFileInfo file(folder + u'/' + QUrl::fromPercentEncoding(relative.toUtf8()));
        const auto path = file.canonicalFilePath();
        // Only a regular file inside the folder, not a link out of it, becomes a resource.
        if (file.isSymLink() || !file.isFile() || path.isEmpty() || !path.startsWith(root.path() + u'/') || file.size() > maxImageSize) {
            ++skipped;
            return QString();
        }
        // The link stays percent-encoded, so a space or parenthesis cannot end it.
        const auto link = QString::fromUtf8(QUrl::toPercentEncoding(root.relativeFilePath(path), "/"));
        if (!link.startsWith(u"media/"_s)) {
            ++skipped;
            return QString();
        }
        if (!listed.contains(link)) {
            listed.insert(link);
            images.append(QVariantMap{{u"link"_s, link}, {u"url"_s, QUrl::fromLocalFile(path)}});
        }
        return link;
    });
    return images;
}

void WordFile::readOutput()
{
    output += process->readAllStandardOutput();
    if (output.size() > maxSize)
        finish(refused(fileName, tr("The converted document is larger than 16 MB, so Faristol does not import it.")));
}

void WordFile::processEnded(int exitCode, QProcess::ExitStatus status)
{
    output += process->readAllStandardOutput();
    if (status != QProcess::NormalExit || exitCode != 0) {
        const auto detail = firstLine(process->readAllStandardError());
        finish(refused(fileName, detail.isEmpty() ? tr("pandoc could not convert this file.") : tr("pandoc could not convert this file: %1").arg(detail)));
        return;
    }
    if (output.size() > maxSize) {
        finish(refused(fileName, tr("The converted document is larger than 16 MB, so Faristol does not import it.")));
        return;
    }
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString text = decoder(output);
    if (decoder.hasError() || text.contains(QChar::Null)) {
        finish(refused(fileName, tr("pandoc did not return UTF-8 text, so Faristol cannot import this file.")));
        return;
    }
    int skipped = 0;
    const auto images = collectImages(text, skipped);
    if (text.trimmed().isEmpty()) {
        finish(refused(fileName, tr("This Word document has no text to import.")));
        return;
    }
    finish(
        {{u"fileName"_s, fileName}, {u"type"_s, u"word"_s}, {u"text"_s, text}, {u"reason"_s, QString()}, {u"images"_s, images}, {u"skippedImages"_s, skipped}});
}

void WordFile::processFailed(QProcess::ProcessError error)
{
    // A crash or a kill also ends with finished(), which reports it.
    if (error == QProcess::FailedToStart)
        finish(refused(fileName, tr("Faristol could not start pandoc to convert this file.")));
}

void WordFile::timedOut()
{
    if (process)
        finish(refused(fileName, tr("pandoc did not finish converting this file in %n second(s), so Faristol stopped it.", "", qMax(1, timeoutMs / 1000))));
}
