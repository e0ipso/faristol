#include "PastedFiles.h"
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QMimeData>
#include <QMimeDatabase>
#include <QTemporaryDir>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
// Encoded image formats that are written as they are, in order of preference, with their suffix.
struct EncodedFormat {
    QString mime;
    QString suffix;
};
const QList<EncodedFormat> &encodedFormats()
{
    static const QList<EncodedFormat> formats{
        {u"image/png"_s, u"png"_s},
        {u"image/jpeg"_s, u"jpg"_s},
        {u"image/gif"_s, u"gif"_s},
        {u"image/webp"_s, u"webp"_s},
    };
    return formats;
}

bool isImageFile(const QUrl &url)
{
    return url.isLocalFile() && QMimeDatabase().mimeTypeForFile(url.toLocalFile(), QMimeDatabase::MatchExtension).name().startsWith(u"image/"_s);
}

bool hasOnlyImageFiles(const QMimeData *data)
{
    if (!data->hasUrls())
        return false;
    const auto urls = data->urls();
    return !urls.isEmpty() && std::all_of(urls.cbegin(), urls.cend(), isImageFile);
}

bool hasImageData(const QMimeData *data)
{
    if (data->hasText() && !data->text().trimmed().isEmpty())
        return false;
    if (data->hasImage())
        return true;
    return std::any_of(encodedFormats().cbegin(), encodedFormats().cend(), [data](const EncodedFormat &format) {
        return data->hasFormat(format.mime);
    });
}
}

PastedFiles::PastedFiles(QObject *parent)
    : QObject(parent)
{
}

PastedFiles::~PastedFiles() = default;

QQuickItem *PastedFiles::target() const
{
    return m_target;
}

void PastedFiles::setTarget(QQuickItem *target)
{
    if (m_target == target)
        return;
    if (m_target)
        m_target->removeEventFilter(this);
    m_target = target;
    if (m_target)
        m_target->installEventFilter(this);
    Q_EMIT targetChanged();
}

bool PastedFiles::enabled() const
{
    return m_enabled;
}

void PastedFiles::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    Q_EMIT enabledChanged();
}

QList<QUrl> PastedFiles::filesFor(const QMimeData *data)
{
    if (!data)
        return {};
    if (hasOnlyImageFiles(data))
        return data->urls();
    if (!hasImageData(data))
        return {};
    const auto file = writeImage(data);
    return file.isEmpty() ? QList<QUrl>() : QList<QUrl>{file};
}

QUrl PastedFiles::writeImage(const QMimeData *data)
{
    if (!m_folder) {
        m_folder = std::make_unique<QTemporaryDir>(QDir::tempPath() + u"/faristol-paste-XXXXXX"_s);
        if (!m_folder->isValid()) {
            m_folder.reset();
            return {};
        }
    }
    // Each paste gets a folder of its own, so two pastes in the same second keep their files.
    const auto folder = m_folder->filePath(QString::number(++m_written));
    if (!QDir().mkpath(folder))
        return {};
    const auto base = u"pasted-image-"_s + QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss"_s);

    // Keep the image's own encoding when the clipboard has one Faristol can read.
    for (const auto &format : encodedFormats()) {
        const auto bytes = data->data(format.mime);
        if (bytes.isEmpty() || QImage::fromData(bytes).isNull())
            continue;
        QFile file(folder + u'/' + base + u'.' + format.suffix);
        if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush())
            return QUrl::fromLocalFile(file.fileName());
        return {};
    }
    const auto image = qvariant_cast<QImage>(data->imageData());
    const auto path = folder + u'/' + base + u".png"_s;
    if (image.isNull() || !image.save(path, "PNG"))
        return {};
    return QUrl::fromLocalFile(path);
}

bool PastedFiles::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_target && m_enabled && event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->matches(QKeySequence::Paste)
        && m_target->isEnabled()) {
        const auto files = filesFor(QGuiApplication::clipboard()->mimeData());
        if (!files.isEmpty()) {
            event->accept();
            Q_EMIT pasted(files);
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}
