#pragma once
#include "FixtureSource.h"
#include <QObject>

class Api;

// The one object QML uses for the shown library. It routes every operation to the active
// source and passes on that source's signals. A source becomes active when it emits
// libraryReady. Failures from any source are passed on, so a failed connection is reported
// while the previous library stays open.
class Library : public QObject
{
    Q_OBJECT
    // "none", "service" or "fixture".
    Q_PROPERTY(QString source READ source NOTIFY sourceChanged)
public:
    explicit Library(Api *service, QObject *parent = nullptr);

    QString source() const;

    Q_INVOKABLE void connectService(QString secret, int port, QString draftFolder = QString(), QString draftNote = QString());
    Q_INVOKABLE void disconnectService();
    // Opens the sample library with these rows. Edits stay in memory.
    Q_INVOKABLE void openFixture(const QVariantList &folders, const QVariantList &notes);
    // Closes the active source; later operations fail until a source emits libraryReady.
    Q_INVOKABLE void closeLibrary();
    // Returns why Folio cannot open this sync folder, or an empty string. JOPL-0100 adds format checks.
    Q_INVOKABLE QString syncFolderProblem(const QString &path) const;

    Q_INVOKABLE void loadNote(const QString &id, int requestId);
    Q_INVOKABLE void previewNote(const QString &id, int requestId);
    Q_INVOKABLE void loadNotebook(const QString &id, int requestId);
    Q_INVOKABLE void retrySearchLoad();
    Q_INVOKABLE void saveNote(const QString &folder, const QVariantMap &original, const QVariantMap &edits);
    Q_INVOKABLE void discardCreateDraft();
    Q_INVOKABLE bool editable(const QVariantMap &note) const;

Q_SIGNALS:
    void sourceChanged();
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
    void failed(QString reason);

private:
    Api *service;
    FixtureSource fixture;
    LibrarySource *active = nullptr;

    void attach(LibrarySource *source);
    void activate(LibrarySource *source);
    template<typename... Args>
    void relay(LibrarySource *source, void (LibrarySource::*from)(Args...), void (Library::*to)(Args...));
};
