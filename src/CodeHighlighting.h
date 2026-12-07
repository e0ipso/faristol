#pragma once
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/State>
#include <KSyntaxHighlighting/Theme>
#include <QObject>
#include <QTextBlockUserData>
#include <QTextCharFormat>
#include <memory>

namespace KSyntaxHighlighting
{
class Format;
class Repository;
}

// The shared core of code block highlighting. The reader and the editor highlighters use it, so
// they colour the same code the same way.
//
// It holds one syntax repository per process. The repository is slow to load, so it is created
// on first use. It finds the language of a code fence and picks a light or dark theme from the
// application palette. It emits themeChanged() when a palette change picks the other theme, so
// the highlighters can run again.
class CodeHighlighting : public QObject
{
    Q_OBJECT

public:
    // The one instance. It is created on the first call and destroyed with the application.
    static CodeHighlighting *instance();
    ~CodeHighlighting() override;

    // The language of a code fence word such as "css", "js" or "py". It is invalid for an empty
    // or unknown word; the caller then leaves the code plain.
    KSyntaxHighlighting::Definition definitionFor(const QString &fenceWord);

    // The default dark theme when the palette is dark, otherwise the default light theme.
    KSyntaxHighlighting::Theme currentTheme();

    // The text format for a highlighted token: colour, bold, italic, underline and strike-out.
    // It never sets a background, so the token sits on the code block's own fill.
    static QTextCharFormat charFormatFor(const KSyntaxHighlighting::Format &format, const KSyntaxHighlighting::Theme &theme);

Q_SIGNALS:
    void themeChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    explicit CodeHighlighting(QObject *parent);
    KSyntaxHighlighting::Repository &repository();
    static bool paletteIsDark();
    void updateTheme();

    std::unique_ptr<KSyntaxHighlighting::Repository> m_repository;
    bool m_dark = false;
};

// The highlighting state at the end of a text block. The next block of the same code continues
// from it, so a comment or string can span lines.
class CodeHighlightingState : public QTextBlockUserData
{
public:
    explicit CodeHighlightingState(const KSyntaxHighlighting::State &state)
        : state(state)
    {
    }

    KSyntaxHighlighting::State state;
};
