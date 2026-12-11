#include "FaristolAttachmentIngress.h"
#include <QCryptographicHash>
#include <QDir>
#include <QRegularExpression>
#include <QSslSocket>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <optional>
#include <span>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
using Status = LibrarySource::WriteStatus;
using Upload = FaristolAttachmentIngress::Upload;

constexpr qsizetype blockSize = 64 * 1024;
constexpr qsizetype headerLimit = 64 * 1024;
constexpr qsizetype partHeaderLimit = 8192;
constexpr qint64 fileLimit = LibrarySource::maxResourceSize;
constexpr qint64 rejectedBodyLimit = fileLimit + blockSize;
constexpr auto rejectedBodyTimeout = std::chrono::seconds(5);

std::optional<QHash<QString, QString>> headerParameters(QStringView rest)
{
    static const QRegularExpression parameter(uR"rx(\s*;\s*([!#$%&'*+.^_`|~0-9a-z-]+)\s*=\s*(?:"((?:[^"\\\r\n]|\\[^\r\n])*)"|([!#$%&'*+.^_`|~0-9a-z-]+)))rx"_s,
                                              QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression quotedPair(uR"(\\(["\\]))"_s);
    QHash<QString, QString> values;
    while (!rest.trimmed().isEmpty()) {
        const auto match = parameter.matchView(rest, 0, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
        if (!match.hasMatch())
            return std::nullopt;
        const auto name = match.captured(1).toLower();
        if (values.contains(name))
            return std::nullopt;
        values.insert(name, match.capturedStart(2) >= 0 ? match.captured(2).replace(quotedPair, u"\\1"_s) : match.captured(3));
        rest = rest.sliced(match.capturedLength());
    }
    return values;
}

bool parsePartHeaders(QByteArrayView lines, Upload &part)
{
    QHash<QByteArray, QByteArray> headers;
    for (const auto &line : lines.toByteArray().split('\n')) {
        const auto colon = line.indexOf(':');
        if (colon < 1)
            return false;
        const auto name = line.first(colon).toLower();
        if (headers.contains(name) || (name != "content-disposition" && name != "content-type"))
            return false;
        headers.insert(name, line.sliced(colon + 1).trimmed());
    }
    const auto disposition = QString::fromUtf8(headers.value("content-disposition"));
    const auto semicolon = disposition.indexOf(u';');
    if (semicolon < 0 || disposition.first(semicolon).trimmed().compare(u"form-data", Qt::CaseInsensitive) != 0)
        return false;
    const auto parameters = headerParameters(QStringView(disposition).sliced(semicolon));
    if (!parameters || parameters->size() != 2 || parameters->value(u"name"_s) != u"file" || parameters->value(u"filename"_s).isEmpty())
        return false;
    const auto mime = QString::fromLatin1(headers.value("content-type", "application/octet-stream"));
    static const QRegularExpression mediaPattern(uR"(\A[!#$%&'*+.^_`|~0-9a-z-]+/[!#$%&'*+.^_`|~0-9a-z-]+(?: *;.*)?\z)"_s,
                                                 QRegularExpression::CaseInsensitiveOption);
    if (!mediaPattern.match(mime).hasMatch())
        return false;
    part.filename = parameters->value(u"filename"_s);
    part.mediaType = mime;
    return true;
}

// Stages one request body into a temporary file with its SHA-256 digest, the form LibrarySource::StagedResource takes.
class UploadStaging
{
public:
    virtual ~UploadStaging() = default;
    // Takes the next body bytes. Returns false once the upload has failed.
    virtual bool append(QByteArrayView bytes) = 0;
    // Ends the upload. complete is false when the request ended before its body did.
    virtual Upload finish(bool complete) = 0;

protected:
    bool fail(Status status)
    {
        part.status = status;
        part.file = {};
        return false;
    }

    bool createFile()
    {
        part.file.file = std::make_shared<QTemporaryFile>(QDir::tempPath() + u"/faristol-api-upload-XXXXXX"_s);
        return part.file.file->open() || fail(Status::BackendUnavailable);
    }

    // Appends bytes to the file, which never grows past limit.
    bool store(QByteArrayView bytes, qint64 limit)
    {
        if (bytes.size() > limit - part.file.file->pos())
            return fail(Status::AttachmentTooLarge);
        if (part.file.file->write(bytes.data(), bytes.size()) != bytes.size())
            return fail(Status::BackendUnavailable);
        hash.addData(bytes);
        return true;
    }

    // Flushes the complete file and records its digest.
    void seal()
    {
        if (!part.file.file->flush())
            fail(Status::BackendUnavailable);
        else
            part.file.digest = hash.result();
    }

    Upload part;

private:
    QCryptographicHash hash{QCryptographicHash::Sha256};
};

class MultipartUpload final : public UploadStaging
{
public:
    MultipartUpload(QByteArrayView contentType, qint64 contentLength)
        : length(contentLength)
    {
        const auto type = QString::fromLatin1(contentType);
        const auto separator = type.indexOf(u';');
        if (separator < 0)
            return;
        const auto parameters = headerParameters(QStringView(type).sliced(separator));
        if (!parameters)
            return;
        const auto boundary = parameters->value(u"boundary"_s);
        static const QRegularExpression validBoundary(uR"(\A[0-9a-zA-Z'()+_,./:=? -]{1,70}\z)"_s);
        if (!validBoundary.match(boundary).hasMatch() || boundary.endsWith(u' '))
            return;
        const auto delimiter = QByteArray("--") + boundary.toLatin1();
        opening = delimiter + "\r\n";
        closing = "\r\n" + delimiter;
        if (length > fileLimit + partHeaderLimit + 4 + closing.size() + 4)
            part.status = Status::AttachmentTooLarge;
        else
            part.status = Status::Confirmed;
    }

    bool append(QByteArrayView bytes) override
    {
        if (part.status != Status::Confirmed)
            return false;
        pending.append(bytes.data(), bytes.size());
        if (!part.file.file) {
            const auto headerEnd = pending.indexOf("\r\n\r\n");
            if (headerEnd < 0 && pending.size() <= partHeaderLimit)
                return true;
            if (headerEnd < opening.size() || headerEnd > partHeaderLimit || !pending.startsWith(opening)
                || !parsePartHeaders(QByteArrayView(pending).sliced(opening.size(), headerEnd - opening.size()), part)) {
                return fail(Status::InvalidRequest);
            }
            // In a fixed-length, single-part request the longest valid closing suffix
            // is known as soon as the part headers arrive.
            if (length - (headerEnd + 4) - (closing.size() + 4) > fileLimit)
                return fail(Status::AttachmentTooLarge);
            if (!createFile())
                return false;
            pending.remove(0, headerEnd + 4);
        }
        if (ended)
            return validSuffix();

        qsizetype from = 0;
        for (auto found = pending.indexOf(closing); found >= 0; found = pending.indexOf(closing, from)) {
            const auto suffix = found + closing.size();
            if (pending.size() < suffix + 2)
                break;
            const auto marker = QByteArrayView(pending).sliced(suffix, 2);
            if (marker == "\r\n")
                return fail(Status::InvalidRequest);
            if (marker == "--") {
                if (!write(found))
                    return false;
                pending.remove(0, closing.size() + 2);
                ended = true;
                return validSuffix();
            }
            from = suffix;
        }
        // Keep only the longest possible boundary plus its two-byte marker.
        return write(qMax<qsizetype>(0, pending.size() - closing.size() - 1));
    }

    Upload finish(bool complete) override
    {
        if (part.status == Status::Confirmed) {
            if (!complete || !ended || (!pending.isEmpty() && pending != "\r\n"))
                fail(Status::InvalidRequest);
            else
                seal();
        }
        return std::move(part);
    }

private:
    bool validSuffix()
    {
        return pending.isEmpty() || pending == "\r" || pending == "\r\n" || fail(Status::InvalidRequest);
    }

    bool write(qsizetype count)
    {
        if (!store(QByteArrayView(pending).first(count), fileLimit))
            return false;
        pending.remove(0, count);
        return true;
    }

    const qint64 length;
    QByteArray opening;
    QByteArray closing;
    QByteArray pending;
    bool ended = false;
};

// A PUT body is the file itself. The consumed ticket gives the note, the file metadata and the size limit, so the
// file is created only after the ticket passed.
class RawUpload final : public UploadStaging
{
public:
    // contentLength is -1 for a chunked body.
    RawUpload(std::optional<FaristolAttachmentIngress::Ticket> ticket, bool framed, qint64 contentLength)
    {
        part.ticket = std::move(ticket);
        if (!part.ticket) {
            part.status = Status::AuthenticationRequired;
            return;
        }
        if (!framed) {
            part.lengthRequired = true;
            return;
        }
        limit = std::min(part.ticket->target.size, fileLimit);
        if (contentLength > limit) {
            part.status = Status::AttachmentTooLarge;
            return;
        }
        part.status = Status::Confirmed;
        createFile();
    }

    bool append(QByteArrayView bytes) override
    {
        return part.status == Status::Confirmed && store(bytes, limit);
    }

    Upload finish(bool complete) override
    {
        if (part.status == Status::Confirmed) {
            if (complete)
                seal();
            else
                fail(Status::InvalidRequest);
        }
        return std::move(part);
    }

private:
    qint64 limit = 0;
};

enum class Staging {
    None,
    Multipart,
    Raw
};

struct RequestHead {
    QByteArray wire;
    QByteArray uploadConnectionHeaders;
    QByteArray contentType;
    // The Faristol-Transfer-Ticket values of a raw upload.
    QByteArrayList tickets;
    qint64 length = 0;
    bool framed = false;
    bool chunked = false;
    Staging staging = Staging::None;
    bool expectContinue = false;
};

std::optional<qint64> unsignedNumber(QByteArrayView text, int base)
{
    if (text.isEmpty())
        return std::nullopt;
    for (const auto character : text) {
        const auto byte = uchar(character);
        if (!(byte >= '0' && byte <= '9') && !(base == 16 && ((byte >= 'a' && byte <= 'f') || (byte >= 'A' && byte <= 'F'))))
            return std::nullopt;
    }
    bool ok;
    const auto value = text.toLongLong(&ok, base);
    return ok ? std::optional(value) : std::nullopt;
}

std::optional<RequestHead> parseHead(QByteArrayView head)
{
    // Use the same decoded path that Qt's router uses. Only the POST collection and
    // the PUT transfer need staging. The collection's note ID and authorization
    // still belong to the route. The transfer's ticket is checked before staging.
    static const QRegularExpression collection(uR"(\A/v1/notes/[^/]+/attachments\z)"_s);
    static const QRegularExpression fieldName(uR"(\A[!#$%&'*+.^_`|~0-9A-Za-z-]+\z)"_s);
    const auto lines = head.toByteArray().split('\n');
    const auto first = lines.constFirst().trimmed();
    const auto methodEnd = first.indexOf(' ');
    const auto target = QByteArrayView(first).sliced(qMax<qsizetype>(0, methodEnd + 1)).trimmed();
    const auto targetEnd = target.indexOf(' ');
    const auto version = targetEnd < 0 ? QByteArrayView() : target.sliced(targetEnd + 1).trimmed();
    if (methodEnd <= 0 || targetEnd <= 0 || (version != "HTTP/1.1" && version != "HTTP/1.0"))
        return std::nullopt;

    RequestHead result;
    const auto path = QUrl::fromEncoded(target.first(targetEnd).toByteArray()).path();
    if (first.startsWith("POST ") && collection.match(path).hasMatch())
        result.staging = Staging::Multipart;
    else if (first.startsWith("PUT ") && path == u"/transfers/upload")
        result.staging = Staging::Raw;
    const bool upload = result.staging != Staging::None;
    const bool raw = result.staging == Staging::Raw;
    result.wire = first;
    // The adapter fronts an encrypted socket. Keep the HTTPS scheme in the Qt
    // request URL even though Qt parses the adapter's decrypted input.
    if (target.startsWith('/'))
        result.wire.insert(target.data() - first.constData(), "https://127.0.0.1");
    result.wire += "\r\n";

    bool hasLength = false;
    bool hasTransfer = false;
    for (auto line : std::span(lines).subspan(1)) {
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.isEmpty())
            break;
        const auto colon = line.indexOf(':');
        if (colon <= 0 || line.contains('\r') || line.contains('\0') || !fieldName.match(QString::fromLatin1(line.first(colon))).hasMatch())
            return std::nullopt;
        const auto field = line.first(colon).toLower();
        const auto value = QByteArrayView(line).sliced(colon + 1).trimmed();
        if (field == "content-length") {
            const auto length = unsignedNumber(value, 10);
            if (hasLength || hasTransfer || !length)
                return std::nullopt;
            result.length = *length;
            hasLength = true;
        } else if (field == "transfer-encoding") {
            if (hasTransfer || hasLength || value.compare("chunked", Qt::CaseInsensitive) != 0)
                return std::nullopt;
            result.chunked = true;
            hasTransfer = true;
        } else if (field == "content-type") {
            result.contentType = value.toByteArray();
        } else if (field == "expect") {
            result.expectContinue = value.compare("100-continue", Qt::CaseInsensitive) == 0;
        }
        const bool ticket = raw && QByteArrayView(field).compare(FaristolTransferTickets::header, Qt::CaseInsensitive) == 0;
        if (ticket)
            result.tickets.append(value.toByteArray());
        // The resulting Qt request has no HTTP body. Keep its original headers
        // for authentication and mutation preconditions. The ingress consumes a
        // transfer ticket itself, so Qt never sees its value.
        if (upload && field == "connection")
            result.uploadConnectionHeaders += line + "\r\n";
        else if (!upload || (field != "content-length" && field != "transfer-encoding" && field != "expect" && !ticket))
            result.wire += line + "\r\n";
    }
    result.framed = hasLength || hasTransfer;
    return result;
}
}

class FaristolAttachmentSocket final : public QSslSocket
{
public:
    FaristolAttachmentSocket(QSslSocket *connection, FaristolAttachmentIngress::TicketCheck uploadTickets, QObject *parent)
        : QSslSocket(parent)
        , tls(connection)
        , uploadTickets(std::move(uploadTickets))
    {
        tls->setParent(this);
        tls->setReadBufferSize(blockSize);
        setPeerAddress(tls->peerAddress());
        setPeerPort(tls->peerPort());
        setLocalAddress(tls->localAddress());
        setLocalPort(tls->localPort());
        setSslConfiguration(tls->sslConfiguration());
        setSocketState(ConnectedState);
        QIODevice::open(QIODevice::ReadWrite | QIODevice::Unbuffered);

        connect(tls, &QIODevice::readyRead, this, &FaristolAttachmentSocket::scheduleRead);
        connect(tls, &QIODevice::bytesWritten, this, &QIODevice::bytesWritten);
        connect(tls, &QSslSocket::encryptedBytesWritten, this, &QSslSocket::encryptedBytesWritten);
        connect(tls, &QAbstractSocket::disconnected, this, [this] {
            setSocketState(UnconnectedState);
            Q_EMIT disconnected();
        });
        scheduleRead();
    }

    Upload takeUpload()
    {
        return std::exchange(upload, {});
    }

    qint64 bytesAvailable() const override
    {
        return output.size() - outputOffset + QIODevice::bytesAvailable();
    }

    qint64 bytesToWrite() const override
    {
        return tls->bytesToWrite() + tls->encryptedBytesToWrite();
    }

    void disconnectFromHost() override
    {
        // Qt closes the HTTP connection after writing a refusal. Leave TLS
        // open until the bounded drain reaches its byte or time limit.
        if (!drainingRejection)
            tls->disconnectFromHost();
    }

    void close() override
    {
        tls->abort();
        QIODevice::close();
    }

protected:
    qint64 readData(char *data, qint64 length) override
    {
        const auto count = qMin(length, output.size() - outputOffset);
        if (count == 0)
            return 0;
        std::memcpy(data, output.constData() + outputOffset, count);
        outputOffset += count;
        if (outputOffset == output.size()) {
            output.clear();
            outputOffset = 0;
            closeAfterResponse = stopParsing;
            scheduleRead();
        }
        return count;
    }

    qint64 writeData(const char *data, qint64 length) override
    {
        const auto written = tls->write(data, length);
        if (closeAfterResponse && !drainingRejection) {
            // Some clients keep writing the body before reading the response.
            // Keep reading and discarding while the error response is in flight.
            drainingRejection = true;
            QTimer::singleShot(rejectedBodyTimeout, tls, &QSslSocket::disconnectFromHost);
            scheduleRead();
        }
        return written;
    }

private:
    enum class State {
        Head,
        Body,
        ChunkSize,
        ChunkData,
        ChunkEnd,
        Trailers
    };

    void scheduleRead()
    {
        if (readScheduled || !output.isEmpty() || (stopParsing && !drainingRejection))
            return;
        readScheduled = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                readScheduled = false;
                receive();
            },
            Qt::QueuedConnection);
    }

    void receive()
    {
        if (!output.isEmpty() || tls->state() != ConnectedState)
            return;
        if (stopParsing) {
            if (drainingRejection)
                discardRejectedBody();
            return;
        }
        const auto received = tls->read(blockSize);
        input += received;
        while (output.isEmpty() && !stopParsing && advance()) { }
        // During staging, each successful TLS read also refreshes Qt's connection
        // idle timer. Qt sees the sanitized request only once the upload settles.
        if (!output.isEmpty() || (staging && !received.isEmpty()))
            Q_EMIT readyRead();
        if (tls->bytesAvailable())
            scheduleRead();
    }

    bool readHead()
    {
        const auto end = input.indexOf("\r\n\r\n");
        if (end < 0)
            return input.size() > headerLimit ? rejectFraming() : false;
        if (end > headerLimit)
            return rejectFraming();
        auto head = parseHead(QByteArrayView(input).first(end + 2));
        if (!head)
            return rejectFraming();

        upload = {};
        input.remove(0, end + 4);
        remaining = head->length;
        stage = head->chunked ? State::ChunkSize : State::Body;
        chunkedPrefix.clear();
        if (head->staging == Staging::None) {
            output = head->wire + "\r\n";
            return true;
        }

        uploadHead = head->wire;
        uploadConnectionHeaders = head->uploadConnectionHeaders;
        const auto length = head->chunked ? -1 : head->length;
        if (head->staging == Staging::Multipart)
            staging = std::make_unique<MultipartUpload>(head->contentType, length);
        else
            staging = std::make_unique<RawUpload>(consumeTicket(head->tickets), head->framed, length);
        if (!staging->append({})) {
            finishUpload(false);
            return false;
        }
        // A refused upload gets its final response instead of 100 Continue.
        if ((remaining || head->chunked) && head->expectContinue)
            tls->write("HTTP/1.1 100 Continue\r\n\r\n");
        return true;
    }

    // Each presentation uses a ticket up. A request with more than one ticket gets none.
    std::optional<FaristolAttachmentIngress::Ticket> consumeTicket(const QByteArrayList &values) const
    {
        return values.size() == 1 && uploadTickets ? uploadTickets(values.constFirst()) : std::nullopt;
    }

    bool readBody(bool chunk)
    {
        const auto count = qMin(remaining, qint64(input.size()));
        if (count) {
            const auto bytes = QByteArrayView(input).first(count);
            if (staging) {
                if (!staging->append(bytes)) {
                    finishUpload(false);
                    return false;
                }
            } else {
                output = bytes.toByteArray();
            }
            input.remove(0, count);
            remaining -= count;
        }
        if (remaining)
            return false;
        if (chunk) {
            stage = State::ChunkEnd;
        } else {
            completeRequest();
        }
        return true;
    }

    bool readChunkSize()
    {
        const auto end = input.indexOf("\r\n");
        if (end < 0)
            return input.size() > headerLimit ? rejectFraming() : false;
        if (end > headerLimit)
            return rejectFraming();
        const auto line = QByteArrayView(input).first(end);
        const auto extension = line.indexOf(';');
        const auto size = unsignedNumber(extension < 0 ? line : line.first(extension), 16);
        if (!size)
            return rejectFraming();
        remaining = *size;
        if (!staging)
            chunkedPrefix += input.first(end + 2);
        input.remove(0, end + 2);
        stage = remaining ? State::ChunkData : State::Trailers;
        if (!staging && remaining)
            output = std::exchange(chunkedPrefix, {});
        return true;
    }

    bool readChunkEnd()
    {
        if (input.size() < 2)
            return false;
        if (!input.startsWith("\r\n"))
            return rejectFraming();
        input.remove(0, 2);
        chunkedPrefix = staging ? QByteArray() : QByteArray("\r\n");
        stage = State::ChunkSize;
        return true;
    }

    bool readTrailers()
    {
        const auto end = input.indexOf("\r\n\r\n");
        if (end < 0 && !input.startsWith("\r\n"))
            return input.size() > headerLimit ? rejectFraming() : false;
        const auto length = input.startsWith("\r\n") ? 2 : end + 4;
        if (length > headerLimit)
            return rejectFraming();
        input.remove(0, length);
        if (!staging)
            output = std::exchange(chunkedPrefix, {}) + "\r\n";
        completeRequest();
        return true;
    }

    bool advance()
    {
        switch (stage) {
        case State::Head:
            return readHead();
        case State::Body:
            return readBody(false);
        case State::ChunkSize:
            return readChunkSize();
        case State::ChunkData:
            return readBody(true);
        case State::ChunkEnd:
            return readChunkEnd();
        case State::Trailers:
            return readTrailers();
        }
        Q_UNREACHABLE();
    }

    void completeRequest()
    {
        stage = State::Head;
        if (staging)
            finishUpload(true);
    }

    void finishUpload(bool complete)
    {
        upload = staging->finish(complete);
        staging.reset();
        stopParsing = !complete;
        output = std::exchange(uploadHead, {});
        upload.closeConnection = stopParsing;
        if (stopParsing) {
            // Qt 6.11+ generates the response's Connection header from the request.
            output += "Connection: close\r\n";
            // Allow one upload's worth of excess data through in bounded reads,
            // without staging it or interpreting it as another request.
            discardRemaining = stage == State::Body ? std::clamp<qint64>(remaining - input.size(), 0, rejectedBodyLimit) : rejectedBodyLimit;
            input.clear();
        } else {
            output += uploadConnectionHeaders;
        }
        uploadConnectionHeaders.clear();
        output += "\r\n";
    }

    void discardRejectedBody()
    {
        if (discardRemaining == 0) {
            tls->disconnectFromHost();
            return;
        }
        // Reading also schedules decryption of pending ciphertext when the
        // plaintext buffer is empty.
        std::array<char, blockSize> discardedBytes;
        const auto discarded = tls->read(discardedBytes.data(), qMin<qint64>(blockSize, discardRemaining));
        if (discarded > 0)
            discardRemaining -= discarded;
        if (discarded < 0 || discardRemaining == 0)
            tls->disconnectFromHost();
        else if (discarded > 0 && tls->bytesAvailable())
            scheduleRead();
    }

    bool rejectFraming()
    {
        stopParsing = true;
        tls->disconnectFromHost();
        return false;
    }

    QSslSocket *const tls;
    const FaristolAttachmentIngress::TicketCheck uploadTickets;
    State stage = State::Head;
    QByteArray input;
    QByteArray output;
    QByteArray uploadHead;
    QByteArray uploadConnectionHeaders;
    QByteArray chunkedPrefix;
    qsizetype outputOffset = 0;
    qint64 remaining = 0;
    qint64 discardRemaining = 0;
    std::unique_ptr<UploadStaging> staging;
    Upload upload;
    bool readScheduled = false;
    bool stopParsing = false;
    bool closeAfterResponse = false;
    bool drainingRejection = false;
};

QTcpSocket *FaristolAttachmentIngress::nextPendingConnection()
{
    auto *connection = qobject_cast<QSslSocket *>(QSslServer::nextPendingConnection());
    if (!connection)
        return nullptr;
    auto *socket = new FaristolAttachmentSocket(connection, uploadTickets, this);
    const auto peer = std::pair(socket->peerAddress(), socket->peerPort());
    connections.insert(peer, socket);
    connect(socket, &QObject::destroyed, this, [this, peer, socket] {
        if (connections.value(peer) == socket)
            connections.remove(peer);
    });
    return socket;
}

void FaristolAttachmentIngress::setUploadTickets(TicketCheck check)
{
    uploadTickets = std::move(check);
}

FaristolAttachmentIngress::Upload FaristolAttachmentIngress::takeUpload(const QHostAddress &address, quint16 port)
{
    auto *socket = connections.value({address, port});
    return socket ? socket->takeUpload() : Upload{};
}
