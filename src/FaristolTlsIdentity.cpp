#include "FaristolTlsIdentity.h"
#include "FaristolServer.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <openssl/pem.h>
#include <openssl/x509v3.h>
#include <unistd.h>

namespace
{
template<typename T, auto Free>
using OpenSslPtr = std::unique_ptr<T, decltype(Free)>;
using Bio = OpenSslPtr<BIO, BIO_free>;
using Key = OpenSslPtr<EVP_PKEY, EVP_PKEY_free>;
using Certificate = OpenSslPtr<X509, X509_free>;
using CertificateName = OpenSslPtr<X509_NAME, X509_NAME_free>;

constexpr auto privateFile = QFile::ReadOwner | QFile::WriteOwner;
constexpr auto privateDirectory = privateFile | QFile::ExeOwner;
constexpr auto sharedPermissions = QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;
constexpr auto maxPemSize = 64 * 1024;

struct FaristolTlsIdentity {
    Q_DECLARE_TR_FUNCTIONS(FaristolTlsIdentity)
};

QByteArray addressWithoutScope(QHostAddress address)
{
    address.setScopeId({});
    return address.toString().toLatin1();
}

Key readKey(const QByteArray &pem)
{
    const Bio bio(BIO_new_mem_buf(pem.constData(), pem.size()), BIO_free);
    // Faristol stores an unencrypted key in a private file. Never prompt for a
    // passphrase.
    const auto rejectPassword = [](char *, int, int, void *) {
        return 0;
    };
    return Key(bio ? PEM_read_bio_PrivateKey(bio.get(), nullptr, rejectPassword, nullptr) : nullptr, EVP_PKEY_free);
}

Certificate readCertificate(const QSslCertificate &certificate)
{
    const auto der = certificate.toDer();
    const auto *bytes = reinterpret_cast<const unsigned char *>(der.constData());
    return Certificate(d2i_X509(nullptr, &bytes, der.size()), X509_free);
}

bool validNow(const QSslCertificate &certificate)
{
    const auto now = QDateTime::currentDateTimeUtc();
    return certificate.effectiveDate().isValid() && certificate.effectiveDate() <= now && certificate.expiryDate() > now;
}

bool coversAddress(X509 *certificate, const QHostAddress &address)
{
    return X509_check_ip_asc(certificate, addressWithoutScope(address).constData(), 0) == 1;
}

bool addExtension(X509 *certificate, int nid, const char *value)
{
    const OpenSslPtr<X509_EXTENSION, X509_EXTENSION_free> ext(X509V3_EXT_conf_nid(nullptr, nullptr, nid, value), X509_EXTENSION_free);
    return ext && X509_add_ext(certificate, ext.get(), -1) == 1;
}

QByteArray bioBytes(BIO *bio)
{
    char *bytes = nullptr;
    const auto size = BIO_get_mem_data(bio, &bytes);
    return QByteArray(bytes, size);
}

QByteArray issueCertificate(EVP_PKEY *key, const QHostAddress &address)
{
    const Certificate certificate(X509_new(), X509_free);
    const CertificateName subject(X509_NAME_new(), X509_NAME_free);
    if (!certificate || !subject)
        return {};

    auto *cert = certificate.get();
    const auto ip = addressWithoutScope(address);
    const QByteArray san = QByteArray("IP:") + ip;
    const QByteArray name = QByteArray("Faristol ") + ip;
    const auto serial = QRandomGenerator::system()->generate64() | quint64(1);
    constexpr long fiveYears = 5L * 365 * 24 * 60 * 60;
    if (X509_set_version(cert, 2) != 1 || ASN1_INTEGER_set_uint64(X509_get_serialNumber(cert), serial) != 1 || !X509_gmtime_adj(X509_getm_notBefore(cert), -300)
        || !X509_gmtime_adj(X509_getm_notAfter(cert), fiveYears)
        || X509_NAME_add_entry_by_txt(subject.get(), "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char *>(name.constData()), name.size(), -1, 0) != 1
        || X509_set_subject_name(cert, subject.get()) != 1 || X509_set_issuer_name(cert, subject.get()) != 1 || X509_set_pubkey(cert, key) != 1
        || !addExtension(cert, NID_subject_alt_name, san.constData()) || !addExtension(cert, NID_basic_constraints, "critical,CA:FALSE")
        || !addExtension(cert, NID_key_usage, "critical,digitalSignature") || !addExtension(cert, NID_ext_key_usage, "serverAuth")
        || X509_sign(cert, key, EVP_sha256()) <= 0) {
        return {};
    }

    const Bio bio(BIO_new(BIO_s_mem()), BIO_free);
    return bio && PEM_write_bio_X509(bio.get(), cert) == 1 ? bioBytes(bio.get()) : QByteArray();
}

bool isPrivate(const QFileInfo &info)
{
    return !info.isSymLink() && info.ownerId() == geteuid() && !(info.permissions() & sharedPermissions);
}

QByteArray readPem(const QFileInfo &info)
{
    QFile file(info.absoluteFilePath());
    if (!info.isFile() || !file.open(QIODevice::ReadOnly))
        return {};
    const auto pem = file.read(maxPemSize + 1);
    return pem.size() <= maxPemSize && file.error() == QFile::NoError ? pem : QByteArray();
}

bool savePem(const QString &path, const QByteArray &pem)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(privateFile) && file.write(pem) == pem.size() && file.commit();
}

QString loadStoredIdentity(const QHostAddress &address, const FaristolServerPaths &paths, QSslConfiguration &tls)
{
    const QFileInfo keyFile(paths.privateKey);
    const QFileInfo certificateFile(paths.certificate);
    const auto folder = keyFile.absolutePath();
    if (!keyFile.isAbsolute() || !certificateFile.isAbsolute() || certificateFile.absolutePath() != folder
        || certificateFile.absoluteFilePath() == keyFile.absoluteFilePath()) {
        return FaristolTlsIdentity::tr(
            "Set separate certificate and private key paths in the same "
            "private HTTPS identity directory.");
    }

    if (!QDir().mkpath(folder, privateDirectory) || !isPrivate(QFileInfo(folder))) {
        return FaristolTlsIdentity::tr(
                   "Cannot use the HTTPS identity directory at %1. Give your "
                   "account exclusive access to this directory.")
            .arg(folder);
    }
    QLockFile lock(keyFile.absoluteFilePath() + QStringLiteral(".lock"));
    if (!lock.tryLock()) {
        return FaristolTlsIdentity::tr(
                   "Cannot lock the HTTPS identity directory at %1. Close other "
                   "Faristol instances and check that the directory is writable.")
            .arg(folder);
    }

    const auto invalid = FaristolTlsIdentity::tr(
                             "The HTTPS identity at %1 is unusable. Restore a valid "
                             "certificate and its private key, or move both files out of this "
                             "directory and start the API server again.")
                             .arg(folder);
    auto certificate = QSslCertificate();
    Key key(nullptr, EVP_PKEY_free);
    QByteArray keyPem;
    if (keyFile.exists() || keyFile.isSymLink()) {
        if (!isPrivate(keyFile)) {
            return FaristolTlsIdentity::tr(
                       "Cannot use the HTTPS private key at %1. Use a regular "
                       "file owned by your account with permissions 0600.")
                .arg(paths.privateKey);
        }
        keyPem = readPem(keyFile);
        key = readKey(keyPem);
        if (!key)
            return invalid;
    }
    if (certificateFile.exists() || certificateFile.isSymLink()) {
        if (!key || certificateFile.isSymLink())
            return invalid;
        certificate = QSslCertificate(readPem(certificateFile));
        const auto x509 = readCertificate(certificate);
        if (!x509 || !validNow(certificate) || X509_check_private_key(x509.get(), key.get()) != 1
            || X509_check_purpose(x509.get(), X509_PURPOSE_SSL_SERVER, 0) != 1 || X509_verify(x509.get(), key.get()) != 1)
            return invalid;
        if (!coversAddress(x509.get(), address))
            certificate = QSslCertificate();
    }

    if (!key) {
        key.reset(EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "prime256v1"));
        const Bio bio(BIO_new(BIO_s_mem()), BIO_free);
        if (!key || !bio || PEM_write_bio_PrivateKey(bio.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr) != 1) {
            return FaristolTlsIdentity::tr(
                "Could not generate the HTTPS private key. Check your "
                "OpenSSL installation.");
        }
        keyPem = bioBytes(bio.get());
        if (!savePem(paths.privateKey, keyPem))
            return FaristolTlsIdentity::tr(
                       "Could not save the HTTPS private key at %1. Check that "
                       "the identity directory is writable.")
                .arg(paths.privateKey);
    }

