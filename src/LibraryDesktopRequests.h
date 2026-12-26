#pragma once
#include "LibrarySource.h"
#include <QUuid>

// The request helpers that the desktop's journaled writes on Library share.
namespace LibraryDesktopRequests
{
// The local desktop has its own journal namespace, as in createChildNotebook.
inline QString desktopClient()
{
    return QStringLiteral("00000000000000000000000000000000");
}

inline QString newRequestId(const QString &retryKey)
{
    return retryKey.isEmpty() ? QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex()) : retryKey;
}

// A retry with the same key replays a confirmed result or continues an unsettled one. Any other
// result is final, and a new attempt reads the item again.
inline bool retryable(LibrarySource::WriteStatus status)
{
    using Status = LibrarySource::WriteStatus;
    return status == Status::Confirmed || status == Status::WriteUnconfirmed || status == Status::OperationInProgress || status == Status::RecoveryRequired
        || status == Status::LibraryChanged || status == Status::BackendUnavailable || status == Status::BackendSignInRequired;
}
}
