#pragma once
#include <QObject>
#include <QtQml/qqmlregistration.h>

// Puts plain text on the system clipboard for QML, which has no clipboard API of its own. The menus
// use it to copy note and notebook IDs for the automation API (issue #93).
class Clipboard : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    // Replaces the clipboard contents with `text`. Returns false, and leaves the clipboard as it
    // was, when `text` is empty.
    Q_INVOKABLE bool copyText(const QString &text) const;
};
