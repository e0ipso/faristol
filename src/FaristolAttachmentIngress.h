#pragma once

#include "FaristolTransferTickets.h"
#include "LibrarySource.h"
#include <QHash>
#include <QSslServer>
#include <functional>
#include <optional>

class FaristolAttachmentSocket;

// The only public listener is still QSslServer. Qt HTTP Server receives the same
// TLS connections and routes all requests, including staged uploads: multipart
// POST /v1/notes/<id>/attachments and raw PUT /transfers/upload.
class FaristolAttachmentIngress final : public QSslServer
{
public:
    using Ticket = FaristolTransferTickets::Transfer<FaristolTransferTickets::Upload>;
    // Consumes the value of a Faristol-Transfer-Ticket header. Gives nullopt when the value authorizes no upload.
    using TicketCheck = std::function<std::optional<Ticket>(QByteArrayView value)>;

    struct Upload {
        LibrarySource::WriteStatus status = LibrarySource::WriteStatus::InvalidRequest;
        QString filename;
        QString mediaType;
        LibrarySource::StagedResource file{};
        bool closeConnection = false;
        // A raw upload: the consumed ticket, or nullopt when the request had no valid upload ticket.
        std::optional<Ticket> ticket = std::nullopt;
        // A raw upload without Content-Length or chunked framing.
        bool lengthRequired = false;
    };

    // Set before the server accepts connections. Without a check, every raw upload is refused.
    void setUploadTickets(TicketCheck check);
    QTcpSocket *nextPendingConnection() override;
    Upload takeUpload(const QHostAddress &address, quint16 port);

private:
    TicketCheck uploadTickets;
    QHash<std::pair<QHostAddress, quint16>, FaristolAttachmentSocket *> connections;
};
