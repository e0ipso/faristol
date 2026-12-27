#include "SearchIndex.h"
#include "LibraryModel.h"
#include "RemoteSearch.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QRegularExpression>
#include <QSemaphore>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <limits>
#include <optional>

using namespace Qt::StringLiterals;

namespace
{
// The scripts that read note text for search, as SearchIndex runs them (see SearchScripts).
const QStringList scriptFiles{u":/faristol/search/MarkdownSections.js"_s, u":/faristol/search/SearchText.js"_s};
// Changes when the tables change. The scripts' digest is kept too, so a build that reads notes
// differently indexes them again.
constexpr auto indexFormat = "1";
// A term shorter than a trigram cannot use the full-text index. Those searches read the indexed
// text instead, and stop at this many body matches.
constexpr int shortTermLimit = 1000;
// A worker checks for a newer search after this many rows.
constexpr int cancelCheck = 256;

QByteArray scriptsDigest()
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(indexFormat);
    for (const auto &path : scriptFiles) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly))
            hash.addData(file.readAll());
    }
    return hash.result().toHex();
}

// A phrase of `text` for an FTS5 query, limited to `columns`.
QString phrase(const QString &columns, const QString &text)
{
    return u"{"_s + columns + u"} : \""_s + QString(text).replace(u'"', u"\"\""_s) + u'"';
}

bool exec(QSqlQuery &query, const QString &statement)
{
    if (query.exec(statement))
        return true;
    qWarning("Search index: %s", qPrintable(query.lastError().text()));
    return false;
}
}

// Runs src/MarkdownSections.js and src/SearchText.js in a JavaScript engine of the worker thread
// that makes it. QML loads them as libraries; here each file runs inside a function that returns
// its top-level names, which the next file reads under the name QML gives it.
class SearchScripts
{
public:
    SearchScripts()
    {
        ok = load(scriptFiles[0], u"MarkdownSections"_s) && load(scriptFiles[1], u"SearchText"_s);
    }

    bool ok = false;

    // Calls a function of SearchText.js. An error is logged and returns undefined.
    QJSValue call(const QString &name, const QJSValueList &arguments)
    {
        const auto result = text.property(name).call(arguments);
        if (result.isError()) {
            qWarning("Search index: %s: %s", qPrintable(name), qPrintable(result.toString()));
            return QJSValue(QJSValue::UndefinedValue);
        }
        return result;
    }

    QJSValue toScript(const QStringList &list)
    {
        return engine.toScriptValue(list);
    }

private:
    QJSEngine engine;
    QJSValue text;

    bool load(const QString &path, const QString &name)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qWarning("Search index: cannot read %s", qPrintable(path));
            return false;
        }
        auto lines = QString::fromUtf8(file.readAll()).split(u'\n');
        // QML's library directives; the line stays, so error messages keep their line numbers.
        for (auto &line : lines) {
            if (line.startsWith(u".pragma"_s) || line.startsWith(u".import"_s))
                line.clear();
        }
        const auto source = lines.join(u'\n');
        static const QRegularExpression topLevel(u"^(?:function\\s+([A-Za-z_$][\\w$]*)|(?:var|const|let)\\s+([A-Za-z_$][\\w$]*))"_s,
                                                 QRegularExpression::MultilineOption);
        QStringList names;
        for (auto match = topLevel.globalMatch(source); match.hasNext();) {
            const auto found = match.next();
            names.append(found.captured(1).isEmpty() ? found.captured(2) : found.captured(1));
        }
        QStringList exports;
        for (const auto &exported : std::as_const(names))
            exports.append(exported + u": "_s + exported);
        const auto value = engine.evaluate(u"(function() {"_s + source + u"\nreturn {"_s + exports.join(u", "_s) + u"};\n})()"_s, path);
        if (value.isError()) {
            qWarning("Search index: %s: %s", qPrintable(path), qPrintable(value.toString()));
            return false;
        }
        engine.globalObject().setProperty(name, value);
        text = value;
        return true;
    }
};

bool IndexStamps::unchanged(const QString &id, const QString &stamp) const
{
    QMutexLocker lock(&mutex);
    while (!done)
        ready.wait(&mutex);
    const auto found = stamps.constFind(id);
    return found != stamps.cend() && *found == stamp;
}

void IndexStamps::finish(QHash<QString, QString> loaded)
{
    const QMutexLocker lock(&mutex);
    if (done)
        return;
    stamps = std::move(loaded);
    done = true;
    ready.wakeAll();
}

// Writes the index on its own thread, through the one writer connection.
class IndexWriter : public QObject
{
    Q_OBJECT
public:
    explicit IndexWriter(const QString &connection)
        : connection(connection)
    {
    }

