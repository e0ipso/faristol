#pragma once
#include <QAbstractListModel>
#include <QVariantMap>

class LibraryRows;

// The lines of a notebook's contents as a list shows them (JOPL-0214, JOPL-0215): its child
// notebooks in lines of `columns`, then, with `noteHeading`, a heading line, then one line for
// each of its notes. A view of it makes delegates for the lines near its view only.
// Each line has a `kind` and an `entry` map:
// - "folders": {folders, first}, up to `columns` notebook rows and the position of the first;
// - "heading": {heading: true}, only when there are notes;
// - "note": {note, position}, with the note row and its position among the notes.
//
// It follows its two LibraryRows without a reset: a change adds or removes lines at the end of
// each section and updates the lines that stay, so a view keeps its delegates and their focus.
class ShelfRows : public QAbstractListModel
{
    Q_OBJECT
    // The notebooks of one line, at least 1.
    Q_PROPERTY(int columns READ columns WRITE setColumns NOTIFY columnsChanged)
    Q_PROPERTY(bool noteHeading READ noteHeading WRITE setNoteHeading NOTIFY noteHeadingChanged)
    // The notebook whose contents show. Setting it sets the parentId of both row views. A view
    // whose row views another object sets need not set it.
    Q_PROPERTY(QString parentId READ parentId WRITE setParentId NOTIFY parentIdChanged)
    Q_PROPERTY(LibraryRows *folderRows READ folderRows CONSTANT)
    Q_PROPERTY(LibraryRows *noteRows READ noteRows CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // Changes with every change to the lines.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
public:
    enum Role {
        KindRole = Qt::UserRole + 1,
        EntryRole,
    };

    ShelfRows(LibraryRows *folders, LibraryRows *notes, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int columns() const;
    void setColumns(int columns);
    bool noteHeading() const;
    void setNoteHeading(bool heading);
    QString parentId() const;
    void setParentId(const QString &parentId);
    LibraryRows *folderRows() const;
    LibraryRows *noteRows() const;
    int count() const;
    int revision() const;

    // The kind of the line at this position, or "".
    Q_INVOKABLE QString kind(int line) const;
    // The entry at this line, or an empty map.
    Q_INVOKABLE QVariantMap entry(int line) const;
    // The line that shows the notebook or the note at this position of its row view, or -1.
    Q_INVOKABLE int folderLine(int folder) const;
    Q_INVOKABLE int noteLine(int note) const;

Q_SIGNALS:
    void columnsChanged();
    void noteHeadingChanged();
    void parentIdChanged();
    void countChanged();
    void revisionChanged();

private:
    // The lines of each section, as the view last learned them.
    struct Layout {
        int folderLines = 0;
        int heading = 0;
        int notes = 0;
    };

    LibraryRows *folders;
    LibraryRows *notes;
    int perLine = 1;
    bool headingShown = true;
    Layout shown;
    int changes = 0;
    int lastCount = 0;

    // The layout of the row views' current rows.
    Layout target() const;
    int noteStart() const;
    void follow(LibraryRows *rows);
    // Brings the lines to the row views' current rows: adds or removes lines at the end of each
    // section, then updates every line.
    void sync();
    // Grows or shrinks the section that starts at `start` from `from` to `to` lines.
    void resize(int start, int from, int to, int &count);
    void forwardData(LibraryRows *rows, const QModelIndex &first, const QModelIndex &last);
    void changed();
};
