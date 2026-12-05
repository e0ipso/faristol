#include "FaristolResourceLinks.h"

#include "LibrarySource.h"
#include <QHash>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QUuid>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace FaristolResourceLinks
{
namespace
{
struct Edit {
    qsizetype start;
    qsizetype length;
    QString label;
    QString marker;
};

QString markerId()
{
    return QUuid::createUuid().toString(QUuid::Id128);
}

QSet<QString> parseBody(const QVariantMap &note, const QString &body)
{
    auto input = note;
    input.insert(u"body"_s, body);
    return ids(input);
}

QString applyEdits(QString body, const QList<Edit> &edits, const QSet<QString> &active)
{
    for (auto it = edits.crbegin(); it != edits.crend(); ++it) {
        if (active.contains(it->marker))
            body.replace(it->start, it->length, it->label);
    }
    return body;
}

QString unlinkHtml(const QVariantMap &note, const QString &body, const QString &id)
{
    static const QRegularExpression tag(
        uR"rx(<img\b(?<image>(?:[^<>"']++|"[^"]*"|'[^']*')*)>|<a\b(?<anchor>(?:[^<>"']++|"[^"]*"|'[^']*')*)>(?<label>.*?)</a\s*>)rx"_s,
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression attribute(uR"rx(\s+([a-z_:][a-z0-9_.:-]*)\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s"'=<>]+)))rx"_s,
                                              QRegularExpression::CaseInsensitiveOption);
    QList<Edit> edits;
    auto marked = body;
    auto tags = tag.globalMatch(body);
    while (tags.hasNext()) {
        const auto match = tags.next();
        const bool image = match.capturedStart(1) >= 0;
        const int group = image ? 1 : 2;
        auto label = match.captured(3);
        qsizetype start = -1;
        auto attributes = attribute.globalMatchView(match.capturedView(group));
        while (attributes.hasNext()) {
            const auto part = attributes.next();
            const auto name = part.captured(1).toLower();
            const auto valueGroup = part.capturedStart(2) >= 0 ? 2 : part.capturedStart(3) >= 0 ? 3 : 4;
            const auto value = part.capturedView(valueGroup);
            if (image && name == u"alt")
                label = value.toString();
            if (name == (image ? u"src" : u"href") && value.startsWith(u":/") && value.sliced(2).compare(id, Qt::CaseInsensitive) == 0)
                start = match.capturedStart(group) + part.capturedStart(valueGroup) + 2;
        }
        if (start < 0)
            continue;
        const auto marker = markerId();
        marked.replace(start, id.size(), marker);
        edits.append({match.capturedStart(), match.capturedLength(), label, marker});
    }
    return applyEdits(body, edits, parseBody(note, marked));
}

QString referenceKey(const QString &label)
{
    return label.simplified().toCaseFolded();
}

QString unlinkReferences(const QVariantMap &note, const QString &body, const QString &id)
{
    static const QRegularExpression definition(uR"rx(^ {0,3}\[((?:\\.|[^\[\]\\\r\n]++)+)\]:[ \t]*(?::/([0-9a-f]{32})|<:/([0-9a-f]{32})>)(?=[ \t\r\n]|$))rx"_s,
                                               QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);
    auto marked = body;
    QHash<QString, QString> definitions;
    auto matches = definition.globalMatch(body);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const int destination = match.capturedStart(2) >= 0 ? 2 : 3;
        if (match.captured(destination).compare(id, Qt::CaseInsensitive) != 0)
            continue;
        const auto marker = markerId();
        definitions.insert(marker, referenceKey(match.captured(1)));
        marked.replace(match.capturedStart(destination), id.size(), marker);
    }
    if (definitions.isEmpty())
        return body;
    QSet<QString> labels;
    for (const auto &marker : parseBody(note, marked)) {
        if (definitions.contains(marker))
            labels.insert(definitions.value(marker));
    }

    static const QRegularExpression reference(uR"rx(!?\[(?<label>(?:\\.|[^\[\]\\]++|\[(?&label)\])*)\](?:\[((?:\\.|[^\[\]\\]++)*)\]|(?![\[(])))rx"_s);
    matches = reference.globalMatch(body);
    QList<Edit> edits;
    QString probe;
    qsizetype offset = 0;
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto start = match.capturedStart();
        const auto end = match.capturedEnd();
        if (match.capturedStart(2) < 0 && end < body.size() && body.at(end) == u':') {
            const auto prefix = QStringView(body).first(start);
            const auto lineStart = std::max(prefix.lastIndexOf(u'\n'), prefix.lastIndexOf(u'\r')) + 1;
            const auto indentation = prefix.sliced(lineStart);
            if (indentation.size() <= 3 && indentation.trimmed().isEmpty())
                continue; // Leave reference definitions in place.
        }
        const auto label = match.captured(1);
        const auto target = match.captured(2);
        if (!labels.contains(referenceKey(target.isEmpty() ? label : target)))
            continue;
        const auto marker = markerId();
        probe += QStringView(body).sliced(offset, start - offset);
        if (match.capturedView().startsWith(u'!'))
            probe += u'!';
        probe += u"["_s + label + u"](:/"_s + marker + u')';
        offset = end;
        edits.append({start, match.capturedLength(), label, marker});
    }
    probe += QStringView(body).sliced(offset);
    return applyEdits(body, edits, parseBody(note, probe));
}
}

QSet<QString> ids(const QVariantMap &note)
{
    const auto body = note.value(u"body"_s).toString();
    if (!body.contains(u":/"))
        return {};

    // Parse destinations so literal links in code and unused link definitions do
    // not count. A plain mention of the ID does not authorize reading bytes.
    QTextDocument document;
    auto font = document.defaultFont();
    font.setPixelSize(16);
    document.setDefaultFont(font);
    if (note.value(u"markup_language"_s).toInt() == 2) {
        document.setHtml(body);
    } else {
        // Qt's Markdown importer buffers an open inline HTML tag and loses an
        // unclosed void image. Keep the token as HTML and close it explicitly so
        // the Markdown parser still decides whether it is markup or literal text.
        static const QRegularExpression openImage(
            uR"rx((<img(?:\s++[a-z_:][a-z0-9_.:-]*+(?:\s*+=\s*+(?:"[^"]*+"|'[^']*+'|[^\s"'=<>`]++))?+)++\s*+)(?<!/)>)rx"_s,
            QRegularExpression::CaseInsensitiveOption);
        QString markdown = body;
        markdown.replace(openImage, u"\\1 />"_s);
        document.setMarkdown(markdown, QTextDocument::MarkdownDialectGitHub);
    }
    QSet<QString> found;
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto format = it.fragment().charFormat();
            for (const auto &url : {format.anchorHref(), format.isImageFormat() ? format.toImageFormat().name() : QString()}) {
                if (url.startsWith(u":/") && LibrarySource::validResourceId(url.sliced(2)))
                    found.insert(url.sliced(2).toLower());
            }
        }
    }
    return found;
}

bool contains(const QVariantMap &note, const QString &id)
{
    return LibrarySource::validResourceId(id) && note.value(u"body"_s).toString().contains(u":/"_s + id, Qt::CaseInsensitive)
        && ids(note).contains(id.toLower());
}

std::optional<QString> unlink(const QVariantMap &note, const QString &id)
{
    const auto body = note.value(u"body"_s).toString();
    // Replace only source destinations that the Markdown parser recognizes. Unique
    // IDs let one parse distinguish real links from identical source inside code.
    static const QRegularExpression link(
        uR"rx(!?\[(?<label>(?:\\.|[^\[\]\\]++|\[(?&label)\])*)\]\(\s*(?::/([0-9a-f]{32})|<:/([0-9a-f]{32})>)(?:\s+(?:"[^"]*"|'[^']*'|\([^)]*\)))?\s*\))rx"_s,
        QRegularExpression::CaseInsensitiveOption);
    QList<Edit> candidates;
    auto marked = body;
    auto matches = link.globalMatch(body);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const int destination = match.capturedStart(2) >= 0 ? 2 : 3;
        if (match.captured(destination).compare(id, Qt::CaseInsensitive) != 0)
            continue;
        const auto marker = markerId();
        marked.replace(match.capturedStart(destination), id.size(), marker);
        candidates.append({match.capturedStart(), match.capturedLength(), match.captured(1), marker});
    }
    auto changed = applyEdits(body, candidates, parseBody(note, marked));
    if (parseBody(note, changed).contains(id))
        changed = unlinkReferences(note, changed, id);
    if (parseBody(note, changed).contains(id))
        changed = unlinkHtml(note, changed, id);
    if (changed == body || parseBody(note, changed).contains(id))
        return std::nullopt;
    return changed;
}
}
