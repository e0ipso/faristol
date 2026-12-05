#pragma once
#include <QSortFilterProxyModel>
#include <QStringList>
#include <QVariantList>
#include <functional>

class LibraryModel;

// A sorted, optionally filtered view of a LibraryModel (JOPL-0210). It sorts as Faristol always has
// (JOPL-0135): `order` is "<key>-<direction>" with the key title, updated or created. A row
// without the key's time comes after the rows that have one, equal keys fall back to the title,
// and the source's order breaks any remaining tie.
//
// The proxy updates with each row change of its source, so a view of it keeps the delegates of
// the rows that stay.
class LibraryRows : public QSortFilterProxyModel
{
    Q_OBJECT
    Q_PROPERTY(QString order READ order WRITE setOrder NOTIFY orderChanged)
    // The parent whose rows show, with `filter` set to Children or Shelf.
    Q_PROPERTY(QString parentId READ parentId WRITE setParentId NOTIFY parentIdChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // Changes with every change to the shown rows or their order.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
public:
    enum class Filter {
        // Every row.
        None,
        // The rows whose parent_id is parentId. An empty parentId shows no rows.
        Children,
        // The notebooks on the shelf of parentId: a notebook whose parent is not in the
        // library is on the top shelf, the shelf of "".
        Shelf,
    };

    LibraryRows(LibraryModel *source, Filter filter, QObject *parent = nullptr);

    QString order() const;
    void setOrder(const QString &order);
    QString parentId() const;
    void setParentId(const QString &parentId);
    int count() const;
    int revision() const;

    // The row at this position, or an empty map.
    Q_INVOKABLE QVariantMap at(int row) const;
    // The source row with this ID, shown or not, or undefined.
    Q_INVOKABLE QVariant get(const QString &id) const;
    Q_INVOKABLE bool has(const QString &id) const;
    // The position of the shown row with this ID, or -1.
    Q_INVOKABLE int indexOf(const QString &id) const;
    // The shown rows in order.
    Q_INVOKABLE QVariantList rows() const;
    // The shown rows in order whose shelf is parentId (see LibraryModel::shelfOf).
    Q_INVOKABLE QVariantList childrenOf(const QString &parentId) const;
    // The id, parent_id and title of every shown row in order, as {ids, parentIds, titles}. A
    // search reads these lists instead of the whole rows.
    Q_INVOKABLE QVariantMap columns() const;

    static bool validOrder(const QString &order);

Q_SIGNALS:
    void orderChanged();
    void parentIdChanged();
    void countChanged();
    void revisionChanged();

protected:
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    enum class Key {
        Title,
        Updated,
        Created,
    };

    LibraryModel *model;
    Filter filter;
    QString sortOrder = QStringLiteral("title-asc");
    Key key = Key::Title;
    bool descending = false;
    QString shownParent;
    int changes = 0;
    int lastCount = 0;

    // Applies a change to what the filter accepts, then filters the rows again.
    void refilter(const std::function<void()> &change);
    void changed();
};
