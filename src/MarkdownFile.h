#pragma once
#include <QFileInfo>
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

    // Faristol does not import a larger file.
    static constexpr qint64 maxSize = 16 * 1024 * 1024;

    // Reads the local file `url` and returns {fileName, path, size, type, text, reason}. `path` is
    // the full path and `size` the size in bytes, or -1 when there is no such file; a URL that is
    // not a local file gives neither. `type` is "markdown" for a UTF-8 text file with a Markdown or
    // plain text extension, or "" with the reason Faristol cannot import the file. `text` is the file
    // without a byte order mark, or "" on failure.
    Q_INVOKABLE QVariantMap read(const QUrl &url) const;

private:
    QVariantMap readFile(const QFileInfo &info) const;
};
