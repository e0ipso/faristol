#include "NoteChunks.h"
#include "MarkdownSource.h"
#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>
#include <algorithm>

using namespace Qt::StringLiterals;

QString NoteChunks::body() const
{
    return m_body;
}

void NoteChunks::setBody(const QString &body)
{
    if (m_body == body)
        return;
    m_body = body;
    cut();
    Q_EMIT bodyChanged();
}

int NoteChunks::size() const
{
    return m_size;
}

void NoteChunks::setSize(int size)
{
    size = std::max(size, 1);
    if (m_size == size)
        return;
    m_size = size;
    cut();
    Q_EMIT sizeChanged();
}

QStringList NoteChunks::parts() const
{
    return m_parts;
}

void NoteChunks::cut()
{
    const int generation = ++m_generation;
    if (!m_parts.isEmpty()) {
        m_parts.clear();
        Q_EMIT partsChanged();
    }
    if (m_body.isEmpty())
        return;
    const QPointer<NoteChunks> self(this);
    const QString body = m_body;
    const qsizetype size = m_size;
    QThreadPool::globalInstance()->start([self, body, size, generation]() {
        QStringList parts = MarkdownSource::chunks(body, size);
        const QString definitions = parts.size() > 1 ? MarkdownSource::referenceDefinitions(body) : QString();
        if (!definitions.isEmpty()) {
            for (QString &part : parts)
                part += u"\n\n"_s + definitions;
        }
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, parts, generation]() {
                if (!self || self->m_generation != generation)
                    return;
                self->m_parts = parts;
                Q_EMIT self->partsChanged();
            },
            Qt::QueuedConnection);
    });
}
