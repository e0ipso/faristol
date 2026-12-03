#include "ShelfRows.h"
#include "LibraryRows.h"
#include <algorithm>

using namespace Qt::StringLiterals;

ShelfRows::ShelfRows(LibraryRows *folders, LibraryRows *notes, QObject *parent)
    : QAbstractListModel(parent)
    , folders(folders)
    , notes(notes)
{
    follow(folders);
    follow(notes);
    shown = target();
    lastCount = rowCount();
}

void ShelfRows::follow(LibraryRows *rows)
{
    // Rows that move between lines change those lines' data, so each change ends in sync.
    connect(rows, &QAbstractItemModel::rowsInserted, this, &ShelfRows::sync);
    connect(rows, &QAbstractItemModel::rowsRemoved, this, &ShelfRows::sync);
    connect(rows, &QAbstractItemModel::rowsMoved, this, &ShelfRows::sync);
    connect(rows, &QAbstractItemModel::modelReset, this, &ShelfRows::sync);
    connect(rows, &QAbstractItemModel::layoutChanged, this, &ShelfRows::sync);
    connect(rows, &QAbstractItemModel::dataChanged, this, [this, rows](const QModelIndex &first, const QModelIndex &last) {
        forwardData(rows, first, last);
    });
}

ShelfRows::Layout ShelfRows::target() const
{
    const int noteRows = notes->rowCount();
    return {(folders->rowCount() + perLine - 1) / perLine, headingShown && noteRows ? 1 : 0, noteRows};
}

void ShelfRows::resize(int start, int from, int to, int &count)
{
    if (to > from) {
        beginInsertRows({}, start + from, start + to - 1);
        count = to;
        endInsertRows();
    } else if (to < from) {
        beginRemoveRows({}, start + to, start + from - 1);
        count = to;
        endRemoveRows();
    }
}

void ShelfRows::sync()
{
    const auto next = target();
    resize(0, shown.folderLines, next.folderLines, shown.folderLines);
    resize(shown.folderLines, shown.heading, next.heading, shown.heading);
    resize(shown.folderLines + shown.heading, shown.notes, next.notes, shown.notes);
    if (rowCount())
        Q_EMIT dataChanged(index(0), index(rowCount() - 1));
    changed();
}

void ShelfRows::forwardData(LibraryRows *rows, const QModelIndex &first, const QModelIndex &last)
{
    // A row the lines do not show yet arrives with the next sync.
    const int count = rows == folders ? shown.folderLines : shown.notes;
    const int start = rows == folders ? first.row() / perLine : first.row();
    const int end = std::min(rows == folders ? last.row() / perLine : last.row(), count - 1);
    if (start > end)
        return;
    const int offset = rows == folders ? 0 : noteStart();
    Q_EMIT dataChanged(index(offset + start), index(offset + end));
    changed();
}

void ShelfRows::changed()
{
    ++changes;
    Q_EMIT revisionChanged();
    if (lastCount != rowCount()) {
        lastCount = rowCount();
        Q_EMIT countChanged();
    }
}

int ShelfRows::noteStart() const
{
    return shown.notes ? shown.folderLines + shown.heading : -1;
}

int ShelfRows::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return shown.folderLines + shown.heading + shown.notes;
}

QString ShelfRows::kind(int line) const
{
    if (line < 0 || line >= rowCount())
        return {};
    if (line < shown.folderLines)
        return u"folders"_s;
    return line < noteStart() ? u"heading"_s : u"note"_s;
}

QVariantMap ShelfRows::entry(int line) const
{
    const auto lineKind = kind(line);
    if (lineKind == u"folders"_s) {
        const int first = line * perLine;
        QVariantList shown;
        for (int folder = first; folder < std::min(first + perLine, folders->rowCount()); ++folder)
            shown.append(folders->at(folder));
        return {{u"folders"_s, shown}, {u"first"_s, first}};
    }
    if (lineKind == u"heading"_s)
        return {{u"heading"_s, true}};
    if (lineKind == u"note"_s)
        return {{u"note"_s, notes->at(line - noteStart())}, {u"position"_s, line - noteStart()}};
    return {};
}

QVariant ShelfRows::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    if (role == KindRole)
        return kind(index.row());
    if (role == EntryRole)
        return entry(index.row());
    return {};
}

QHash<int, QByteArray> ShelfRows::roleNames() const
{
    return {{KindRole, "kind"}, {EntryRole, "entry"}};
}

int ShelfRows::folderLine(int folder) const
{
    return folder >= 0 && folder / perLine < shown.folderLines ? folder / perLine : -1;
}

int ShelfRows::noteLine(int note) const
{
    return note >= 0 && note < shown.notes ? noteStart() + note : -1;
}

int ShelfRows::columns() const
{
    return perLine;
}

void ShelfRows::setColumns(int columns)
{
    columns = std::max(1, columns);
    if (columns == perLine)
        return;
    perLine = columns;
    sync();
    Q_EMIT columnsChanged();
}

bool ShelfRows::noteHeading() const
{
    return headingShown;
}

void ShelfRows::setNoteHeading(bool heading)
{
    if (heading == headingShown)
        return;
    headingShown = heading;
    sync();
    Q_EMIT noteHeadingChanged();
}

QString ShelfRows::parentId() const
{
    return folders->parentId();
}

void ShelfRows::setParentId(const QString &parentId)
{
    if (parentId == folders->parentId() && parentId == notes->parentId())
        return;
    folders->setParentId(parentId);
    notes->setParentId(parentId);
    Q_EMIT parentIdChanged();
}

LibraryRows *ShelfRows::folderRows() const
{
    return folders;
}

LibraryRows *ShelfRows::noteRows() const
{
    return notes;
}

int ShelfRows::count() const
{
    return rowCount();
}

int ShelfRows::revision() const
{
    return changes;
}
