#include "TextScale.h"
#include <QApplication>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

// The text size factor on the application fonts (issue #71). The KDE desktop style draws button,
// list and menu text with these fonts, so they must scale with the window font and come back
// unchanged at Normal.
class TextScaleTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void scalesApplicationFontsAndRestoresThem();
    void restoresFontsWhenDestroyed();
    void desktopFontFollowsTheDesktopUntilScaled();
    void scaledKeepsTheFontAndItsUnit();

private:
    QFont m_appFont;
    QFont m_menuFont;
};

void TextScaleTest::init()
{
    m_appFont = QFont(u"DejaVu Sans"_s);
    m_appFont.setPointSizeF(10);
    m_menuFont = QFont(u"DejaVu Serif"_s);
    m_menuFont.setPointSizeF(8);
    // A new application font clears the per-class fonts, so the desktop's menu font comes after.
    QApplication::setFont(m_appFont);
    QApplication::setFont(m_menuFont, "QMenu");
}

void TextScaleTest::scalesApplicationFontsAndRestoresThem()
{
    TextScale scale;
    QSignalSpy changed(&scale, &TextScale::factorChanged);

    scale.setFactor(1.3);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(scale.factor(), 1.3);
    QCOMPARE(QApplication::font().pointSizeF(), 13.0);
    QCOMPARE(QApplication::font().family(), m_appFont.family());
    // A class with a desktop font of its own scales from it; one without follows the application.
    QCOMPARE(QApplication::font("QMenu").pointSizeF(), 10.4);
    QCOMPARE(QApplication::font("QMenu").family(), m_menuFont.family());
    QCOMPARE(QApplication::font("QPushButton").pointSizeF(), 13.0);
    QCOMPARE(QApplication::font("QToolButton").pointSizeF(), 13.0);
    QCOMPARE(scale.desktopFont(), m_appFont);

    scale.setFactor(0.8);
    QCOMPARE(QApplication::font().pointSizeF(), 8.0);
    QCOMPARE(QApplication::font("QMenu").pointSizeF(), 6.4);

    scale.setFactor(1);
    QCOMPARE(changed.count(), 3);
    QCOMPARE(QApplication::font(), m_appFont);
    QCOMPARE(QApplication::font("QMenu"), m_menuFont);
    QCOMPARE(QApplication::font("QPushButton"), m_appFont);

    // A factor that is not positive is ignored.
    scale.setFactor(0);
    QCOMPARE(scale.factor(), 1.0);
    QCOMPARE(changed.count(), 3);
}

void TextScaleTest::restoresFontsWhenDestroyed()
{
    {
        TextScale scale;
        scale.setFactor(1.15);
        QCOMPARE(QApplication::font().pointSizeF(), 11.5);
    }
    QCOMPARE(QApplication::font(), m_appFont);
    QCOMPARE(QApplication::font("QMenu"), m_menuFont);
}

void TextScaleTest::desktopFontFollowsTheDesktopUntilScaled()
{
    TextScale scale;
    QSignalSpy desktopChanged(&scale, &TextScale::desktopFontChanged);
    QFont desktop(u"DejaVu Sans"_s);
    desktop.setPointSizeF(11);
    QApplication::setFont(desktop);
    QTRY_VERIFY(desktopChanged.count() >= 1);
    QCOMPARE(scale.desktopFont(), desktop);

    // Once scaled, the application font is the scaled one and the desktop font stays.
    scale.setFactor(1.3);
    QCOMPARE(scale.desktopFont(), desktop);
    QCOMPARE(QApplication::font().pointSizeF(), 14.3);
}

void TextScaleTest::scaledKeepsTheFontAndItsUnit()
{
    const TextScale scale;
    QFont points(u"DejaVu Sans"_s);
    points.setPointSizeF(9);
    points.setBold(true);
    points.setItalic(true);
    const QFont bigger = scale.scaled(points, 1.3);
    QCOMPARE(bigger.pointSizeF(), 11.7);
    QCOMPARE(bigger.family(), points.family());
    QVERIFY(bigger.bold());
    QVERIFY(bigger.italic());

    QFont pixels(u"DejaVu Sans"_s);
    pixels.setPixelSize(20);
    const QFont biggerPixels = scale.scaled(pixels, 1.3);
    QCOMPARE(biggerPixels.pixelSize(), 26);
    QCOMPARE(biggerPixels.pointSizeF(), -1.0);
    QCOMPARE(scale.scaled(pixels, 0.8).pixelSize(), 16);

    // Normal is the same font, with nothing set that the desktop font did not set.
    const QFont normal = scale.scaled(points, 1);
    QCOMPARE(normal, points);
    QCOMPARE(normal.resolveMask(), points.resolveMask());
}

QTEST_MAIN(TextScaleTest)
#include "textscaletest.moc"
