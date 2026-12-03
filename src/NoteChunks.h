#pragma once
#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

// A long Markdown note body in parts, so the reader lays out only the parts near its view
// (JOPL-0212). The body is cut on a worker thread; see MarkdownSource::chunks(). Each part ends
// with the body's link reference definitions, so a part that uses one still resolves it.
class NoteChunks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // The note body. Setting it clears parts until the new ones are ready.
    Q_PROPERTY(QString body READ body WRITE setBody NOTIFY bodyChanged)
    // The least number of characters of each part but the last.
    Q_PROPERTY(int size READ size WRITE setSize NOTIFY sizeChanged)
    // The parts of the body, in order; empty for an empty body and while the parts are not ready.
    Q_PROPERTY(QStringList parts READ parts NOTIFY partsChanged)

public:
    using QObject::QObject;

    QString body() const;
    void setBody(const QString &body);
    int size() const;
    void setSize(int size);
    QStringList parts() const;

Q_SIGNALS:
    void bodyChanged();
    void sizeChanged();
    void partsChanged();

private:
    void cut();

    QString m_body;
    int m_size = 8 * 1024;
    QStringList m_parts;
    // Each cut has its own number, so the parts of a replaced body are dropped.
    int m_generation = 0;
};
