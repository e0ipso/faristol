#pragma once
#include <QAbstractListModel>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

class NoteChunks;

// The parts of a NoteChunks that the reader lays out: the parts near its view and a part that
// holds the focus (JOPL-0217). Rows are in part order and change one at a time, so a Repeater
// keeps the parts that stay and creates only the new ones.
class NoteChunkWindow : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS

public:
    enum Role {
        PartIndexRole = Qt::UserRole + 1,
        PartTextRole,
    };

    explicit NoteChunkWindow(NoteChunks *chunks);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Shows exactly these parts; `parts` is sorted and has no duplicates.
    void show(const QList<int> &parts);
    // Shows no parts, such as when the parts are cut again.
    void clear();
    const QList<int> &shown() const;

private:
    NoteChunks *m_chunks;
    QList<int> m_shown;
};

// A long note body in parts, so the reader lays out only the parts near its view (JOPL-0212). The
// body is cut on a worker thread; see MarkdownSource::chunks(). Each Markdown part ends with the
// body's link reference definitions, so a part that uses one still resolves it. An HTML body is
// cut between its top-level elements, and each part after the first starts with the body's style
// sheets (JOPL-0217).
//
// NoteChunks also places the parts in a column, so the reader needs items only for the parts that
// it shows (JOPL-0217): each part is as tall as it was when laid out, or as its estimated height.
class NoteChunks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // The note body. Setting it clears parts until the new ones are ready.
    Q_PROPERTY(QString body READ body WRITE setBody NOTIFY bodyChanged)
    // The markup_language of the body: 1 for Markdown, 2 for HTML.
    Q_PROPERTY(int markup READ markup WRITE setMarkup NOTIFY markupChanged)
    // The least number of characters of each part but the last.
    Q_PROPERTY(int size READ size WRITE setSize NOTIFY sizeChanged)
    // The parts of the body, in order; empty for an empty body and while the parts are not ready.
    Q_PROPERTY(QStringList parts READ parts NOTIFY partsChanged)
    Q_PROPERTY(int count READ count NOTIFY partsChanged)
    // The measures for the estimated height of a part that has not been laid out: the column width,
    // the height of a line, the average width of a character and the space after a paragraph.
    // Changing one of them drops the heights of the parts that are not shown, which were measured
    // at the old width.
    Q_PROPERTY(qreal columnWidth READ columnWidth WRITE setColumnWidth NOTIFY metricsChanged)
    Q_PROPERTY(qreal lineHeight READ lineHeight WRITE setLineHeight NOTIFY metricsChanged)
    Q_PROPERTY(qreal characterWidth READ characterWidth WRITE setCharacterWidth NOTIFY metricsChanged)
    Q_PROPERTY(qreal paragraphSpacing READ paragraphSpacing WRITE setParagraphSpacing NOTIFY metricsChanged)
    // The space between two parts.
    Q_PROPERTY(qreal spacing READ spacing WRITE setSpacing NOTIFY metricsChanged)
    // The height of the column of all parts.
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY layoutChanged)
    // The parts that the reader shows; see showParts().
    Q_PROPERTY(QAbstractListModel *window READ window CONSTANT)

public:
    explicit NoteChunks(QObject *parent = nullptr);

    QString body() const;
    void setBody(const QString &body);
    int markup() const;
    void setMarkup(int markup);
    int size() const;
    void setSize(int size);
    QStringList parts() const;
    int count() const;
    qreal columnWidth() const;
    void setColumnWidth(qreal width);
    qreal lineHeight() const;
    void setLineHeight(qreal lineHeight);
    qreal characterWidth() const;
    void setCharacterWidth(qreal characterWidth);
    qreal paragraphSpacing() const;
    void setParagraphSpacing(qreal paragraphSpacing);
    qreal spacing() const;
    void setSpacing(qreal spacing);
    qreal contentHeight() const;
    QAbstractListModel *window() const;

    // The top of a part in the column, and its height: as laid out, or estimated.
    Q_INVOKABLE qreal partY(int index) const;
    Q_INVOKABLE qreal partHeight(int index) const;
    // Whether partHeight() is a laid-out height rather than an estimate.
    Q_INVOKABLE bool partMeasured(int index) const;
    // The part at a height in the column: the last part that starts at or above it. -1 without parts.
    Q_INVOKABLE int partAt(qreal y) const;
    // Records the laid-out height of a part. The parts after it move.
    Q_INVOKABLE void setPartHeight(int index, qreal height);
    // Shows the parts from `first` to `last` and the part `held`, which can be -1. Shows none
    // when `last` is before `first`.
    Q_INVOKABLE void showParts(int first, int last, int held);

    // The body of an HTML note in parts of about `size` characters or more, cut between top-level
    // elements. Joined, the parts are the body. Exposed for tests.
    static QStringList htmlChunks(const QString &body, qsizetype size);
    // The <style> elements of an HTML body, in order.
    static QString htmlStyleSheets(const QString &body);

Q_SIGNALS:
    void bodyChanged();
    void markupChanged();
    void sizeChanged();
    void partsChanged();
    void metricsChanged();
    // A part changed height, or every part took its estimate again, so parts moved.
    void layoutChanged();

private:
    struct Part {
        qsizetype length = 0;
        int paragraphs = 1;
        // The laid-out height, or a negative number while it is unknown.
        qreal measured = -1;
    };
    void cut();
    void setParts(QStringList parts, QList<Part> info);
    void dropHiddenHeights();
    qreal estimate(const Part &part) const;
    void place(int from);

    QString m_body;
    int m_markup = 1;
    int m_size = 8 * 1024;
    QStringList m_parts;
    QList<Part> m_info;
    // The top of each part, and the column height last.
    QList<qreal> m_offsets{0};
    qreal m_width = 0;
    qreal m_lineHeight = 0;
    qreal m_characterWidth = 1;
    qreal m_paragraphSpacing = 0;
    qreal m_spacing = 0;
    NoteChunkWindow *m_window;
    // Each cut has its own number, so the parts of a replaced body are dropped.
    int m_generation = 0;
};