    void open(int session, const QString &file, const QStringList &ids, const std::shared_ptr<IndexStamps> &stamps)
    {
        closeDatabase();
        current = session;
        const bool ok = openDatabase(file) && prune(ids);
        QHash<QString, QString> loaded;
        if (ok) {
            for (auto note = notes.cbegin(); note != notes.cend(); ++note)
                loaded.insert(note.key(), note->stamp);
        } else {
            closeDatabase();
        }
        stamps->finish(std::move(loaded));
        Q_EMIT opened(session, ok);
    }

    void close()
    {
        closeDatabase();
    }

    void write(int session, const QVariantList &entries)
    {
        if (session != current || !isOpen || !scripts())
            return;
        auto db = QSqlDatabase::database(connection, false);
        QSqlQuery upsert(db), restamp(db), drop(db);
        upsert.prepare(
            u"INSERT INTO notes (id, stamp, digest, readable, ranges, title, prose, code, tags) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) "
            "ON CONFLICT(id) DO UPDATE SET stamp = excluded.stamp, digest = excluded.digest, readable = excluded.readable, "
            "ranges = excluded.ranges, title = excluded.title, prose = excluded.prose, code = excluded.code, tags = excluded.tags"_s);
        restamp.prepare(u"UPDATE notes SET stamp = ?, title = ? WHERE id = ?"_s);
        drop.prepare(u"DELETE FROM notes WHERE id = ?"_s);
        bool changed = false;
        db.transaction();
        for (const auto &value : entries) {
            const auto entry = value.toMap();
            const auto id = entry.value(u"id"_s).toString();
            const auto body = entry.value(u"body"_s);
            if (id.isEmpty())
                continue;
            if (body.typeId() != QMetaType::QString) {
                // A note without a readable body has nothing to search but its title.
                changed |= removeNote(drop, id);
                continue;
            }
            // An empty string, not a null one: the columns hold no NULL.
            const auto stamp = entry.value(u"stamp"_s).toString().isNull() ? u""_s : entry.value(u"stamp"_s).toString();
            const int markup = entry.value(u"markup_language"_s, 1).toInt();
            const auto title = js->call(u"indexedText"_s, {entry.value(u"title"_s).toString()}).toString();
            const auto digest = bodyDigest(markup, body.toString());
            const auto known = notes.constFind(id);
            // The source's stamp says whether to read a note again. The digest says whether what
            // the index reads changed, so an unchanged body is not read for the index again.
            if (known != notes.cend() && known->digest == digest) {
                if (known->stamp != stamp || known->title != title) {
                    restamp.bindValue(0, stamp);
                    restamp.bindValue(1, title);
                    restamp.bindValue(2, id);
                    if (restamp.exec()) {
                        changed |= known->title != title;
                        notes[id] = {stamp, digest, title};
                    }
                }
                continue;
            }
            const auto indexed = js->call(u"indexEntry"_s, {body.toString(), markup});
            if (!indexed.isObject())
                continue;
            upsert.bindValue(0, id);
            upsert.bindValue(1, stamp);
            upsert.bindValue(2, digest);
            upsert.bindValue(3, indexed.property(u"text"_s).toString());
            upsert.bindValue(4, indexed.property(u"code"_s).toString());
            upsert.bindValue(5, title);
            upsert.bindValue(6, indexed.property(u"prose"_s).toString());
            upsert.bindValue(7, indexed.property(u"codeText"_s).toString());
            upsert.bindValue(8, indexed.property(u"tags"_s).toString());
            if (upsert.exec()) {
                notes.insert(id, {stamp, digest, title});
                changed = true;
            } else {
                qWarning("Search index: %s", qPrintable(upsert.lastError().text()));
            }
        }
        db.commit();
        if (changed)
            Q_EMIT updated(session);
    }

    void remove(int session, const QStringList &ids)
    {
        if (session != current || !isOpen)
            return;
        auto db = QSqlDatabase::database(connection, false);
        QSqlQuery drop(db);
        drop.prepare(u"DELETE FROM notes WHERE id = ?"_s);
        bool changed = false;
        db.transaction();
        for (const auto &id : ids)
            changed |= removeNote(drop, id);
        db.commit();
        if (changed)
            Q_EMIT updated(session);
    }

    void retitle(int session, const QString &id, const QString &title)
    {
        if (session != current || !isOpen || !notes.contains(id) || !scripts())
            return;
        const auto indexed = js->call(u"indexedText"_s, {title}).toString();
        if (notes.value(id).title == indexed)
            return;
        QSqlQuery query(QSqlDatabase::database(connection, false));
        query.prepare(u"UPDATE notes SET title = ? WHERE id = ?"_s);
        query.addBindValue(indexed);
        query.addBindValue(id);
        if (query.exec()) {
            notes[id].title = indexed;
            Q_EMIT updated(session);
        }
    }

    void flush(int session, int token)
    {
        Q_EMIT flushed(session, token);
    }

