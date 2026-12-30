#pragma once
#include <QAbstractListModel>
#include <QCollator>
#include <QHash>
#include <QVariantMap>
#include <vector>

// The rows of one kind in the open library, notes or notebooks, in the order that the source
// sent them (JOPL-0210). Library owns one for each kind and is the only writer: it fills it when a
// library is ready and changes single rows after a save, a reconcile or a notebook lookup, so a
// view keeps its delegates. Proxies (LibraryRows) sort and filter it for the views.
//
// QML reads rows as the maps that the source sent, as {id, parent_id, title, ...}; a delegate
// gets its row as `record`.
class LibraryModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // Changes with every change to the rows, so a binding that reads rows through get() updates.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
public:
    enum Role {
        // The whole row, as the map that the source sent.
        RecordRole = Qt::UserRole + 1,
        IdRole,
        ParentIdRole,
        TitleRole,
    };
    // The time fields that a sort order can use.
    enum class Time {
        Updated,
        Created,
    };

    // Notebooks nest: a notebook whose parent is not in the library is on the top shelf.
    enum class Kind {
        Notes,
        Notebooks,
    };

    explicit LibraryModel(Kind kind, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const;
    int revision() const;

    // The row with this ID, or undefined.
    Q_INVOKABLE QVariant get(const QString &id) const;
    Q_INVOKABLE bool has(const QString &id) const;
    // The row at this position, or an empty map.
    Q_INVOKABLE QVariantMap at(int row) const;
    Q_INVOKABLE QVariantList rows() const;
    // How many rows have this parent_id.
    Q_INVOKABLE int childCount(const QString &parentId) const;

    // Replaces every row.
    void reset(const QVariantList &rows);
    // Replaces the row with the same ID, or adds the row before or after the others.
    enum class Place {
        First,
        Last,
    };
    void upsert(const QVariantMap &row, Place place = Place::First);
    // Replaces the rows with the same IDs and adds the others after the others, in one insert,
    // so a library that arrives in parts (JOPL-0211) never sorts the views once per row.
    void upsertRows(const QVariantList &rows);
    // Sets these fields of the row with this ID, if it exists.
    void update(const QString &id, const QVariantMap &fields);
    void remove(const QStringList &ids);

    // Fast reads for the proxies, by source row.
    int rowOf(const QString &id) const;
    const QString &id(int row) const;
    const QString &parentId(int row) const;
    // The shelf of a row: its parent_id, or "" for a notebook whose parent is not in the library.
    QString shelfOf(int row) const;
    const QString &title(int row) const;
    // A positive, finite time, or -1 when the row has none.
    double time(int row, Time field) const;
    // Compares two titles as QML's String.localeCompare does, with cached collation keys.
    int compareTitles(int left, int right) const;

Q_SIGNALS:
    void countChanged();
    void revisionChanged();

private:
    struct Row {
        QVariantMap data;
        QString id;
        QString parentId;
        QString title;
        double updated;
        double created;
        QCollatorSortKey titleKey;
    };

    Kind kind;
    std::vector<Row> entries;
    // The row of each ID, for rowsById. Many removals in a row build it once, when something reads it.
    mutable QHash<QString, int> positions;
    mutable bool positionsStale = false;
    QHash<QString, int> children;
    QCollator collator;
    int changes = 0;

    Row makeRow(const QVariantMap &data) const;
    const QHash<QString, int> &rowsById() const;
    void changed(bool counted);
};
