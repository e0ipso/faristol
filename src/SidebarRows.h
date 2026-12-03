#pragma once
#include <QAbstractListModel>
#include <QVariantMap>

class LibraryRows;

// The rows of the notebook sidebar (JOPL-0210): a "Notebooks" heading and the shown notebook's
// child notebooks, then a "Notes" heading and its notes. A section without rows has no heading,
// and without a shown notebook the sidebar has no rows.
// Each row is an `entry` map: {heading}, {folder} or {note}, with the notebook or note row.
//
// It follows its two LibraryRows. A row whose data changes updates in place; any other change
// resets the list, as a new array did before.
class SidebarRows : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString folderHeading READ folderHeading WRITE setFolderHeading NOTIFY headingsChanged)
    Q_PROPERTY(QString noteHeading READ noteHeading WRITE setNoteHeading NOTIFY headingsChanged)
    // The shown notebook, or "" for the top shelf. Setting it sets the parentId of both row views
    // and resets the list once.
    Q_PROPERTY(QString parentId READ parentId WRITE setParentId NOTIFY parentIdChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // Changes with every change to the rows.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
public:
    enum Role {
        EntryRole = Qt::UserRole + 1,
    };

    SidebarRows(LibraryRows *folders, LibraryRows *notes, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString folderHeading() const;
    void setFolderHeading(const QString &heading);
    QString noteHeading() const;
    void setNoteHeading(const QString &heading);
    QString parentId() const;
    void setParentId(const QString &parentId);
    int count() const;
    int revision() const;

    // The entry at this row, or an empty map.
    Q_INVOKABLE QVariantMap entry(int row) const;
    Q_INVOKABLE bool isHeading(int row) const;
    // The row of the notebook or note with this ID, or -1.
    Q_INVOKABLE int indexOf(const QString &id) const;
    // The next notebook or note row from `row` in the direction of `step`, or -1.
    Q_INVOKABLE int step(int row, int step) const;

Q_SIGNALS:
    void headingsChanged();
    void parentIdChanged();
    void countChanged();
    void revisionChanged();

private:
    LibraryRows *folders;
    LibraryRows *notes;
    QString folderTitle;
    QString noteTitle;
    int changes = 0;
    int lastCount = 0;
    bool resetting = false;
    // Set while several changes of the row views make one reset.
    bool batching = false;

    // The shown rows of each view.
    int folderRows() const;
    int noteRows() const;
    // The first row of each section, or -1 without that section.
    int folderStart() const;
    int noteStart() const;
    void follow(LibraryRows *rows);
    void startReset();
    void finishReset();
    void forwardData(LibraryRows *rows, const QModelIndex &first, const QModelIndex &last);
    void changed();
};
