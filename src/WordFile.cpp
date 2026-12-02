#include "WordFile.h"
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringDecoder>

using namespace Qt::StringLiterals;

namespace
{
QVariantMap refused(const QString &fileName, const QString &reason)
{
    return {{u"fileName"_s, fileName}, {u"type"_s, QString()}, {u"text"_s, QString()}, {u"reason"_s, reason}, {u"skippedImages"_s, 0}};
}

// pandoc writes an embedded image as a link to media/<name>, a file that Folio does not extract.
// Removes those links and returns how many it removed.
int removeImages(QString &text)
{
    static const QRegularExpression images(uR"re(!\[[^\]]*\]\(media/[^)\s]*(?:\s+"[^"]*")?\)|<img\b[^>]*\bsrc\s*=\s*"media/[^"]*"[^>]*>)re"_s);
    static const QRegularExpression emptyLines(u"\\n[ \\t]*\\n(?:[ \\t]*\\n)+"_s);
    int count = 0;
    for (auto it = images.globalMatch(text); it.hasNext(); it.next())
        ++count;
    if (count) {
        text.remove(images);
        text.replace(emptyLines, u"\n\n"_s);
    }
    return count;
}

// The first line of pandoc's error output, short enough to show in the wizard.
QString firstLine(const QByteArray &bytes)
{
    const auto line = QString::fromUtf8(bytes.left(4096)).trimmed().section(u'\n', 0, 0).trimmed();
    return line.size() > 200 ? line.left(200) + u'…' : line;
}
}

WordFile::WordFile(QObject *parent)
    : QObject(parent)
{
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &WordFile::timedOut);
    pandoc = QStandardPaths::findExecutable(u"pandoc"_s);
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

bool WordFile::accepts(const QUrl &url) const
{
    return QFileInfo(url.path()).suffix().compare(u"docx"_s, Qt::CaseInsensitive) == 0;
}

void WordFile::refresh()
{
    const auto found = QStandardPaths::findExecutable(u"pandoc"_s);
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
    if (!info.isFile()) {
        finish(refused(fileName, tr("Folio cannot find this file.")));
        return;
    }
    if (!available()) {
        finish(refused(fileName, tr("Folio needs pandoc to import Word documents. Install pandoc, then choose the file again.")));
        return;
    }
    output.clear();
    process = std::make_unique<QProcess>();
    process->setProgram(pandoc);
    // An absolute path never starts with "-", so pandoc cannot read it as an option.
    process->setArguments({u"--from=docx"_s, u"--to=gfm"_s, u"--wrap=none"_s, info.absoluteFilePath()});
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
    timer.stop();
    if (!process)
        return;
    // This can run in a handler of the process's own signals, so the process is deleted later.
    // Disconnect first: nothing reports the end of a process that Folio stopped.
    auto *stopped = process.release();
    stopped->disconnect(this);
    stopped->kill();
    stopped->deleteLater();
    output.clear();
    Q_EMIT convertingChanged();
}

void WordFile::finish(const QVariantMap &result)
{
    cancel();
    Q_EMIT finished(result);
}

void WordFile::readOutput()
{
    output += process->readAllStandardOutput();
    if (output.size() > maxSize)
        finish(refused(fileName, tr("The converted document is larger than 16 MB, so Folio does not import it.")));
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
        finish(refused(fileName, tr("The converted document is larger than 16 MB, so Folio does not import it.")));
        return;
    }
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString text = decoder(output);
    if (decoder.hasError() || text.contains(QChar::Null)) {
        finish(refused(fileName, tr("pandoc did not return UTF-8 text, so Folio cannot import this file.")));
        return;
    }
    const int skipped = removeImages(text);
    if (text.trimmed().isEmpty()) {
        finish(refused(fileName, tr("This Word document has no text to import.")));
        return;
    }
    finish({{u"fileName"_s, fileName}, {u"type"_s, u"word"_s}, {u"text"_s, text}, {u"reason"_s, QString()}, {u"skippedImages"_s, skipped}});
}

void WordFile::processFailed(QProcess::ProcessError error)
{
    // A crash or a kill also ends with finished(), which reports it.
    if (error == QProcess::FailedToStart)
        finish(refused(fileName, tr("Folio could not start pandoc to convert this file.")));
}

void WordFile::timedOut()
{
    if (process)
        finish(refused(fileName, tr("pandoc did not finish converting this file in %n second(s), so Folio stopped it.", "", qMax(1, timeoutMs / 1000))));
}
