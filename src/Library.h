#pragma once
#include "FixtureSource.h"
#include "SyncFolderSource.h"
#include <QHash>
#include <QObject>
#include <QSet>

class Api;

// The one object QML uses for the shown library. It routes every operation to the active
// source and passes on that source's signals. A source becomes active when it emits
// libraryReady. Failures from any source are passed on, so a failed connection is reported
// while the previous library stays open. The sync folder source also reports through failed
// how many files it skipped.
class Library : public QObject
{
    Q_OBJECT
    // "none", "folder", "service" or "fixture".
    Q_PROPERTY(QString source READ source NOTIFY sourceChanged)
    // The open sync folder uses end-to-end encryption, so Folio must not write to it.
    Q_PROPERTY(bool syncFolderReadOnly READ syncFolderReadOnly NOTIFY syncFolderChanged)
    // A source is reading its library in the background (the sync folder, JOPL-0155). It stays
    // true until that library is ready or another library replaces it.
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    // How many items the read has done, and of how many; itemCount is 0 while it is not known.
    Q_PROPERTY(int loadedItems READ loadedItems NOTIFY loadingChanged)
    Q_PROPERTY(int itemCount READ itemCount NOTIFY loadingChanged)
public:
    explicit Library(Api *service, QObject *parent = nullptr);

    QString source() const;
    bool syncFolderReadOnly() const;
    bool loading() const;
    int loadedItems() const;
    int itemCount() const;

    Q_INVOKABLE void connectService(QString secret, int port, QString draftFolder = QString(), QString draftNote = QString());
    Q_INVOKABLE void disconnectService();
    // The port the service answered on when it last became ready.
    Q_INVOKABLE int servicePort() const;
    // Opens the sample library with these rows. Edits stay in memory.
    Q_INVOKABLE void openFixture(const QVariantList &folders, const QVariantList &notes);
    // Opens the sample library again as it is now, keeping the edits saved in this session.
    Q_INVOKABLE void reopenFixture();
    // Validates the sync folder and, if it passes, makes it the open folder and reads its
    // notebooks and notes on a worker thread. They arrive after control returns to the event loop.
    // Returns why Folio cannot open it, or an empty string. The folder is checked again before
    // every save.
    Q_INVOKABLE QString openSyncFolder(const QString &path);

    Q_INVOKABLE void loadNote(const QString &id, int requestId);
    Q_INVOKABLE void previewNote(const QString &id, int requestId);
    Q_INVOKABLE void loadNotebook(const QString &id, int requestId);
    Q_INVOKABLE void retrySearchLoad();
    Q_INVOKABLE void saveNote(const QString &folder, const QVariantMap &original, const QVariantMap &edits);
    Q_INVOKABLE void discardCreateDraft();
    Q_INVOKABLE bool editable(const QVariantMap &note) const;
    // The resource `id` of the open library, for an image in a note: {state: "loading"},
    // {state: "ready", title, mime, source} with the image as a data URL, or {state: "failed",
    // title, reason}. Starts a load when needed and emits resourceChanged when it ends. Loaded
    // images stay cached for the session; a failure is tried again after the next libraryReady.
    Q_INVOKABLE QVariantMap resource(const QString &id);

Q_SIGNALS:
    void sourceChanged();
    void syncFolderChanged();
    void loadingChanged();
    void libraryReady(QVariantList folders, QVariantList notes);
    void searchBodiesReady(QVariantMap bodies);
    void searchNotesReconciled(QVariantList updated, QStringList removed);
    void searchLoadFinished(bool complete);
    void noteReady(int requestId, QVariantMap note);
    void noteOpenFailed(int requestId, QString reason);
    void notePreviewReady(int requestId, QVariantMap note);
    void notePreviewFailed(int requestId, QString reason);
    void notebookResolved(int requestId, QVariantMap notebook, QString reason);
    void saved(QVariantMap note);
    void saveConflict(QString reason);
    void failed(QString reason);
    void resourceChanged(QString id);

private:
    Api *service;
    FixtureSource fixture;
    SyncFolderSource folder;
    LibrarySource *active = nullptr;
    QString syncFolder;
    bool syncFolderEncrypted = false;
    struct LoadProgress {
        bool loading = false;
        int loaded = 0;
        int total = 0;
        bool operator==(const LoadProgress &) const = default;
    } load;
    // Resource entries by resourceKey, and the keys of loads that have not ended.
    QHash<QString, QVariantMap> resources;
    QSet<QString> loadingResources;

    void attach(LibrarySource *source);
    void activate(LibrarySource *source);
    void setSyncFolder(const QString &path, bool encrypted);
    // Names the resource `id` of `source` with the library it belongs to, so two libraries that
    // use the same ID never share an entry.
    QString resourceKey(const LibrarySource *source, const QString &id) const;
    void settleResource(LibrarySource *source, const QString &id, const QVariantMap &entry);
    template<typename... Args>
    void relay(LibrarySource *source, void (LibrarySource::*from)(Args...), void (Library::*to)(Args...));
};
