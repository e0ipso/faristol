#include "LibraryModel.h"
#include <QLocale>
#include <algorithm>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
// A sort time as QML's Number() reads it: positive and finite, or -1 for none.
double sortTime(const QVariant &value)
{
    bool ok = false;
    const double time = value.toDouble(&ok);
    return ok && std::isfinite(time) && time > 0 ? time : -1;
}
}

LibraryModel::LibraryModel(Kind kind, QObject *parent)
    : QAbstractListModel(parent)
    , kind(kind)
    // QML's String.localeCompare compares with the default locale's collation.
    , collator(QLocale())
{
}

int LibraryModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(entries.size());
}

QVariant LibraryModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    const auto &row = entries[index.row()];
    switch (role) {
    case RecordRole:
        return row.data;
    case IdRole:
        return row.id;
    case ParentIdRole:
        return row.parentId;
    case Qt::DisplayRole:
    case TitleRole:
        return row.title;
    default:
        return {};
    }
}

QHash<int, QByteArray> LibraryModel::roleNames() const
{
    return {{RecordRole, "record"}, {IdRole, "recordId"}, {ParentIdRole, "parentId"}, {TitleRole, "title"}};
}

int LibraryModel::count() const
{
    return int(entries.size());
}

int LibraryModel::revision() const
{
    return changes;
}

QVariant LibraryModel::get(const QString &id) const
{
    const int row = rowOf(id);
    return row < 0 ? QVariant() : QVariant(entries[row].data);
}

bool LibraryModel::has(const QString &id) const
{
    return rowsById().contains(id);
}

QVariantMap LibraryModel::at(int row) const
{
    return row >= 0 && row < count() ? entries[row].data : QVariantMap();
}

QVariantList LibraryModel::rows() const
{
    QVariantList list;
    list.reserve(count());
    for (const auto &row : entries)
        list.append(row.data);
    return list;
}

int LibraryModel::childCount(const QString &parentId) const
{
    return children.value(parentId);
}

LibraryModel::Row LibraryModel::makeRow(const QVariantMap &data) const
{
    // QML read a missing title as "" (String(row.title ?? "")).
    const auto title = data.value(u"title"_s).isNull() ? QString() : data.value(u"title"_s).toString();
    return Row{data,
               data.value(u"id"_s).toString(),
               data.value(u"parent_id"_s).toString(),
               title,
               sortTime(data.value(u"updated_time"_s)),
               sortTime(data.value(u"created_time"_s)),
               collator.sortKey(title)};
}

const QHash<QString, int> &LibraryModel::rowsById() const
{
    if (std::exchange(positionsStale, false)) {
        // A repeated ID finds its first row, as notes.find() did in QML.
        positions.clear();
        positions.reserve(count());
        for (int row = count() - 1; row >= 0; --row)
            positions.insert(entries[row].id, row);
    }
    return positions;
}

void LibraryModel::changed(bool counted)
{
    ++changes;
    if (counted)
        Q_EMIT countChanged();
    Q_EMIT revisionChanged();
}

void LibraryModel::reset(const QVariantList &rows)
{
    const bool counted = count() != rows.size();
    beginResetModel();
    entries.clear();
    children.clear();
    entries.reserve(rows.size());
    for (const auto &value : rows) {
        auto row = makeRow(value.toMap());
        ++children[row.parentId];
        entries.push_back(std::move(row));
    }
    positionsStale = true;
    endResetModel();
    changed(counted);
}

void LibraryModel::upsert(const QVariantMap &data, Place place)
{
    auto row = makeRow(data);
    const int at = rowOf(row.id);
    if (at >= 0) {
        // An unchanged row stays as it is, so the views keep their rows and order.
        if (entries[at].data == row.data)
            return;
        if (entries[at].parentId != row.parentId) {
            --children[entries[at].parentId];
            ++children[row.parentId];
        }
        entries[at] = std::move(row);
        const auto changedIndex = index(at);
        Q_EMIT dataChanged(changedIndex, changedIndex);
        changed(false);
        return;
    }
    const int position = place == Place::First ? 0 : count();
    beginInsertRows({}, position, position);
    ++children[row.parentId];
    entries.insert(entries.begin() + position, std::move(row));
    positionsStale = true;
    endInsertRows();
    changed(true);
}

void LibraryModel::upsertRows(const QVariantList &rows)
{
    std::vector<Row> added;
    QHash<QString, qsizetype> addedAt;
    bool replaced = false;
    for (const auto &value : rows) {
        auto row = makeRow(value.toMap());
        const int at = rowOf(row.id);
        if (at >= 0) {
            if (entries[at].data == row.data)
                continue;
            if (entries[at].parentId != row.parentId) {
                --children[entries[at].parentId];
                ++children[row.parentId];
            }
            entries[at] = std::move(row);
            const auto changedIndex = index(at);
            Q_EMIT dataChanged(changedIndex, changedIndex);
            replaced = true;
        } else if (const auto earlier = addedAt.constFind(row.id); earlier != addedAt.cend()) {
            added[*earlier] = std::move(row);
        } else {
            addedAt.insert(row.id, qsizetype(added.size()));
            added.push_back(std::move(row));
        }
    }
    if (!added.empty()) {
        const int first = count();
        beginInsertRows({}, first, first + int(added.size()) - 1);
        entries.reserve(entries.size() + added.size());
        for (auto &row : added) {
            ++children[row.parentId];
            positions.insert(row.id, count());
            entries.push_back(std::move(row));
        }
        endInsertRows();
    }
    if (replaced || !added.empty())
        changed(!added.empty());
}

void LibraryModel::update(const QString &id, const QVariantMap &fields)
{
    const int at = rowOf(id);
    if (at < 0)
        return;
    auto data = entries[at].data;
    data.insert(fields);
    // The ID stays, so the row stays where it is.
    data.insert(u"id"_s, id);
    upsert(data);
}

void LibraryModel::remove(const QStringList &ids)
{
    std::vector<int> gone;
    for (const auto &id : ids) {
        const int row = rowOf(id);
        if (row >= 0)
            gone.push_back(row);
    }
    if (gone.empty())
        return;
    std::sort(gone.begin(), gone.end(), std::greater<>());
    gone.erase(std::unique(gone.begin(), gone.end()), gone.end());
    // Neighbours go in one step, the last ones first, so the earlier rows keep their numbers.
    for (auto next = gone.cbegin(); next != gone.cend();) {
        const int last = *next;
        int first = last;
        while (++next != gone.cend() && *next == first - 1)
            first = *next;
        beginRemoveRows({}, first, last);
        for (int row = first; row <= last; ++row)
            --children[entries[row].parentId];
        entries.erase(entries.begin() + first, entries.begin() + last + 1);
        positionsStale = true;
        endRemoveRows();
    }
    changed(true);
}

int LibraryModel::rowOf(const QString &id) const
{
    return rowsById().value(id, -1);
}

const QString &LibraryModel::id(int row) const
{
    return entries[row].id;
}

const QString &LibraryModel::parentId(int row) const
{
    return entries[row].parentId;
}

QString LibraryModel::shelfOf(int row) const
{
    const auto &parent = entries[row].parentId;
    return kind == Kind::Notes || rowsById().contains(parent) ? parent : QString();
}

const QString &LibraryModel::title(int row) const
{
    return entries[row].title;
}

double LibraryModel::time(int row, Time field) const
{
    return field == Time::Updated ? entries[row].updated : entries[row].created;
}

int LibraryModel::compareTitles(int left, int right) const
{
    return entries[left].titleKey.compare(entries[right].titleKey);
}
