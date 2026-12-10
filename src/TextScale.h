#pragma once
#include <QByteArray>
#include <QFont>
#include <QHash>
#include <QObject>
#include <QtQml/qqmlregistration.h>

class QEvent;

// The text size that Configure Faristol sets (issue #71), as a factor on the desktop fonts.
//
// While the factor is not 1 it scales the application font and the per-class application fonts.
// The KDE desktop style draws the text of buttons, tool buttons, drop-down lists and menus with
// those fonts, not with the window font, and the Kirigami theme reports the application font as its
// default font. Kirigami's grid unit does not follow the application font, so spacing and icons
// keep their size. At factor 1 the fonts are the desktop fonts again.
//
// Faristol sets the window font from desktopFont, the unscaled application font, because the
// Kirigami default font can already include the factor.
class TextScale : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(qreal factor READ factor WRITE setFactor NOTIFY factorChanged)
    Q_PROPERTY(QFont desktopFont READ desktopFont NOTIFY desktopFontChanged)

public:
    explicit TextScale(QObject *parent = nullptr);
    ~TextScale() override;

    qreal factor() const;
    // Sets the factor. A factor that is not positive is ignored. The application fonts change
    // before factorChanged(), so the window font and the style's fonts change together.
    void setFactor(qreal factor);

    // The application font without the factor.
    QFont desktopFont() const;

    // A copy of font at factor times its size. It keeps the font's unit, points or pixels, and
    // everything else, including a system font that its family name cannot select again.
    Q_INVOKABLE QFont scaled(const QFont &font, qreal factor) const;

    // The per-class font names that the KDE desktop style draws text with.
    static const QList<QByteArray> &styledClasses();

Q_SIGNALS:
    void factorChanged();
    void desktopFontChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // Saves the application fonts as the desktop fonts.
    void captureDesktopFonts();
    // Sets the application fonts to the desktop fonts at the factor.
    void applyFonts();

    qreal m_factor = 1;
    // Whether the desktop fonts are saved. They are from the first factor that is not 1.
    bool m_captured = false;
    QFont m_desktopFont;
    QHash<QByteArray, QFont> m_desktopClassFonts;
};
