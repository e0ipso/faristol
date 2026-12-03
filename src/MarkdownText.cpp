#include "MarkdownText.h"
#include "MarkdownImport.h"
#include "MarkdownStyle.h"
#include <QImage>
#include <QPixmap>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextImageFormat>
#include <QVariantMap>

using namespace Qt::StringLiterals;

namespace
{
// The size an image format had before fitImages() changed it: its own width and height, or 0 for
// the image's natural size.
constexpr int OriginalWidthProperty = QTextFormat::UserProperty + 0x160;
constexpr int OriginalHeightProperty = QTextFormat::UserProperty + 0x161;

QSizeF naturalSize(QTextDocument *document, const QString &name)
{
    const QVariant resource = document->resource(QTextDocument::ImageResource, QUrl(name));
    if (resource.typeId() == QMetaType::QImage)
        return resource.value<QImage>().size();
    if (resource.typeId() == QMetaType::QPixmap)
        return resource.value<QPixmap>().size();
    if (resource.typeId() == QMetaType::QByteArray)
        return QImage::fromData(resource.toByteArray()).size();
    return {};
}
}

QQuickTextDocument *MarkdownText::textDocument() const
{
    return m_textDocument;
}

void MarkdownText::setTextDocument(QQuickTextDocument *textDocument)
{
    if (m_textDocument == textDocument)
        return;
    m_textDocument = textDocument;
    Q_EMIT textDocumentChanged();
}

MarkdownStyle *MarkdownText::style() const
{
    return m_style;
}

void MarkdownText::setStyle(MarkdownStyle *style)
{
    if (m_style == style)
        return;
    if (m_style)
        m_style->disconnect(this);
    m_style = style;
    if (m_style)
        connect(m_style, &MarkdownStyle::restyleRequested, this, &MarkdownText::restyle);
    restyle();
    Q_EMIT styleChanged();
}

void MarkdownText::load(const QString &markdown)
{
    if (QTextDocument *document = m_textDocument ? m_textDocument->textDocument() : nullptr) {
        document->setMarkdown(markdown, MarkdownImport::features);
        restyle();
    }
}

void MarkdownText::restyle()
{
    if (QTextDocument *document = m_textDocument ? m_textDocument->textDocument() : nullptr; document && m_style)
        m_style->apply(document);
}

QVariantList MarkdownText::links() const
{
    QVariantList found;
    const QTextDocument *document = m_textDocument ? m_textDocument->textDocument() : nullptr;
    if (!document)
        return found;
    QString href;
    int start = -1;
    int end = -1;
    const auto close = [&]() {
        if (!href.isEmpty())
            found.append(QVariantMap{{u"start"_s, start}, {u"end"_s, end}, {u"href"_s, href}});
        href.clear();
    };
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const QTextCharFormat format = fragment.charFormat();
            const QString target = format.isAnchor() ? format.anchorHref() : QString();
            if (!target.isEmpty() && target == href && fragment.position() == end) {
                end = fragment.position() + fragment.length();
                continue;
            }
            close();
            if (!target.isEmpty()) {
                href = target;
                start = fragment.position();
                end = fragment.position() + fragment.length();
            }
        }
    }
    close();
    return found;
}

void MarkdownText::fitImages(qreal maxWidth)
{
    QTextDocument *document = m_textDocument ? m_textDocument->textDocument() : nullptr;
    if (!document || maxWidth <= 0)
        return;
    // Collect the changes first: a new format can merge or split the fragments being read.
    QList<std::pair<QTextFragment, QTextImageFormat>> changes;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.isValid() && fragment.charFormat().isImageFormat())
                changes.append({fragment, fragment.charFormat().toImageFormat()});
        }
    }
    for (auto &[fragment, format] : changes) {
        if (!format.hasProperty(OriginalWidthProperty)) {
            format.setProperty(OriginalWidthProperty, format.width());
            format.setProperty(OriginalHeightProperty, format.height());
        }
        const qreal ownWidth = format.doubleProperty(OriginalWidthProperty);
        const qreal ownHeight = format.doubleProperty(OriginalHeightProperty);
        const QSizeF natural = naturalSize(document, format.name());
        const qreal width = ownWidth > 0 ? ownWidth : natural.width();
        if (width <= 0)
            continue;
        const qreal height = ownHeight > 0 ? ownHeight : natural.width() > 0 ? width * natural.height() / natural.width() : 0;
        // A fitted image gets an explicit size; one that fits keeps the size its source gave it.
        const bool scaled = width > maxWidth;
        const qreal fittedWidth = scaled ? maxWidth : ownWidth;
        const qreal fittedHeight = scaled ? height * maxWidth / width : ownHeight;
        if (fittedWidth > 0)
            format.setWidth(fittedWidth);
        else
            format.clearProperty(QTextFormat::ImageWidth);
        if (fittedHeight > 0)
            format.setHeight(fittedHeight);
        else
            format.clearProperty(QTextFormat::ImageHeight);
        if (format == fragment.charFormat())
            continue;
        QTextCursor cursor(document);
        cursor.setPosition(fragment.position());
        cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
        cursor.setCharFormat(format);
    }
}
