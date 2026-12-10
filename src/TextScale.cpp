#include "TextScale.h"
#include <QApplication>
#include <QEvent>
#include <QtMath>

namespace
{
bool isOne(qreal factor)
{
    return qFuzzyCompare(factor, 1.0);
}

// The application, when it has per-class fonts. A QGuiApplication, as in the editor tests, has none.
QApplication *widgetApplication()
{
    return qobject_cast<QApplication *>(QCoreApplication::instance());
}
}

TextScale::TextScale(QObject *parent)
    : QObject(parent)
{
    // Until the text size first changes, the desktop font is the live application font.
    QCoreApplication::instance()->installEventFilter(this);
}

TextScale::~TextScale()
{
    // Give the desktop fonts back, so a scale does not outlive the window that set it.
    setFactor(1);
}

qreal TextScale::factor() const
{
    return m_factor;
}

void TextScale::setFactor(qreal factor)
{
    if (factor <= 0 || qFuzzyCompare(factor, m_factor))
        return;
    if (!m_captured)
        captureDesktopFonts();
    m_factor = factor;
    applyFonts();
    Q_EMIT factorChanged();
}

QFont TextScale::desktopFont() const
{
    return m_captured ? m_desktopFont : QGuiApplication::font();
}

QFont TextScale::scaled(const QFont &font, qreal factor) const
{
    if (isOne(factor) || factor <= 0)
        return font;
    QFont copy(font);
    if (font.pointSizeF() > 0)
        copy.setPointSizeF(font.pointSizeF() * factor);
    else if (font.pixelSize() > 0)
        copy.setPixelSize(qMax(1, qRound(font.pixelSize() * factor)));
    return copy;
}

const QList<QByteArray> &TextScale::styledClasses()
{
    // The classes that the KDE desktop style's StyleItem draws text for, and its size hint fonts.
    static const QList<QByteArray> classes{
        QByteArrayLiteral("QPushButton"),
        QByteArrayLiteral("QToolButton"),
        QByteArrayLiteral("QComboBox"),
        QByteArrayLiteral("QComboMenuItem"),
        QByteArrayLiteral("QCheckBox"),
        QByteArrayLiteral("QRadioButton"),
        QByteArrayLiteral("QTabButton"),
        QByteArrayLiteral("QTabBar"),
        QByteArrayLiteral("QTextEdit"),
        QByteArrayLiteral("QGroupBox"),
        QByteArrayLiteral("QHeaderView"),
        QByteArrayLiteral("QAbstractItemView"),
        QByteArrayLiteral("QMenu"),
        QByteArrayLiteral("QMenuBar"),
        QByteArrayLiteral("QMiniFont"),
        QByteArrayLiteral("QSmallFont"),
    };
    return classes;
}

bool TextScale::eventFilter(QObject *watched, QEvent *event)
{
    // Once the fonts are saved, the application font is the one set here: Qt keeps an application
    // font that was set, so later desktop font changes apply after a restart.
    if (watched == QCoreApplication::instance() && event->type() == QEvent::ApplicationFontChange && !m_captured)
        Q_EMIT desktopFontChanged();
    return QObject::eventFilter(watched, event);
}

void TextScale::captureDesktopFonts()
{
    m_desktopFont = QGuiApplication::font();
    if (widgetApplication()) {
        for (const QByteArray &name : styledClasses())
            m_desktopClassFonts.insert(name, QApplication::font(name.constData()));
    }
    m_captured = true;
}

void TextScale::applyFonts()
{
    if (!widgetApplication()) {
        QGuiApplication::setFont(scaled(m_desktopFont, m_factor));
        return;
    }
    // A new application font clears the per-class fonts, so they are set after it.
    QApplication::setFont(scaled(m_desktopFont, m_factor));
    for (auto it = m_desktopClassFonts.cbegin(); it != m_desktopClassFonts.cend(); ++it)
        QApplication::setFont(scaled(it.value(), m_factor), it.key().constData());
}