    void optimize(int session)
    {
        if (session != current || !isOpen)
            return;
        QSqlQuery query(QSqlDatabase::database(connection, false));
        exec(query, u"INSERT INTO notes_fts (notes_fts) VALUES ('optimize')"_s);
    }

    void shutdown()
    {
        closeDatabase();
        js.reset();
    }

Q_SIGNALS:
    void opened(int session, bool ok);
    void updated(int session);
    void flushed(int session, int token);

private:
    struct Known {
        QString stamp;
        QString digest;
        QString title;
    };

    QString connection;
    int current = 0;
    bool isOpen = false;
    // The stamp and indexed title of each note in the index.
    QHash<QString, Known> notes;
    std::unique_ptr<SearchScripts> js;

    bool scripts()
    {
        if (!js)
            js = std::make_unique<SearchScripts>();
        return js->ok;
    }

    static QString bodyDigest(int markup, const QString &body)
    {
        QCryptographicHash hash(QCryptographicHash::Sha1);
        hash.addData(QByteArray::number(markup));
        hash.addData(body.toUtf8());
        return QString::fromLatin1(hash.result().toHex());
    }

    bool openDatabase(const QString &file)
    {
        if (file.isEmpty())
            return false;
        // The index holds the text of the notes, so only its owner may read it.
        const auto folder = QFileInfo(file).absolutePath();
        if (!QDir(folder).exists()) {
            if (!QDir().mkpath(folder))
                return false;
            QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        }
        {
            auto db = QSqlDatabase::addDatabase(u"QSQLITE"_s, connection);
            db.setDatabaseName(file);
            if (!db.open()) {
                qWarning("Search index: %s", qPrintable(db.lastError().text()));
                return false;
            }
        }
        isOpen = true;
        QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QSqlQuery query(QSqlDatabase::database(connection, false));
        if (!exec(query, u"PRAGMA journal_mode = WAL"_s) || !exec(query, u"PRAGMA synchronous = NORMAL"_s))
            return false;
        const auto format = QString::fromLatin1(scriptsDigest());
        const bool upToDate = query.exec(u"SELECT value FROM meta WHERE key = 'format'"_s) && query.next() && query.value(0).toString() == format;
        if (!upToDate) {
            for (const auto &statement : {u"DROP TABLE IF EXISTS notes_fts"_s, u"DROP TABLE IF EXISTS notes"_s, u"DROP TABLE IF EXISTS meta"_s}) {
                if (!exec(query, statement))
                    return false;
            }
        }
        const QStringList schema{
            u"CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT NOT NULL)"_s,
            // `stamp` is the source's stamp of the note, or empty when it has none, and `digest`
            // one of the body that the index read. `readable` and `ranges` make the excerpts;
            // title, prose, code and tags are indexed.
            u"CREATE TABLE IF NOT EXISTS notes (rowid INTEGER PRIMARY KEY, id TEXT NOT NULL UNIQUE, stamp TEXT NOT NULL, digest TEXT NOT NULL, "
            "readable TEXT NOT NULL, ranges TEXT NOT NULL, title TEXT NOT NULL, prose TEXT NOT NULL, code TEXT NOT NULL, "
            "tags TEXT NOT NULL)"_s,
            u"CREATE VIRTUAL TABLE IF NOT EXISTS notes_fts USING fts5(title, prose, code, tags, content = 'notes', "
            "content_rowid = 'rowid', tokenize = 'trigram case_sensitive 1')"_s,
            u"CREATE TRIGGER IF NOT EXISTS notes_insert AFTER INSERT ON notes BEGIN "
            "INSERT INTO notes_fts (rowid, title, prose, code, tags) VALUES (new.rowid, new.title, new.prose, new.code, new.tags); END"_s,
            u"CREATE TRIGGER IF NOT EXISTS notes_delete AFTER DELETE ON notes BEGIN "
            "INSERT INTO notes_fts (notes_fts, rowid, title, prose, code, tags) VALUES ('delete', old.rowid, old.title, old.prose, old.code, old.tags); END"_s,
            u"CREATE TRIGGER IF NOT EXISTS notes_update AFTER UPDATE ON notes BEGIN "
            "INSERT INTO notes_fts (notes_fts, rowid, title, prose, code, tags) VALUES ('delete', old.rowid, old.title, old.prose, old.code, old.tags); "
            "INSERT INTO notes_fts (rowid, title, prose, code, tags) VALUES (new.rowid, new.title, new.prose, new.code, new.tags); END"_s,
        };
        for (const auto &statement : schema) {
            if (!exec(query, statement))
                return false;
        }
        query.prepare(u"INSERT OR REPLACE INTO meta (key, value) VALUES ('format', ?)"_s);
        query.addBindValue(format);
        if (!query.exec())
            return false;
        notes.clear();
        if (!exec(query, u"SELECT id, stamp, digest, title FROM notes"_s))
            return false;
        while (query.next())
            notes.insert(query.value(0).toString(), {query.value(1).toString(), query.value(2).toString(), query.value(3).toString()});
        return true;
    }

