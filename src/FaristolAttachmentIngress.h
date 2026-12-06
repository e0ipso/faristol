#pragma once

#include "LibrarySource.h"
#include <QHash>
#include <QSslServer>

class FaristolAttachmentSocket;

// The only public listener is still QSslServer. Qt HTTP Server receives the same
// TLS connections and routes all requests, including staged multipart uploads.
class FaristolAttachmentIngress final : public QSslServer
{
public:
    struct Upload {
        LibrarySource::WriteStatus status = LibrarySource::WriteStatus::InvalidRequest;
        QString filename;
        QString mediaType;
        LibrarySource::StagedResource file{};
        bool closeConnection = false;
    };

    QTcpSocket *nextPendingConnection() override;
    Upload takeUpload(const QHostAddress &address, quint16 port);

private:
    QHash<std::pair<QHostAddress, quint16>, FaristolAttachmentSocket *> connections;
};
