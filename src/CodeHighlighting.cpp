#include "CodeHighlighting.h"
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/Repository>
#include <QEvent>
#include <QFont>
#include <QGuiApplication>
#include <QJSEngine>
#include <QPalette>
#include <QPointer>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>

using namespace Qt::StringLiterals;

CodeHighlighting *CodeHighlighting::instance()
{
    static QPointer<CodeHighlighting> shared;
    if (!shared)
        shared = new CodeHighlighting(QCoreApplication::instance());
    return shared;
}

CodeHighlighting *CodeHighlighting::create(QQmlEngine *, QJSEngine *)
{
    CodeHighlighting *shared = instance();
    QJSEngine::setObjectOwnership(shared, QJSEngine::CppOwnership);
    return shared;
}

CodeHighlighting::CodeHighlighting(QObject *parent)
    : QObject(parent)
    , m_dark(paletteIsDark())
{
    // ApplicationPaletteChange goes to the application object. The KDE platform theme and
    // FlatpakTheme both send it.
    if (parent)
        parent->installEventFilter(this);
}

CodeHighlighting::~CodeHighlighting() = default;

KSyntaxHighlighting::Repository &CodeHighlighting::repository()
{
    if (!m_repository)
        m_repository = std::make_unique<KSyntaxHighlighting::Repository>();
    return *m_repository;
}

// The name lookup knows names and aliases, such as "CSS", "js" and "ts". The file name lookup
// knows extensions, such as "sh".
KSyntaxHighlighting::Definition CodeHighlighting::definitionFor(const QString &fenceWord)
{
    const QString word = fenceWord.trimmed();
    if (word.isEmpty())
        return {};
    KSyntaxHighlighting::Definition definition = repository().definitionForName(word);
    if (!definition.isValid())
        definition = repository().definitionForFileName(u"x."_s + word);
    return definition;
}

KSyntaxHighlighting::Theme CodeHighlighting::currentTheme()
{
    return repository().defaultTheme(m_dark ? KSyntaxHighlighting::Repository::DarkTheme : KSyntaxHighlighting::Repository::LightTheme);
}

QTextCharFormat CodeHighlighting::charFormatFor(const KSyntaxHighlighting::Format &format, const KSyntaxHighlighting::Theme &theme)
{
    QTextCharFormat charFormat;
    if (format.hasTextColor(theme))
        charFormat.setForeground(format.textColor(theme));
    if (format.isBold(theme))
        charFormat.setFontWeight(QFont::Bold);
    if (format.isItalic(theme))
        charFormat.setFontItalic(true);
    if (format.isUnderline(theme))
        charFormat.setFontUnderline(true);
    if (format.isStrikeThrough(theme))
        charFormat.setFontStrikeOut(true);
    return charFormat;
}

QVariantList CodeHighlighting::layoutFormats(const QTextBlock &block)
{
    QVariantList formats;
    if (!block.isValid() || !block.layout())
        return formats;
    for (const QTextLayout::FormatRange &range : block.layout()->formats()) {
        formats.append(QVariantMap{
            {u"start"_s, range.start},
            {u"length"_s, range.length},
            {u"foreground"_s, range.format.foreground().color()},
            {u"hasBackground"_s, range.format.hasProperty(QTextFormat::BackgroundBrush)},
        });
    }
    return formats;
}

QVariantList CodeHighlighting::layoutFormats(QQuickTextDocument *document, int blockNumber) const
{
    if (!document || !document->textDocument())
        return {};
    return layoutFormats(document->textDocument()->findBlockByNumber(blockNumber));
}

KSyntaxHighlighting::State CodeHighlightingState::of(const QTextBlock &block)
{
    if (const auto *kept = dynamic_cast<CodeHighlightingState *>(block.userData()))
        return kept->state;
    return {};
}

void CodeHighlightingState::keep(QTextBlock block, const KSyntaxHighlighting::State &state)
{
    if (auto *kept = dynamic_cast<CodeHighlightingState *>(block.userData()))
        kept->state = state;
    else
        block.setUserData(new CodeHighlightingState(state));
}

bool CodeHighlighting::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::ApplicationPaletteChange && watched == parent())
        updateTheme();
    return QObject::eventFilter(watched, event);
}

// Dark when the window is darker than its text.
bool CodeHighlighting::paletteIsDark()
{
    const QPalette palette = QGuiApplication::palette();
    return palette.color(QPalette::Window).lightness() < palette.color(QPalette::WindowText).lightness();
}

void CodeHighlighting::updateTheme()
{
    const bool dark = paletteIsDark();
    if (dark == m_dark)
        return;
    m_dark = dark;
    Q_EMIT themeChanged();
}
