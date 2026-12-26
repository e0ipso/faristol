#pragma once
#include "LibrarySource.h"
#include <QHash>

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

    Kind kind() const override;
    // Notes save in memory. Its IDs are not Joplin's, so nothing opens in Joplin.
    Capabilities capabilities() const override;
    void loadNote(QString id, int requestId) override;
    void previewNote(QString id, int requestId) override;
    void loadNotebook(QString id, int requestId) override;
    void retrySearchLoad() override;
    void saveNote(QString folder, QVariantMap original, QVariantMap edits) override;
    void discardCreateDraft() override;
    QString unconfirmedNote() const override;
    bool editable(const QVariantMap &note) const override;
    // Reads the sample attachments compiled in under :/faristol/attachments.
    void loadResource(QString id) override;
    // Keeps the resource in memory, with the edits, until the program ends.
    void createResource(QByteArray data, QVariantMap file, int requestId) override;
    void deleteUnlinkedResource(QString id, QString earlierNote) override;

protected:
    void listFolders(RowsReady ready, Failure failure) override;
    void listNotes(RowsReady ready, Failure failure) override;
    void searchBodies(QVariantList notes) override;
    void savePreflight(const QString &folder, const QString &id, qint64 version, std::function<void()> proceed);

private:
    QVariantList folders;
    QVariantList notes;
    // The row of each note ID in notes, for the first row with that ID. indexNotes rebuilds it
    // whenever rows move.
    QHash<QString, qsizetype> noteRowById;
    // Resources that createResource made: metadata {id, title, mime, file_extension} and bytes.
    QHash<QString, std::pair<QVariantMap, QByteArray>> createdResources;

    void indexNotes();
    qsizetype noteIndex(const QString &id) const;
    bool hasFolder(const QString &id) const;
    QVariantMap forReader(QVariantMap note) const;
};
