#pragma once

#include "FaristolApiAccess.h"
#include "FaristolClientCredentials.h"
#include <QByteArray>
#include <QByteArrayList>
#include <QHash>
#include <QPointer>
#include <QString>
#include <chrono>
#include <functional>
#include <optional>
#include <variant>

class LibraryOperations;

// Single-use tickets that authorize one attachment transfer for the MCP client that asked for it.
// The store is in memory and keeps only the SHA-256 digest of each ticket value. Use it on the
// listener's thread.
class FaristolTransferTickets
{
public:
    using Client = FaristolClientCredentials::Client;
    using Clock = FaristolClientCredentials::Clock;
    // The request header that carries a ticket. Never put a ticket in Authorization or in a URL.
    static constexpr auto header = "Faristol-Transfer-Ticket";
    static constexpr auto lifetime = std::chrono::minutes(5);

    // The client that gets a ticket, as its MCP request resolved it. registered is true for a client
    // from the FaristolClientCredentials registry, and false for a client of the MCP authorization server.
    struct Holder {
        Client client;
        bool registered = false;
    };
    // One file for a note. The upload is conditional on the note revision.
    struct Upload {
        QString noteId;
        QByteArray revision;
        qint64 size = 0;
        QString mediaType;
        QString filename;
        QByteArray idempotencyKey;
    };
    // One resource that the note links.
    struct Download {
        QString noteId;
        QString resourceId;
    };
    struct Issued {
        QByteArray value;
        Clock::time_point expires;
    };
    // A consumed ticket: what it binds, and access with the client's current grant.
    template<typename Target>
    struct Transfer {
        QString clientId;
        Target target;
        FaristolApiAccess access;
    };
    // Gives the current form of a client of the MCP authorization server, or nullopt after its session ended.
    using ApprovedClient = std::function<std::optional<Client>(const Client &issued)>;

    FaristolTransferTickets(LibraryOperations &library, FaristolClientCredentials &credentials, ApprovedClient approved, Clock::time_point (*now)());

    // Return nullopt when the holder has no grant, a registered holder has no grant in the registry, the store is
    // full or no value can be made.
    std::optional<Issued> issueUpload(const Holder &holder, Upload upload);
    std::optional<Issued> issueDownload(const Holder &holder, Download download);
    // Every presentation erases a known ticket, whatever the result. Return nullopt for an unknown,
    // expired or reused ticket, a ticket of the other kind, and a client that no longer resolves.
    std::optional<Transfer<Upload>> consumeUpload(QByteArrayView value);
    std::optional<Transfer<Download>> consumeDownload(QByteArrayView value);
    // Consumes the values of a request's Faristol-Transfer-Ticket header. One value gives the result of
    // consumeUpload or consumeDownload. More than one value gives nullopt and uses up each known ticket among them.
    std::optional<Transfer<Upload>> consumeUploadHeader(const QByteArrayList &values);
    std::optional<Transfer<Download>> consumeDownloadHeader(const QByteArrayList &values);
    // Erases the tickets of one client of the MCP authorization server.
    void dropApproved(const QString &clientId);
    void clear();

private:
    using Target = std::variant<Upload, Download>;
    struct Ticket {
        Holder holder;
        // FaristolClientCredentials::clientEpoch at issue. Registered clients only.
        quint64 epoch = 0;
        // The registry grant at issue. Registered clients only. Any change to it ends the ticket.
        std::optional<FaristolClientCredentials::Grant> registryGrant;
        Target target;
        Clock::time_point expires;
    };

    std::optional<Issued> issue(const Holder &holder, Target target);
    template<typename Kind>
    std::optional<Transfer<Kind>> consume(QByteArrayView value);
    template<typename Kind>
    std::optional<Transfer<Kind>> consumeHeader(const QByteArrayList &values);
    // Resolves the ticket's client on every call. A ticket gives no more than the client has at that moment.
    FaristolApiAccess::ClientResolver resolver(const Ticket &ticket) const;
    void prune();

    const QPointer<LibraryOperations> library;
    const QPointer<FaristolClientCredentials> credentials;
    const ApprovedClient approved;
    Clock::time_point (*const now)();
    QHash<QByteArray, Ticket> tickets;
};
