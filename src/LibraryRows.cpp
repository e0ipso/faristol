#include "LibraryRows.h"
#include "LibraryModel.h"

using namespace Qt::StringLiterals;

LibraryRows::LibraryRows(LibraryModel *source, Filter filter, QObject *parent)
    : QSortFilterProxyModel(parent)
    , model(source)
    , filter(filter)
{
    setDynamicSortFilter(true);
    setSourceModel(source);
    if (filter == Filter::Shelf) {
        // A notebook that arrives or goes can move its children to or from the top shelf.
        connect(source, &QAbstractItemModel::rowsInserted, this, [this]() {
            refilter([]() { });
        });
        connect(source, &QAbstractItemModel::rowsRemoved, this, [this]() {
            refilter([]() { });
        });
    }
    connect(this, &QAbstractItemModel::rowsInserted, this, &LibraryRows::changed);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &LibraryRows::changed);
    connect(this, &QAbstractItemModel::rowsMoved, this, &LibraryRows::changed);
    connect(this, &QAbstractItemModel::modelReset, this, &LibraryRows::changed);
    connect(this, &QAbstractItemModel::layoutChanged, this, &LibraryRows::changed);
    connect(this, &QAbstractItemModel::dataChanged, this, &LibraryRows::changed);
    sort(0);
}

bool LibraryRows::validOrder(const QString &order)
{
    const auto parts = order.split(u'-');
    return parts.size() == 2 && QStringList{u"title"_s, u"updated"_s, u"created"_s}.contains(parts[0]) && QStringList{u"asc"_s, u"desc"_s}.contains(parts[1]);
}

QString LibraryRows::order() const
{
    return sortOrder;
}

void LibraryRows::setOrder(const QString &order)
{
    // An order that Faristol does not know sorts by title, as before.
    const auto next = validOrder(order) ? order : u"title-asc"_s;
    if (next == sortOrder)
        return;
    sortOrder = next;
    const auto parts = next.split(u'-');
    key = parts[0] == u"updated"_s ? Key::Updated : parts[0] == u"created"_s ? Key::Created : Key::Title;
    descending = parts[1] == u"desc"_s;
    invalidate();
    Q_EMIT orderChanged();
}

QString LibraryRows::parentId() const
{
    return shownParent;
}

void LibraryRows::setParentId(const QString &parentId)
{
    if (parentId == shownParent)
        return;
    refilter([this, &parentId]() {
        shownParent = parentId;
    });
    Q_EMIT parentIdChanged();
}

void LibraryRows::refilter(const std::function<void()> &change)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
    change();
    endFilterChange(Direction::Rows);
#else
    change();
    invalidateRowsFilter();
#endif
}

int LibraryRows::count() const
{
    return rowCount();
}

int LibraryRows::revision() const
{
    return changes;
}

void LibraryRows::changed()
{
    ++changes;
    Q_EMIT revisionChanged();
    if (lastCount != rowCount()) {
        lastCount = rowCount();
        Q_EMIT countChanged();
    }
}

QVariantMap LibraryRows::at(int row) const
{
    if (row < 0 || row >= rowCount())
        return {};
    return model->at(mapToSource(index(row, 0)).row());
}

QVariant LibraryRows::get(const QString &id) const
{
    return model->get(id);
}

bool LibraryRows::has(const QString &id) const
{
    return model->has(id);
}

int LibraryRows::indexOf(const QString &id) const
{
    const int sourceRow = model->rowOf(id);
    return sourceRow < 0 ? -1 : mapFromSource(model->index(sourceRow)).row();
}

QVariantList LibraryRows::rows() const
{
    QVariantList list;
    list.reserve(rowCount());
    for (int row = 0; row < rowCount(); ++row)
        list.append(model->at(mapToSource(index(row, 0)).row()));
    return list;
}

QVariantList LibraryRows::childrenOf(const QString &parentId) const
{
    QVariantList list;
    for (int row = 0; row < rowCount(); ++row) {
        const int sourceRow = mapToSource(index(row, 0)).row();
        if (model->shelfOf(sourceRow) == parentId)
            list.append(model->at(sourceRow));
    }
    return list;
}

QVariantMap LibraryRows::columns() const
{
    QStringList ids, parentIds, titles;
    ids.reserve(rowCount());
    parentIds.reserve(rowCount());
    titles.reserve(rowCount());
    for (int row = 0; row < rowCount(); ++row) {
        const int sourceRow = mapToSource(index(row, 0)).row();
        ids.append(model->id(sourceRow));
        parentIds.append(model->parentId(sourceRow));
        titles.append(model->title(sourceRow));
    }
    return {{u"ids"_s, ids}, {u"parentIds"_s, parentIds}, {u"titles"_s, titles}};
}

bool LibraryRows::filterAcceptsRow(int sourceRow, const QModelIndex &) const
{
    switch (filter) {
    case Filter::Children:
        return !shownParent.isEmpty() && model->parentId(sourceRow) == shownParent;
    case Filter::Shelf:
        return model->shelfOf(sourceRow) == shownParent;
    case Filter::None:
        break;
    }
    return true;
}

bool LibraryRows::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    const int a = left.row(), b = right.row();
    const int sign = descending ? -1 : 1;
    int order = 0;
    if (key == Key::Title) {
        order = sign * model->compareTitles(a, b);
    } else {
        const auto field = key == Key::Updated ? LibraryModel::Time::Updated : LibraryModel::Time::Created;
        const double first = model->time(a, field), second = model->time(b, field);
        if (first < 0 || second < 0)
            order = first < 0 && second < 0 ? 0 : first < 0 ? 1 : -1;
        else
            order = first == second ? 0 : sign * (first < second ? -1 : 1);
        if (!order)
            order = model->compareTitles(a, b);
    }
    return order ? order < 0 : a < b;
}
