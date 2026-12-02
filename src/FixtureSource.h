#pragma once
#include "LibrarySource.h"

// The sample library. It keeps notebooks, notes and edits in memory only and answers at once.
class FixtureSource : public LibrarySource
{
    Q_OBJECT
public:
    using LibrarySource::LibrarySource;

    // Replaces the library with these rows, then emits libraryReady and the search bodies.
    void open(const QVariantList &folders, const QVariantList &notes);
    // Emits libraryReady and the search bodies again from the rows it holds, with the edits and
    // new notes saved since open.
    void reopen();

    void loadNote(QString id, int requestId) override;
    void previewNote(QString id, int requestId) override;
    void loadNotebook(QString id, int requestId) override;
    void retrySearchLoad() override;
    void saveNote(QString folder, QVariantMap original, QVariantMap edits) override;
    void discardCreateDraft() override;
    bool editable(const QVariantMap &note) const override;
    // Reads the sample attachments compiled in under :/folio/attachments.
    void loadResource(QString id) override;

protected:
    void listFolders(RowsReady ready, Failure failure) override;
    void listNotes(RowsReady ready, Failure failure) override;
    void searchBodies(QVariantList notes) override;
    void savePreflight(const QString &folder, const QString &id, qint64 version, std::function<void()> proceed) override;

private:
    QVariantList folders;
    QVariantList notes;

    qsizetype noteIndex(const QString &id) const;
    bool hasFolder(const QString &id) const;
    QVariantMap forReader(QVariantMap note) const;
};
