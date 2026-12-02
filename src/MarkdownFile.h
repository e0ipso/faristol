#pragma once
#include <QObject>
#include <QUrl>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// Reads a document that the user chose to import (JOPL-0138). It reads the file only; it never
// writes to it or near it.
class MarkdownFile : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    // Folio does not import a larger file.
    static constexpr qint64 maxSize = 16 * 1024 * 1024;

    // Reads the local file `url` and returns {fileName, type, text, reason}. `type` is "markdown"
    // for a UTF-8 text file with a Markdown or plain text extension, or "" with the reason Folio
    // cannot import the file. `text` is the file without a byte order mark, or "" on failure.
    Q_INVOKABLE QVariantMap read(const QUrl &url) const;
};
