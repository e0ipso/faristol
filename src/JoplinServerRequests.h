#pragma once
#include "JoplinServerSource.h"
#include "SyncTarget.h"
#include <QNetworkReply>

// The request types and helpers that the reads (JoplinServerSource.cpp) and the writes
// (JoplinServerWrites.cpp) of JoplinServerSource share. Only those two files include it.
namespace JoplinServerRequests
{
// A larger item is not one that Faristol can show, as in a sync folder. A delta page or a session
// answer is far smaller.
constexpr qint64 maxItemSize = 32 * 1024 * 1024;

// The content route of the item `name` at the account root.
inline QString contentPath(const QString &name)
{
    return QStringLiteral("api/items/root:/") + name + QStringLiteral(":/content");
}

// The metadata route of the item `name`, which DELETE uses.
inline QString itemPath(const QString &name)
{
    return QStringLiteral("api/items/root:/") + name + QLatin1Char(':');
}

inline bool flag(const QVariantMap &item, const QString &key)
{
    return item.value(key).toLongLong() != 0;
}

// Why Faristol does not use the account at `url` with this info.json problem, or an empty string
// for InfoProblem::None.
QString infoProblemReason(SyncTarget::InfoProblem problem, const QString &url);
}

struct JoplinServerSource::Request {
    QByteArray method = "GET";
    // The path under the server URL, without a leading slash.
    QString path;
    // The delta cursor. It is sent only when it is not empty.
    QString cursor;
    QByteArray body;
    // The Content-Type of the body. Empty sends application/json with a body that is not empty.
    QByteArray contentType;
    // A reply that grows past this many bytes stops.
    qint64 maxBytes = JoplinServerRequests::maxItemSize;
    // Runs with each reply when it starts (see RequestQueue::Call::started).
    std::function<void(QNetworkReply *)> started;
    // The request was sent again after a new sign-in.
    bool repeated = false;
};

struct JoplinServerSource::Reply {
    int status = 0;
    QNetworkReply::NetworkError error = QNetworkReply::NoError;
    // What the reply holds at its end. A streamed reply has passed the rest on already.
    QByteArray body;
    bool tooLarge = false;
};

struct JoplinServerSource::Problem {
    WriteStatus status = WriteStatus::BackendUnavailable;
    QString reason;
    // The HTTP status, or 0 when no answer came.
    int httpStatus = 0;
    // The `code` of a JSON error answer, such as "resyncRequired".
    QString code{};
    // No answer came, other than a certificate failure, or the server failed with 5xx.
    bool unreachable = false;
};
