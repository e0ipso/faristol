#pragma once

#include <QSet>
#include <QString>
#include <QVariantMap>
#include <optional>

namespace FaristolResourceLinks
{
QSet<QString> ids(const QVariantMap &note);
bool contains(const QVariantMap &note, const QString &id);
// Returns an edit only when all active links to this resource can be removed in source.
std::optional<QString> unlink(const QVariantMap &note, const QString &id);
}
