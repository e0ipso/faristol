#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QHash>
#include <QHttpHeaders>
#include <cctype>
#include <openssl/rand.h>
#include <optional>

namespace FaristolOAuth
{
inline QByteArray randomHex(int size)
{
    QByteArray bytes(size, Qt::Uninitialized);
    return RAND_bytes(reinterpret_cast<unsigned char *>(bytes.data()), size) == 1 ? bytes.toHex() : QByteArray();
}

inline QByteArray digest(QByteArrayView secret)
{
    return QCryptographicHash::hash(secret, QCryptographicHash::Sha256);
}

inline QByteArray credential(const QHttpHeaders &headers, QByteArrayView scheme, qsizetype maxSize)
{
    const auto values = headers.values(QHttpHeaders::WellKnownHeader::Authorization);
    if (values.size() != 1)
        return {};
    const auto &value = values.constFirst();
    if (value.size() <= scheme.size() || value.size() > scheme.size() + maxSize
        || QByteArrayView(value).first(scheme.size()).compare(scheme, Qt::CaseInsensitive) != 0)
        return {};
    return value.sliced(scheme.size()).trimmed();
}

inline std::optional<QByteArray> decodeFormValue(QByteArray value)
{
    for (qsizetype i = 0; i < value.size(); ++i) {
        if (value.at(i) != '%')
            continue;
        if (i + 2 >= value.size() || !std::isxdigit(static_cast<unsigned char>(value.at(i + 1))) || !std::isxdigit(static_cast<unsigned char>(value.at(i + 2))))
            return std::nullopt;
        i += 2;
    }
    return QByteArray::fromPercentEncoding(value.replace('+', ' '));
}

using Parameters = QHash<QByteArray, QByteArray>;

inline std::optional<Parameters> formParameters(const QByteArray &encoded)
{
    Parameters params;
    for (const auto &part : encoded.split('&')) {
        const auto sep = part.indexOf('=');
        if (sep < 1)
            return std::nullopt;
        const auto name = decodeFormValue(part.first(sep));
        const auto value = decodeFormValue(part.sliced(sep + 1));
        if (!name || !value || params.contains(*name))
            return std::nullopt;
        params.insert(*name, *value);
    }
    return params;
}
}