    // Drops the notes that the library no longer has.
    bool prune(const QStringList &ids)
    {
        const QSet<QString> keep(ids.cbegin(), ids.cend());
        auto db = QSqlDatabase::database(connection, false);
        QSqlQuery drop(db);
        drop.prepare(u"DELETE FROM notes WHERE id = ?"_s);
        db.transaction();
        const auto indexed = notes.keys();
        for (const auto &id : indexed) {
            if (!keep.contains(id))
                removeNote(drop, id);
        }
        return db.commit();
    }

    bool removeNote(QSqlQuery &drop, const QString &id)
    {
        if (!notes.contains(id))
            return false;
        drop.bindValue(0, id);
        if (!drop.exec())
            return false;
        notes.remove(id);
        return true;
    }

    void closeDatabase()
    {
        notes.clear();
        isOpen = false;
        if (QSqlDatabase::contains(connection)) {
            QSqlDatabase::database(connection, false).close();
            QSqlDatabase::removeDatabase(connection);
        }
    }
};

// Runs the searches on its own thread, through a read-only connection.
class IndexReader : public QObject
{
    Q_OBJECT
public:
    using Latest = std::array<std::atomic<int>, SearchIndex::ChannelCount>;

    IndexReader(const QString &connection, std::shared_ptr<Latest> latest)
        : connection(connection)
        , latest(std::move(latest))
    {
    }

    void open(int session, const QString &file)
    {
        closeDatabase();
        current = session;
        auto db = QSqlDatabase::addDatabase(u"QSQLITE"_s, connection);
        db.setDatabaseName(file);
        db.setConnectOptions(u"QSQLITE_OPEN_READONLY"_s);
        isOpen = db.open();
        if (!isOpen)
            qWarning("Search index: %s", qPrintable(db.lastError().text()));
        Q_EMIT opened(session, isOpen);
    }

    void close()
    {
        closeDatabase();
    }

    void setNotes(const QStringList &noteIds, const QStringList &parentIds, const QStringList &noteTitles)
    {
        ids = noteIds;
        parents = parentIds;
        titles = noteTitles;
        position.clear();
        position.reserve(ids.size());
        for (int index = 0; index < ids.size(); ++index)
            position.insert(ids[index], index);
        folded.clear();
        if (scripts()) {
            const auto values = js->call(u"indexedTexts"_s, {js->toScript(titles)}).toVariant().toStringList();
            folded = values.size() == titles.size() ? values : titles;
        }
        for (auto &search : searches)
            search = {};
    }

    void search(int channel, int generation, const QString &term, int count, const QStringList &scope)
    {
        auto &search = searches[channel];
        search = {};
        if (stale(channel, generation) || !scripts())
            return;
        search.generation = generation;
        search.term = term;
        search.titlesOnly = !isOpen;
        const auto query = js->call(u"indexQuery"_s, {term});
        if (query.isObject() && !find(channel, query.property(u"text"_s).toString(), query.property(u"tag"_s).toString())) {
            search = {};
            return;
        }
        // The scope applies before paging, so the total and the later pages count only its notes.
        if (!scope.isEmpty()) {
            const QSet<QString> notebooks(scope.cbegin(), scope.cend());
            search.hits.removeIf([&](const Hit &hit) {
                return !notebooks.contains(parents[hit.position]);
            });
        }
        page(channel, 0, count);
    }

    void more(int generation, int offset, int count)
    {
        for (int channel = 0; channel < SearchIndex::ChannelCount; ++channel) {
            if (generation == searches[channel].generation && !stale(channel, generation))
                page(channel, offset, count);
        }
    }

    void shutdown()
    {
        closeDatabase();
        js.reset();
    }

