#include "SidebarRows.h"
#include "LibraryRows.h"

using namespace Qt::StringLiterals;

SidebarRows::SidebarRows(LibraryRows *folders, LibraryRows *notes, QObject *parent)
    : QAbstractListModel(parent)
    , folders(folders)
    , notes(notes)
{
    follow(folders);
    follow(notes);
    lastCount = rowCount();
}

void SidebarRows::follow(LibraryRows *rows)
{
    // A structural change can add or drop a heading, so the list resets, as a new array did.
    connect(rows, &QAbstractItemModel::rowsAboutToBeInserted, this, &SidebarRows::startReset);
    connect(rows, &QAbstractItemModel::rowsInserted, this, &SidebarRows::finishReset);
    connect(rows, &QAbstractItemModel::rowsAboutToBeRemoved, this, &SidebarRows::startReset);
    connect(rows, &QAbstractItemModel::rowsRemoved, this, &SidebarRows::finishReset);
    connect(rows, &QAbstractItemModel::rowsAboutToBeMoved, this, &SidebarRows::startReset);
    connect(rows, &QAbstractItemModel::rowsMoved, this, &SidebarRows::finishReset);
    connect(rows, &QAbstractItemModel::modelAboutToBeReset, this, &SidebarRows::startReset);
    connect(rows, &QAbstractItemModel::modelReset, this, &SidebarRows::finishReset);
    connect(rows, &QAbstractItemModel::layoutAboutToBeChanged, this, &SidebarRows::startReset);
    connect(rows, &QAbstractItemModel::layoutChanged, this, &SidebarRows::finishReset);
    connect(rows, &QAbstractItemModel::dataChanged, this, [this, rows](const QModelIndex &first, const QModelIndex &last) {
        forwardData(rows, first, last);
    });
}

void SidebarRows::startReset()
{
    if (resetting)
        return;
    resetting = true;
    beginResetModel();
}

void SidebarRows::finishReset()
{
    if (!resetting || batching)
        return;
    resetting = false;
    endResetModel();
    changed();
}

void SidebarRows::forwardData(LibraryRows *rows, const QModelIndex &first, const QModelIndex &last)
{
    const int start = rows == folders ? folderStart() : noteStart();
    if (resetting || start < 0)
        return;
    // A section with rows always has its heading, so its first row is one past the heading.
    Q_EMIT dataChanged(index(start + 1 + first.row()), index(start + 1 + last.row()));
    changed();
}

void SidebarRows::changed()
{
    ++changes;
    Q_EMIT revisionChanged();
    if (lastCount != rowCount()) {
        lastCount = rowCount();
        Q_EMIT countChanged();
    }
}

int SidebarRows::folderRows() const
{
    // Without a shown notebook the sidebar has no rows; the top shelf is not in it.
    return notes->parentId().isEmpty() ? 0 : folders->rowCount();
}

int SidebarRows::noteRows() const
{
    return notes->parentId().isEmpty() ? 0 : notes->rowCount();
}

int SidebarRows::folderStart() const
{
    return folderRows() ? 0 : -1;
}

int SidebarRows::noteStart() const
{
    if (!noteRows())
        return -1;
    return folderRows() ? folderRows() + 1 : 0;
}

int SidebarRows::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return (folderRows() ? folderRows() + 1 : 0) + (noteRows() ? noteRows() + 1 : 0);
}

QVariantMap SidebarRows::entry(int row) const
{
    if (row < 0 || row >= rowCount())
        return {};
    const int folderSection = folderRows() ? folderRows() + 1 : 0;
    if (row < folderSection)
        return row ? QVariantMap{{u"folder"_s, folders->at(row - 1)}} : QVariantMap{{u"heading"_s, folderTitle}};
    const int noteRow = row - folderSection;
    return noteRow ? QVariantMap{{u"note"_s, notes->at(noteRow - 1)}} : QVariantMap{{u"heading"_s, noteTitle}};
}

QVariant SidebarRows::data(const QModelIndex &index, int role) const
{
    if (role != EntryRole || !checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    return entry(index.row());
}

QHash<int, QByteArray> SidebarRows::roleNames() const
{
    return {{EntryRole, "entry"}};
}

bool SidebarRows::isHeading(int row) const
{
    return row == folderStart() || row == noteStart();
}

int SidebarRows::indexOf(const QString &id) const
{
    if (id.isEmpty())
        return -1;
    if (const int folder = folders->indexOf(id); folder >= 0)
        return folderStart() + 1 + folder;
    if (const int note = notes->indexOf(id); note >= 0)
        return noteStart() + 1 + note;
    return -1;
}

int SidebarRows::step(int row, int step) const
{
    for (int next = row + step; step && next >= 0 && next < rowCount(); next += step) {
        if (!isHeading(next))
            return next;
    }
    return -1;
}

QString SidebarRows::parentId() const
{
    return notes->parentId();
}

void SidebarRows::setParentId(const QString &parentId)
{
    if (parentId == folders->parentId() && parentId == notes->parentId())
        return;
    startReset();
    batching = true;
    folders->setParentId(parentId);
    notes->setParentId(parentId);
    batching = false;
    finishReset();
    Q_EMIT parentIdChanged();
}

QString SidebarRows::folderHeading() const
{
    return folderTitle;
}

void SidebarRows::setFolderHeading(const QString &heading)
{
    if (heading == folderTitle)
        return;
    folderTitle = heading;
    if (const int row = folderStart(); row >= 0)
        Q_EMIT dataChanged(index(row), index(row));
    Q_EMIT headingsChanged();
}

QString SidebarRows::noteHeading() const
{
    return noteTitle;
}

void SidebarRows::setNoteHeading(const QString &heading)
{
    if (heading == noteTitle)
        return;
    noteTitle = heading;
    if (const int row = noteStart(); row >= 0)
        Q_EMIT dataChanged(index(row), index(row));
    Q_EMIT headingsChanged();
}

int SidebarRows::count() const
{
    return rowCount();
}

int SidebarRows::revision() const
{
    return changes;
}
