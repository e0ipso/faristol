#pragma once
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <memory>

// Converts a Word document that the user chose to import to Markdown with pandoc (JOPL-0139).
// pandoc runs as a separate process, without a shell, and reads the file only. Folio links no
// conversion library, so Word import is available only when pandoc is installed.
class WordFile : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // pandoc is on the search path. refresh() looks again.
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    // A conversion is running. It ends with finished().
    Q_PROPERTY(bool converting READ converting NOTIFY convertingChanged)
    // The longest time in milliseconds that a conversion can take before Folio stops it.
    Q_PROPERTY(int timeout READ timeout WRITE setTimeout NOTIFY timeoutChanged)

public:
    explicit WordFile(QObject *parent = nullptr);
    ~WordFile() override;

    // Folio does not import a larger conversion result.
    static constexpr qint64 maxSize = 16 * 1024 * 1024;

    bool available() const;
    bool converting() const;
    int timeout() const;
    void setTimeout(int milliseconds);

    // True when `url` names a file that Folio converts as a Word document.
    Q_INVOKABLE bool accepts(const QUrl &url) const;
    // Looks for pandoc on the search path again, for example after the user installed it.
    Q_INVOKABLE void refresh();
    // Starts to convert the local file `url` and stops a conversion that is running. finished()
    // gives {fileName, type, text, reason, skippedImages}: `type` is "word" with the Markdown in
    // `text`, or "" with the reason Folio cannot import the file.
    Q_INVOKABLE void convert(const QUrl &url);
    // Stops a conversion that is running. finished() is not sent for it.
    Q_INVOKABLE void cancel();

Q_SIGNALS:
    void availableChanged();
    void convertingChanged();
    void timeoutChanged();
    void finished(const QVariantMap &result);

private:
    void finish(const QVariantMap &result);
    void processEnded(int exitCode, QProcess::ExitStatus status);
    void processFailed(QProcess::ProcessError error);
    void readOutput();
    void timedOut();

    QString pandoc;
    std::unique_ptr<QProcess> process;
    QTimer timer;
    QString fileName;
    QByteArray output;
    int timeoutMs = 60000;
};
