#include "Clipboard.h"
#include <QClipboard>
#include <QGuiApplication>

bool Clipboard::copyText(const QString &text) const
{
    if (text.isEmpty())
        return false;
    QGuiApplication::clipboard()->setText(text);
    return true;
}
