#pragma once
#include <QObject>
#include <QString>
#include <QVariantList>

// Version and license data for the About Faristol page. QML reads it through the `aboutInfo`
// context property. The values are fixed when the object is built.
class AboutInfo : public QObject
{
    Q_OBJECT
    // The full GPL-3.0 text from the repository LICENSE file.
    Q_PROPERTY(QString licenseText READ licenseText CONSTANT)
    // The libraries in use, in display order. Each item is a map with the keys `name`, `version`
    // and `license` (an SPDX expression). `version` is empty when it is not known.
    Q_PROPERTY(QVariantList libraries READ libraries CONSTANT)

public:
    explicit AboutInfo(QObject *parent = nullptr);

    QString licenseText() const;
    QVariantList libraries() const;

private:
    QString m_licenseText;
    QVariantList m_libraries;
};
