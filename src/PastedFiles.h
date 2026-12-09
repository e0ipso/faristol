#pragma once
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QUrl>
#include <QtQml/qqmlregistration.h>
#include <memory>

class QMimeData;
class QTemporaryDir;

// Pasted images become attachments. PastedFiles watches the key presses of `target`, a text
// area. When the user pastes and the clipboard holds an image, it takes the paste and emits
// `pasted` with local file URLs to attach. Any other paste goes to the target as usual.
//
// The clipboard holds an image when it has one of these:
// - Image data with no plain text, for example a screenshot or a browser's "Copy Image". When the
//   clipboard also has plain text, for example a copy from a spreadsheet, the paste stays text.
//   PastedFiles writes the image to a temporary file, which it keeps until it is destroyed.
// - Only local image files, for example image files copied in a file manager.
class PastedFiles : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *target READ target WRITE setTarget NOTIFY targetChanged)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)

public:
    explicit PastedFiles(QObject *parent = nullptr);
    ~PastedFiles() override;

    QQuickItem *target() const;
    void setTarget(QQuickItem *target);
    bool enabled() const;
    void setEnabled(bool enabled);

    // The files to attach for the clipboard `data`, or none when the paste is not an image. Image
    // data is written to a new file in this object's temporary folder.
    QList<QUrl> filesFor(const QMimeData *data);

Q_SIGNALS:
    void targetChanged();
    void enabledChanged();
    // The user pasted the image files `files` into the target.
    void pasted(const QList<QUrl> &files);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QUrl writeImage(const QMimeData *data);

    QPointer<QQuickItem> m_target;
    bool m_enabled = true;
    std::unique_ptr<QTemporaryDir> m_folder;
    int m_written = 0;
};
