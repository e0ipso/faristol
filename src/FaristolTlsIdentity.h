#pragma once

#include <QString>

class QHostAddress;
class QSslConfiguration;
struct FaristolServerPaths;

// Reuse the stored identity or issue a certificate for this address. An
// explicitly supplied configuration is validated in place and never written to
// storage.
QString configureFaristolTls(const QHostAddress &address, const FaristolServerPaths &paths, QSslConfiguration &tls);
