#pragma once

#include <QString>

class QHostAddress;
class QSslConfiguration;
struct FolioServerPaths;

// Reuse the stored identity or issue a certificate for this address. An
// explicitly supplied configuration is validated in place and never written to
// storage.
QString configureFolioTls(const QHostAddress &address, const FolioServerPaths &paths, QSslConfiguration &tls);
