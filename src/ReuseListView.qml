import QtQuick

// A ListView that reuses its delegates and shows `rows` as its model. Qt 6.10 keeps the delegates
// that wait for reuse when the model changes, and a delegate that is reused after the change keeps
// the values of its old row (issue #89). Turning reuse off destroys the waiting delegates, so the
// list does that before it takes each new model. Set `rows`, not `model`.
ListView {
    property var rows: null
    reuseItems: true
    onRowsChanged: {
        reuseItems = false
        model = rows
        reuseItems = true
    }
}