    // Describes a page of results that the service found (JOPL-0213): rows {id, parent_id, title,
    // body, markup_language}, as the index describes its own. `more` is whether more pages follow.
    void describeRows(int channel, int generation, const QString &term, const QVariantList &rows, int offset, bool more)
    {
        if (stale(channel, generation) || !scripts())
            return;
        const auto query = js->call(u"indexQuery"_s, {term});
        const auto text = query.isObject() ? query.property(u"text"_s).toString() : QString();
        const bool tag = query.isObject() && !query.property(u"tag"_s).toString().isEmpty();
        QVariantList notes;
        for (const auto &value : rows) {
            const auto row = value.toMap();
            const auto title = row.value(u"title"_s).toString();
            const bool titleMatch = !tag && !text.isEmpty() && js->call(u"indexedText"_s, {title}).toString().contains(text);
            QJSValue readable(QJSValue::UndefinedValue), ranges(QJSValue::UndefinedValue);
            if (row.value(u"body"_s).typeId() == QMetaType::QString) {
                const auto indexed = js->call(u"indexEntry"_s, {row.value(u"body"_s).toString(), row.value(u"markup_language"_s, 1).toInt()});
                if (indexed.isObject()) {
                    readable = indexed.property(u"text"_s);
                    ranges = indexed.property(u"code"_s);
                }
            }
            const auto described = js->call(u"describeResult"_s, {term, title, titleMatch, readable, ranges});
            notes.append(QVariantMap{
                {u"kind"_s, u"note"_s},
                {u"id"_s, row.value(u"id"_s)},
                {u"notebookId"_s, row.value(u"parent_id"_s)},
                {u"title"_s, title},
                {u"titleMatch"_s, titleMatch},
                {u"excerpt"_s, described.property(u"excerpt"_s).toString()},
                {u"matchRanges"_s,
                 QVariantMap{{u"title"_s, described.property(u"titleRanges"_s).toVariant()},
                             {u"excerpt"_s, described.property(u"excerptRanges"_s).toVariant()}}},
            });
        }
        if (stale(channel, generation))
            return;
        const int total = offset + int(notes.size()) + (more ? 1 : 0);
        Q_EMIT resultsReady(generation, term, notes, offset, total, false);
    }

Q_SIGNALS:
    void opened(int session, bool ok);
    void resultsReady(int generation, const QString &term, const QVariantList &notes, int offset, int total, bool titlesOnly);

private:
    struct Hit {
        int position;
        bool titleMatch;
        double rank;
    };

    QString connection;
    std::shared_ptr<Latest> latest;
    int current = 0;
    bool isOpen = false;
    std::unique_ptr<SearchScripts> js;
    // The notes to search, in order, and their titles as the index compares them.
    QStringList ids;
    QStringList parents;
    QStringList titles;
    QStringList folded;
    QHash<QString, int> position;
    // The ordered results of the last search of each channel, for its later pages.
    struct Results {
        int generation = -1;
        QString term;
        bool titlesOnly = false;
        QList<Hit> hits;
    };
    std::array<Results, SearchIndex::ChannelCount> searches;

    bool stale(int channel, int generation) const
    {
        return generation != (*latest)[channel].load();
    }

    bool scripts()
    {
        if (!js)
            js = std::make_unique<SearchScripts>();
        return js->ok;
    }

    // Ranks of the notes whose `columns` hold `text`, by note position. Returns nothing when a
    // newer search starts.
    std::optional<QHash<int, double>> ranked(int channel, const QString &columns, const QString &text, const QString &weights)
    {
        QHash<int, double> found;
        QSqlQuery query(QSqlDatabase::database(connection, false));
        query.setForwardOnly(true);
        query.prepare(u"SELECT n.id, bm25(notes_fts, "_s + weights + u") FROM notes_fts JOIN notes n ON n.rowid = notes_fts.rowid WHERE notes_fts MATCH ?"_s);
        query.addBindValue(phrase(columns, text));
        if (!query.exec()) {
            qWarning("Search index: %s", qPrintable(query.lastError().text()));
            return found;
        }
        for (int row = 0; query.next(); ++row) {
            if (row % cancelCheck == 0 && stale(channel, searches[channel].generation))
                return std::nullopt;
            const auto at = position.constFind(query.value(0).toString());
            if (at != position.cend())
                found.insert(*at, query.value(1).toDouble());
        }
        return found;
    }

    // The notes whose prose or code holds `text`, for a term too short for trigrams.
    std::optional<QHash<int, double>> scanned(int channel, const QString &text)
    {
        QHash<int, double> found;
        QSqlQuery query(QSqlDatabase::database(connection, false));
        query.setForwardOnly(true);
        query.prepare(u"SELECT id FROM notes WHERE instr(prose, ?) > 0 OR instr(code, ?) > 0 LIMIT "_s + QString::number(shortTermLimit));
        query.addBindValue(text);
        query.addBindValue(text);
        if (!query.exec()) {
            qWarning("Search index: %s", qPrintable(query.lastError().text()));
            return found;
        }
        for (int row = 0; query.next(); ++row) {
            if (row % cancelCheck == 0 && stale(channel, searches[channel].generation))
                return std::nullopt;
            const auto at = position.constFind(query.value(0).toString());
            if (at != position.cend())
                found.insert(*at, std::numeric_limits<double>::infinity());
        }
        return found;
    }

