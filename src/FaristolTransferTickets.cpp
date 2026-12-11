#include "FaristolTransferTickets.h"
#include "FaristolOAuth.h"
#include <QRandomGenerator>
#include <array>

namespace
{
using Grant = FaristolClientCredentials::Grant;

constexpr int valueBytes = 32;
// The base64url length of valueBytes without padding.
constexpr qsizetype valueSize = (valueBytes * 4 + 2) / 3;
// A client that holds maxClientTickets loses its oldest one to the next, so one client cannot fill the store.
constexpr qsizetype maxClientTickets = 16;
constexpr qsizetype maxTickets = 1024;

QByteArray newValue()
{
    std::array<quint32, valueBytes / sizeof(quint32)> words;
    QRandomGenerator::system()->fillRange(words.data(), words.size());
    return QByteArray(reinterpret_cast<const char *>(words.data()), valueBytes).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

// The current grant, limited to the library and the write flags of the grant at issue.
std::optional<Grant> narrowed(Grant current, const Grant &issued)
{
    if (current.library != issued.library)
        return std::nullopt;
    current.notesWrite &= issued.notesWrite;
    current.notebooksWrite &= issued.notebooksWrite;
    return current;
}
}

FaristolTransferTickets::FaristolTransferTickets(LibraryOperations &library,
                                                 FaristolClientCredentials &credentials,
                                                 ApprovedClient approved,
                                                 Clock::time_point (*now)())
    : library(&library)
    , credentials(&credentials)
    , approved(std::move(approved))
    , now(now)
{
}

std::optional<FaristolTransferTickets::Issued> FaristolTransferTickets::issueUpload(const Holder &holder, Upload upload)
{
    return issue(holder, std::move(upload));
}

std::optional<FaristolTransferTickets::Issued> FaristolTransferTickets::issueDownload(const Holder &holder, Download download)
{
    return issue(holder, std::move(download));
}

std::optional<FaristolTransferTickets::Issued> FaristolTransferTickets::issue(const Holder &holder, Target target)
{
    if (!holder.client.grant || holder.client.id.isEmpty() || (holder.registered && !credentials))
        return std::nullopt;
    std::optional<Grant> registryGrant;
    if (holder.registered) {
        const auto registration = credentials->registration(holder.client.id);
        if (!registration || !registration->grant)
            return std::nullopt;
        registryGrant = registration->grant;
    }
    prune();
    auto oldest = tickets.end();
    qsizetype held = 0;
    for (auto it = tickets.begin(); it != tickets.end(); ++it) {
        if (it->holder.client.id != holder.client.id)
            continue;
        ++held;
        if (oldest == tickets.end() || it->expires < oldest->expires)
            oldest = it;
    }
    if (held >= maxClientTickets)
        tickets.erase(oldest);
    auto value = newValue();
    auto key = FaristolOAuth::digest(value);
    if (tickets.size() >= maxTickets || tickets.contains(key))
        return std::nullopt;
    const auto expires = now() + lifetime;
    const quint64 epoch = holder.registered ? credentials->clientEpoch(holder.client.id) : 0;
    tickets.insert(std::move(key), {holder, epoch, std::move(registryGrant), std::move(target), expires});
    return Issued{std::move(value), expires};
}

template<typename Kind>
std::optional<FaristolTransferTickets::Transfer<Kind>> FaristolTransferTickets::consume(QByteArrayView value)
{
    if (value.size() != valueSize)
        return std::nullopt;
    prune();
    const auto found = tickets.constFind(FaristolOAuth::digest(value));
    if (found == tickets.cend())
        return std::nullopt;
    // Any presentation uses the ticket up, so a refused or failed transfer cannot try it again.
    const auto ticket = *found;
    tickets.erase(found);
    const auto *target = std::get_if<Kind>(&ticket.target);
    if (!target || !library)
        return std::nullopt;
    FaristolApiAccess access(*library, resolver(ticket));
    if (!access.authenticatedClient())
        return std::nullopt;
    return Transfer<Kind>{ticket.holder.client.id, *target, std::move(access)};
}

std::optional<FaristolTransferTickets::Transfer<FaristolTransferTickets::Upload>> FaristolTransferTickets::consumeUpload(QByteArrayView value)
{
    return consume<Upload>(value);
}

std::optional<FaristolTransferTickets::Transfer<FaristolTransferTickets::Download>> FaristolTransferTickets::consumeDownload(QByteArrayView value)
{
    return consume<Download>(value);
}

template<typename Kind>
std::optional<FaristolTransferTickets::Transfer<Kind>> FaristolTransferTickets::consumeHeader(const QByteArrayList &values)
{
    if (values.size() == 1)
        return consume<Kind>(values.constFirst());
    // A request with more than one ticket gets no transfer, and still uses up each ticket that it presents.
    for (const auto &value : values) {
        if (value.size() == valueSize)
            tickets.remove(FaristolOAuth::digest(value));
    }
    return std::nullopt;
}

std::optional<FaristolTransferTickets::Transfer<FaristolTransferTickets::Upload>> FaristolTransferTickets::consumeUploadHeader(const QByteArrayList &values)
{
    return consumeHeader<Upload>(values);
}

std::optional<FaristolTransferTickets::Transfer<FaristolTransferTickets::Download>> FaristolTransferTickets::consumeDownloadHeader(const QByteArrayList &values)
{
    return consumeHeader<Download>(values);
}

FaristolApiAccess::ClientResolver FaristolTransferTickets::resolver(const Ticket &ticket) const
{
    const auto &issued = ticket.holder.client;
    if (ticket.holder.registered) {
        // The registry is read again on every call. Revocation, rotation, a grant removal or a library change
        // changes the epoch, which ends the ticket even when undone. Any other grant change keeps the epoch, so
        // the ticket also ends while the registry grant differs from the one at issue.
        return [credentials = credentials, issued, epoch = ticket.epoch, registryGrant = ticket.registryGrant]() -> std::optional<Client> {
            if (!credentials || credentials->clientEpoch(issued.id) != epoch)
                return std::nullopt;
            const auto registration = credentials->registration(issued.id);
            if (!registration || !registration->grant || registration->grant != registryGrant)
                return std::nullopt;
            const auto grant = narrowed(*registration->grant, *issued.grant);
            return grant ? std::optional(Client{issued.id, grant}) : std::nullopt;
        };
    }
    return [approved = approved, issued]() -> std::optional<Client> {
        const auto current = approved ? approved(issued) : std::nullopt;
        const auto grant = current && current->id == issued.id && current->grant ? narrowed(*current->grant, *issued.grant) : std::nullopt;
        return grant ? std::optional(Client{issued.id, grant}) : std::nullopt;
    };
}

void FaristolTransferTickets::dropApproved(const QString &clientId)
{
    tickets.removeIf([&clientId](const auto &entry) {
        return !entry.value().holder.registered && entry.value().holder.client.id == clientId;
    });
}

void FaristolTransferTickets::clear()
{
    tickets.clear();
}

void FaristolTransferTickets::prune()
{
    const auto time = now();
    tickets.removeIf([this, time](const auto &entry) {
        const auto &ticket = entry.value();
        return ticket.expires <= time || (ticket.holder.registered && (!credentials || credentials->clientEpoch(ticket.holder.client.id) != ticket.epoch));
    });
}
