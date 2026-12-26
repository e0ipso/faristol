#pragma once

#include "LibrarySource.h"
#include <QDir>

class ScratchpadSource : public LibrarySource
{
    Q_OBJECT

public:
    explicit ScratchpadSource(const QString &directory);
    static QString defaultDirectory();

    QString open();
    QString deleteNote(const QVariantMap &original);

    Kind kind() const override;
    // Notes save in the Scratchpad directory, in its one notebook. Joplin does not know them.
    Capabilities capabilities() const override;
    void loadNote(QString id, int requestId) override;
    void previewNote(QString id, int requestId) override;
    void loadNotebook(QString id, int requestId) override;
    void retrySearchLoad() override;
    void saveNote(QString folder, QVariantMap original, QVariantMap edits) override;
    void discardCreateDraft() override;
    QString unconfirmedNote() const override;
    bool editable(const QVariantMap &note) const override;
    // The note's JSON file in the Scratchpad directory, when `id` is a valid ID and the file exists.
    QString noteFilePath(const QString &id) const override;
    void loadResource(QString id) override;
    void createResource(QByteArray data, QVariantMap file, int requestId) override;
    void deleteUnlinkedResource(QString id, QString earlierNote) override;

protected:
    void listFolders(RowsReady ready, Failure failure) override;
    void listNotes(RowsReady ready, Failure failure) override;
    void searchBodies(QVariantList notes) override;
    void savePreflight(const QString &folder, const QString &id, qint64 version, std::function<void()> proceed);

private:
    QDir directory;
    bool privateDirectory() const;
    QString notePath(const QString &id) const;
    QDir resourceDirectory(const QString &id) const;
    QVariantMap notebook() const;
    QVariantMap readNote(const QString &id) const;
};