    // Finds the ordered results of `text`, or of the whole tag `tag`, for `channel`. Returns false
    // when a newer search starts.
    bool find(int channel, const QString &text, const QString &tag)
    {
        QSet<int> inTitle;
        if (tag.isEmpty()) {
            for (int index = 0; index < folded.size(); ++index) {
                if (index % (cancelCheck * 16) == 0 && stale(channel, searches[channel].generation))
                    return false;
                if (folded[index].contains(text))
                    inTitle.insert(index);
            }
        }
        QHash<int, double> ranks, body;
        if (isOpen && !tag.isEmpty()) {
            const auto tagged = ranked(channel, u"tags"_s, tag, u"0.0, 0.0, 0.0, 1.0"_s);
            if (!tagged)
                return false;
            body = *tagged;
        } else if (isOpen && text.toUcs4().size() >= 3) {
            const auto all = ranked(channel, u"title prose code"_s, text, u"10.0, 1.0, 0.5, 0.0"_s);
            const auto inBody = all ? ranked(channel, u"prose code"_s, text, u"10.0, 1.0, 0.5, 0.0"_s) : std::nullopt;
            if (!inBody)
                return false;
            ranks = *all;
            body = *inBody;
        } else if (isOpen) {
            const auto inBody = scanned(channel, text);
            if (!inBody)
                return false;
            body = *inBody;
        }
        const auto rankOf = [&](int index) {
            const auto found = ranks.constFind(index);
            if (found != ranks.cend())
                return *found;
            const auto inBody = body.constFind(index);
            return inBody != body.cend() ? *inBody : std::numeric_limits<double>::infinity();
        };
        QList<Hit> titled, bodyOnly;
        for (const int index : std::as_const(inTitle))
            titled.append({index, true, rankOf(index)});
        for (auto at = body.cbegin(); at != body.cend(); ++at) {
            if (!inTitle.contains(at.key()))
                bodyOnly.append({at.key(), false, rankOf(at.key())});
        }
        // bm25() is lower for a better match; equal ranks keep the note order.
        const auto order = [](const Hit &left, const Hit &right) {
            return left.rank != right.rank ? left.rank < right.rank : left.position < right.position;
        };
        std::sort(titled.begin(), titled.end(), order);
        std::sort(bodyOnly.begin(), bodyOnly.end(), order);
        searches[channel].hits = titled + bodyOnly;
        return true;
    }

    void page(int channel, int offset, int count)
    {
        const auto &last = searches[channel];
        const int generation = last.generation;
        QVariantList notes;
        QSqlQuery text(QSqlDatabase::database(connection, false));
        if (isOpen)
            text.prepare(u"SELECT readable, ranges FROM notes WHERE id = ?"_s);
        const auto end = std::min<qsizetype>(last.hits.size(), qsizetype(offset) + std::max(0, count));
        for (auto index = qsizetype(std::max(0, offset)); index < end; ++index) {
            if (stale(channel, generation))
                return;
            const auto &hit = last.hits[index];
            const auto id = ids[hit.position];
            QJSValue readable(QJSValue::UndefinedValue), ranges(QJSValue::UndefinedValue);
            if (isOpen) {
                text.bindValue(0, id);
                if (text.exec() && text.next()) {
                    readable = text.value(0).toString();
                    ranges = text.value(1).toString();
                }
            }
            const auto described = js->call(u"describeResult"_s, {last.term, titles[hit.position], hit.titleMatch, readable, ranges});
            notes.append(QVariantMap{
                {u"kind"_s, u"note"_s},
                {u"id"_s, id},
                {u"notebookId"_s, parents[hit.position]},
                {u"title"_s, titles[hit.position]},
                {u"titleMatch"_s, hit.titleMatch},
                {u"excerpt"_s, described.property(u"excerpt"_s).toString()},
                {u"matchRanges"_s,
                 QVariantMap{{u"title"_s, described.property(u"titleRanges"_s).toVariant()},
                             {u"excerpt"_s, described.property(u"excerptRanges"_s).toVariant()}}},
            });
        }
        Q_EMIT resultsReady(generation, last.term, notes, offset, int(last.hits.size()), last.titlesOnly);
    }

    void closeDatabase()
    {
        isOpen = false;
        for (auto &search : searches)
            search = {};
        if (QSqlDatabase::contains(connection)) {
            QSqlDatabase::database(connection, false).close();
            QSqlDatabase::removeDatabase(connection);
        }
    }
};