    const auto keyType = EVP_PKEY_base_id(key.get()) == EVP_PKEY_EC ? QSsl::Ec : QSsl::Rsa;
    const QSslKey privateKey(keyPem, keyType);
    if (privateKey.isNull())
        return invalid;

    if (certificate.isNull()) {
        const auto pem = issueCertificate(key.get(), address);
        certificate = QSslCertificate(pem);
        if (certificate.isNull())
            return FaristolTlsIdentity::tr(
                       "Could not issue an HTTPS certificate for %1. Check your "
                       "OpenSSL installation.")
                .arg(address.toString());
        if (!savePem(paths.certificate, pem))
            return FaristolTlsIdentity::tr(
                       "Could not save the HTTPS certificate at %1. Check that "
                       "the identity directory is writable.")
                .arg(paths.certificate);
    }

    tls = QSslConfiguration::defaultConfiguration();
    tls.setPeerVerifyMode(QSslSocket::VerifyNone);
    tls.setLocalCertificate(certificate);
    tls.setPrivateKey(privateKey);
    return {};
}
} // namespace

QString configureFaristolTls(const QHostAddress &address, const FaristolServerPaths &paths, QSslConfiguration &tls)
{
    if (tls.localCertificate().isNull() && tls.privateKey().isNull())
        return loadStoredIdentity(address, paths, tls);

    const auto certificate = readCertificate(tls.localCertificate());
    const auto key = readKey(tls.privateKey().toPem());
    if (!certificate || !key || !validNow(tls.localCertificate()) || X509_check_private_key(certificate.get(), key.get()) != 1
        || !coversAddress(certificate.get(), address)) {
        return FaristolTlsIdentity::tr(
                   "Provide a valid HTTPS certificate for %1 and its matching "
                   "private key.")
            .arg(address.toString());
    }
    return {};
}
