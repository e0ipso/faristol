#include "AboutInfo.h"
#include <QFile>
#include <QVariantMap>
#include <openssl/crypto.h>

using namespace Qt::StringLiterals;

namespace
{
QString readLicense()
{
    QFile file(u":/faristol/LICENSE"_s);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.readAll());
}

QVariantMap library(const QString &name, const QString &version, const QString &license)
{
    return {{u"name"_s, name}, {u"version"_s, version}, {u"license"_s, license}};
}
} // namespace

AboutInfo::AboutInfo(QObject *parent)
    : QObject(parent)
    , m_licenseText(readLicense())
    , m_libraries({
          library(u"Qt"_s, QString::fromLatin1(qVersion()), u"LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only"_s),
          library(u"Kirigami"_s, QStringLiteral(FARISTOL_KIRIGAMI_VERSION), u"LGPL-2.0-or-later"_s),
          library(u"KSyntaxHighlighting"_s, QStringLiteral(FARISTOL_SYNTAXHIGHLIGHTING_VERSION), u"MIT"_s),
          library(u"Kirigami Addons"_s, QStringLiteral(FARISTOL_KIRIGAMI_ADDONS_VERSION), u"LGPL-2.0-or-later"_s),
          library(u"OpenSSL"_s, QString::fromLatin1(OpenSSL_version(OPENSSL_VERSION_STRING)), u"Apache-2.0"_s),
          // Pandoc is a separate program found at run time, so its version is not known here.
          library(u"Pandoc"_s, QString(), u"GPL-2.0-or-later"_s),
      })
{
}

QString AboutInfo::licenseText() const
{
    return m_licenseText;
}

QVariantList AboutInfo::libraries() const
{
    return m_libraries;
}