SearchIndex::SearchIndex(LibraryModel *notes, const QString &directory, QObject *parent)
    : QObject(parent)
    , rows(notes)
    , folder(directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/search"_s : directory)
    , latest(std::make_shared<std::array<std::atomic<int>, ChannelCount>>())
{
    const auto name = u"faristol-search-"_s + QString::number(quintptr(this), 16);
    writer = new IndexWriter(name + u"-writer"_s);
    reader = new IndexReader(name + u"-reader"_s, latest);
    writer->moveToThread(&writerThread);
    reader->moveToThread(&readerThread);
    writerThread.setObjectName(u"Faristol search index"_s);
    readerThread.setObjectName(u"Faristol search"_s);

    connect(writer, &IndexWriter::opened, this, [this](int opened, bool ok) {
        if (opened != session)
            return;
        if (!ok) {
            qWarning("Search index: the index could not open; search finds note titles only");
            stopDeferring();
            return;
        }
        const auto file = writerFile;
        QMetaObject::invokeMethod(reader, [reader = reader, opened, file]() {
            reader->open(opened, file);
        });
    });
    connect(reader, &IndexReader::opened, this, [this](int opened, bool ok) {
        if (opened != session)
            return;
        setReady(ok);
        stopDeferring();
        if (ok)
            Q_EMIT changed();
    });
    openWait.setSingleShot(true);
    openWait.setInterval(openWaitLimit);
    connect(&openWait, &QTimer::timeout, this, &SearchIndex::stopDeferring);
    connect(writer, &IndexWriter::updated, this, [this](int updated) {
        if (updated == session)
            Q_EMIT changed();
    });
    connect(writer, &IndexWriter::flushed, this, [this](int flushed, int token) {
        const auto done = flushes.take(token);
        if (flushed == session && done)
            done();
    });
    connect(reader, &IndexReader::resultsReady, this, &SearchIndex::resultsReady);
    connect(rows, &LibraryModel::revisionChanged, this, [this]() {
        if (!noteOrder)
            noteRowsChanged();
    });
    writerThread.start();
    readerThread.start();
}

void SearchIndex::setNoteOrder(std::function<int(int)> sourceRow)
{
    noteOrder = std::move(sourceRow);
    noteRowsChanged();
}

void SearchIndex::noteRowsChanged()
{
    notesChanged = true;
    // Pages arriving from remote search do not change the search results.
    if (!service)
        Q_EMIT changed();
}

SearchIndex::~SearchIndex()
{
    // The service outlives the index, and drops the answers of the searches it cancels.
    if (service) {
        for (int channel = 0; channel < ChannelCount; ++channel)
            service->cancelRemoteSearch(channel);
    }
    for (auto &channel : *latest)
        channel.store(-1);
    if (stamps)
        stamps->finish({});
    QMetaObject::invokeMethod(writer, &IndexWriter::shutdown, Qt::BlockingQueuedConnection);
    QMetaObject::invokeMethod(reader, &IndexReader::shutdown, Qt::BlockingQueuedConnection);
    writerThread.quit();
    readerThread.quit();
    writerThread.wait();
    readerThread.wait();
    delete writer;
    delete reader;
}

bool SearchIndex::ready() const
{
    return isReady;
}

bool SearchIndex::remote() const
{
    return service;
}

QString SearchIndex::bodyMatchExcerpt(const QString &term, const QString &body, int markup)
{
    if (!excerptScripts)
        excerptScripts = std::make_unique<SearchScripts>();
    if (!excerptScripts->ok)
        return {};
    const auto indexed = excerptScripts->call(u"indexEntry"_s, {body, markup});
    const auto text = indexed.property(u"text"_s);
    // A literal match can consist of Markdown syntax discarded by the reader.
    if (!text.toString().contains(term, Qt::CaseInsensitive))
        return {};
    return excerptScripts->call(u"describeResult"_s, {term, QString(), false, text, indexed.property(u"code"_s)}).property(u"excerpt"_s).toString();
}

void SearchIndex::setRemote(RemoteSearch *search)
{
    if (search == service)
        return;
    for (int channel = 0; channel < ChannelCount; ++channel) {
        cancel(channel);
        terms[channel].clear();
    }
    service = search;
    Q_EMIT remoteChanged();
}

void SearchIndex::searchService(int channel, int generation, const QString &term, int offset, int count)
{
    service->searchRemote(channel, term, offset, count, [this, channel, generation, term, offset](const QVariantList &found, bool more) {
        if ((*latest)[channel].load() != generation)
            return;
        QMetaObject::invokeMethod(reader, [reader = reader, channel, generation, term, found, offset, more]() {
            reader->describeRows(channel, generation, term, found, offset, more);
        });
    });
}

void SearchIndex::setReady(bool value)
{
    if (isReady == value)
        return;
    isReady = value;
    Q_EMIT readyChanged();
}

std::shared_ptr<const IndexStamps> SearchIndex::open(const QString &name, const QStringList &ids)
{
    close();
    writerFile = name.isEmpty() || folder.isEmpty() ? QString() : QDir(folder).filePath(name + u".sqlite"_s);
    stamps = std::make_shared<IndexStamps>();
    deferring = true;
    openWait.start();
    QMetaObject::invokeMethod(writer, [writer = writer, opened = session, file = writerFile, ids, stamps = stamps]() {
        writer->open(opened, file, ids, stamps);
    });
    return stamps;
}

void SearchIndex::close()
{
    ++session;
    flushes.clear();
    if (stamps)
        stamps->finish({});
    stamps.reset();
    setReady(false);
    stopDeferring();
    QMetaObject::invokeMethod(reader, &IndexReader::close);
    QMetaObject::invokeMethod(writer, &IndexWriter::close);
}

void SearchIndex::removeIndex(const QString &name)
{
    if (name.isEmpty() || folder.isEmpty() || name.contains(u'/') || name.contains(u'\\'))
        return;
    const auto file = QDir(folder).filePath(name + u".sqlite"_s);
    if (file == writerFile) {
        close();
        writerFile.clear();
    }
    // Every close of the file is already queued on both threads. The writer deletes it once the
    // reader has run its queue up to this point, and before any open that comes after this call.
    auto readerDone = std::make_shared<QSemaphore>();
    QMetaObject::invokeMethod(reader, [readerDone]() {
        readerDone->release();
    });
    QMetaObject::invokeMethod(writer, [file, readerDone]() {
        readerDone->acquire();
        for (const auto &suffix : {u""_s, u"-wal"_s, u"-shm"_s, u"-journal"_s})
            QFile::remove(file + suffix);
    });
}

void SearchIndex::write(const QVariantList &entries)
{
    QMetaObject::invokeMethod(writer, [writer = writer, opened = session, entries]() {
        writer->write(opened, entries);
    });
}

void SearchIndex::remove(const QStringList &ids)
{
    QMetaObject::invokeMethod(writer, [writer = writer, opened = session, ids]() {
        writer->remove(opened, ids);
    });
}

void SearchIndex::retitle(const QString &id, const QString &title)
{
    QMetaObject::invokeMethod(writer, [writer = writer, opened = session, id, title]() {
        writer->retitle(opened, id, title);
    });
}

void SearchIndex::flush(std::function<void()> done)
{
    const int token = ++flushCount;
    flushes.insert(token, std::move(done));
    QMetaObject::invokeMethod(writer, [writer = writer, opened = session, token]() {
        writer->flush(opened, token);
    });
}

void SearchIndex::optimize()
{
    QMetaObject::invokeMethod(writer, [writer = writer, opened = session]() {
        writer->optimize(opened);
    });
}

void SearchIndex::notesEdited()
{
    Q_EMIT changed();
}

void SearchIndex::sendNotes()
{
    notesChanged = false;
    const int count = rows->count();
    QStringList ids, parents, titles;
    ids.reserve(count);
    parents.reserve(count);
    titles.reserve(count);
    for (int row = 0; row < count; ++row) {
        const int sourceRow = noteOrder ? noteOrder(row) : row;
        ids.append(rows->id(sourceRow));
        parents.append(rows->parentId(sourceRow));
        titles.append(rows->title(sourceRow));
    }
    QMetaObject::invokeMethod(reader, [reader = reader, ids = std::move(ids), parents = std::move(parents), titles = std::move(titles)]() {
        reader->setNotes(ids, parents, titles);
    });
}

int SearchIndex::search(const QString &term, int count, int channel, const QStringList &scope)
{
    if (channel < 0 || channel >= ChannelCount)
        return 0;
    const int generation = ++generations;
    (*latest)[channel].store(generation);
    if (service) {
        terms[channel] = term;
        if (term.trimmed().isEmpty())
            service->cancelRemoteSearch(channel);
        else
            searchService(channel, generation, term, 0, count);
        return generation;
    }
    const Search request{channel, generation, term, count, scope};
    if (deferring)
        pending[channel] = request;
    else
        send(request);
    return generation;
}

int SearchIndex::cancel(int channel)
{
    if (channel < 0 || channel >= ChannelCount)
        return 0;
    const int generation = ++generations;
    (*latest)[channel].store(generation);
    pending[channel].reset();
    if (service)
        service->cancelRemoteSearch(channel);
    return generation;
}

void SearchIndex::send(const Search &request)
{
    if (notesChanged)
        sendNotes();
    QMetaObject::invokeMethod(reader, [reader = reader, request]() {
        reader->search(request.channel, request.generation, request.term, request.count, request.scope);
    });
}

void SearchIndex::stopDeferring()
{
    deferring = false;
    openWait.stop();
    for (auto &waiting : pending) {
        if (const auto request = std::exchange(waiting, std::nullopt))
            send(*request);
    }
}

void SearchIndex::more(int generation, int offset, int count)
{
    if (service) {
        for (int channel = 0; channel < ChannelCount; ++channel) {
            if ((*latest)[channel].load() == generation && !terms[channel].trimmed().isEmpty())
                searchService(channel, generation, terms[channel], offset, count);
        }
        return;
    }
    QMetaObject::invokeMethod(reader, [reader = reader, generation, offset, count]() {
        reader->more(generation, offset, count);
    });
}

#include "SearchIndex.moc"
