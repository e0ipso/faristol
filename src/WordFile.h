#pragma once
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <memory>

// Converts a Word document that the user chose to import to Markdown with pandoc (JOPL-0139).
// pandoc runs as a separate process, without a shell, and reads the file only. Faristol links no
// conversion library, so Word import is available only when pandoc is installed. pandoc extracts
// the document's images into a private temporary folder, which stays until the next conversion,
// cancel() or the end of the object (JOPL-0179).
class WordFile : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // pandoc is on the search path. refresh() looks again.
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    // A conversion is running. It ends with finished().
    Q_PROPERTY(bool converting READ converting NOTIFY convertingChanged)
    // The longest time in milliseconds that a conversion can take before Faristol stops it.
    Q_PROPERTY(int timeout READ timeout WRITE setTimeout NOTIFY timeoutChanged)
    // The temporary folder of the running or last converted document's images, or "".
    Q_PROPERTY(QString mediaFolder READ mediaFolder NOTIFY mediaFolderChanged)

public:
    explicit WordFile(QObject *parent = nullptr);
    ~WordFile() override;

    // Faristol does not import a larger conversion result.
    static constexpr qint64 maxSize = 16 * 1024 * 1024;
    // Faristol skips a larger image, as Library::attachFile refuses it (LibrarySource::maxResourceSize).
    static constexpr qint64 maxImageSize = 32 * 1024 * 1024;

    bool available() const;
    bool converting() const;
    int timeout() const;
    void setTimeout(int milliseconds);
    QString mediaFolder() const;

    // True when `url` names a file that Faristol converts as a Word document.
    Q_INVOKABLE bool accepts(const QUrl &url) const;
    // Looks for pandoc on the search path again, for example after the user installed it.
    Q_INVOKABLE void refresh();
    // Starts to convert the local file `url` and stops a conversion that is running. finished()
    // gives {fileName, path, size, type, text, reason, images, skippedImages}: `path` is the full
    // path and `size` the size in bytes, or -1 when there is no such file; a URL that is not a
    // local file gives neither. `type` is "word" with the Markdown in `text`, or "" with the
    // reason Faristol cannot import the file. `images` lists the extracted images as {link, url}:
    // `text` links each one as `link` ("media/<name>"), and `url` is the image file in
    // mediaFolder. `skippedImages` counts the image links that Faristol removed because they name
    // no usable image file.
    Q_INVOKABLE void convert(const QUrl &url);
    // Stops a conversion that is running, and removes the images of the last conversion.
    // finished() is not sent for a stopped conversion.
    Q_INVOKABLE void cancel();
    // Gives `text`, a finished conversion's Markdown, with each "media/<name>" image link that
    // `targets` names pointing at its value instead, such as ":/<resource id>". Removes the other
    // image links to "media/<name>".
    Q_INVOKABLE QString linkImages(const QString &text, const QVariantMap &targets) const;

Q_SIGNALS:
    void availableChanged();
    void convertingChanged();
    void timeoutChanged();
    void mediaFolderChanged();
    void finished(const QVariantMap &result);

private:
    void stop();
    void removeMedia();
    void finish(const QVariantMap &result);
    // Points the image links of `text` that name a file in the media folder at "media/<name>",
    // removes the others, and returns the images as finished() lists them.
    QVariantList collectImages(QString &text, int &skipped) const;
    void processEnded(int exitCode, QProcess::ExitStatus status);
    void processFailed(QProcess::ProcessError error);
    void readOutput();
    void timedOut();

    QString pandoc;
    std::unique_ptr<QProcess> process;
    std::unique_ptr<QTemporaryDir> media;
    QTimer timer;
    QString fileName;
    QString filePath;
    qint64 fileSize = -1;
    QByteArray output;
    int timeoutMs = 60000;
};
