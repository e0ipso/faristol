#include "Library.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <memory>

using namespace Qt::StringLiterals;

namespace
{
bool writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size() && file.flush();
}

QString newUuid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}
}

// Imported notebook covers: Library::removeCoverImage deletes only a cover that
// Library::coverImageUrl accepts, and never a path outside the cover folder.
class LibraryCoverTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void removesImportedCover();
    void removesCoverFolderFile();
    void rejectsOtherIds_data();
    void rejectsOtherIds();
    void rejectsSymlink();

private:
    std::unique_ptr<QTemporaryDir> root;
    QString covers;
};

void LibraryCoverTest::init()
{
    root = std::make_unique<QTemporaryDir>();
    QVERIFY(root->isValid());
    // Library keeps imported covers in "notebook-covers" under its index directory.
    covers = QDir(root->path()).filePath(u"notebook-covers"_s);
}

void LibraryCoverTest::removesImportedCover()
{
    Library library(nullptr, nullptr, root->path());
    QImage image(8, 8, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    const auto original = QDir(root->path()).filePath(u"original.png"_s);
    QVERIFY(image.save(original, "PNG"));

    const auto result = library.importCoverImage(QUrl::fromLocalFile(original));
    const auto id = result.value(u"id"_s).toString();
    QVERIFY2(!id.isEmpty(), qPrintable(result.value(u"error"_s).toString()));
    QCOMPARE(library.importedCovers(), QStringList{id});
    const auto stored = library.coverImageUrl(id).toLocalFile();
    QVERIFY(QFileInfo::exists(stored));

    QCOMPARE(library.removeCoverImage(id), QString());
    QVERIFY(!QFileInfo::exists(stored));
    QVERIFY(library.importedCovers().isEmpty());
    QVERIFY(library.coverImageUrl(id).isEmpty());
    QVERIFY2(QFileInfo::exists(original), "The picked file stays");
    QVERIFY(!library.removeCoverImage(id).isEmpty());
}

void LibraryCoverTest::removesCoverFolderFile()
{
    Library library(nullptr, nullptr, root->path());
    QVERIFY(QDir().mkpath(covers));
    const auto keep = newUuid();
    const auto remove = newUuid();
    QVERIFY(writeFile(QDir(covers).filePath(keep + u".png"_s), "keep"));
    QVERIFY(writeFile(QDir(covers).filePath(remove + u".png"_s), "remove"));

    QCOMPARE(library.removeCoverImage(u"image:"_s + remove), QString());
    QCOMPARE(library.importedCovers(), QStringList{u"image:"_s + keep});
}

void LibraryCoverTest::rejectsOtherIds_data()
{
    QTest::addColumn<QString>("id");
    const auto uuid = u"0f8fad5b-d9cb-469f-a165-70867728950e"_s;
    QTest::newRow("empty") << QString();
    QTest::newRow("no prefix") << uuid;
    QTest::newRow("other prefix") << u"file:"_s + uuid;
    QTest::newRow("prefix only") << u"image:"_s;
    QTest::newRow("not a UUID") << u"image:outside"_s;
    QTest::newRow("braced UUID") << u"image:{"_s + uuid + u"}"_s;
    QTest::newRow("upper-case UUID") << u"image:"_s + uuid.toUpper();
    QTest::newRow("with extension") << u"image:"_s + uuid + u".png"_s;
    QTest::newRow("parent folder") << u"image:../outside"_s;
    QTest::newRow("traversal back into the folder") << u"image:../notebook-covers/"_s + uuid;
    QTest::newRow("absolute path") << u"image:/"_s + uuid;
    QTest::newRow("missing file") << u"image:"_s + newUuid();
}

void LibraryCoverTest::rejectsOtherIds()
{
    QFETCH(QString, id);
    Library library(nullptr, nullptr, root->path());
    QVERIFY(QDir().mkpath(covers));
    const auto uuid = u"0f8fad5b-d9cb-469f-a165-70867728950e"_s;
    const QStringList files{QDir(covers).filePath(uuid + u".png"_s),
                            QDir(covers).filePath(uuid.toUpper() + u".png"_s),
                            QDir(root->path()).filePath(u"outside.png"_s),
                            QDir(covers).filePath(uuid)};
    for (const auto &file : files)
        QVERIFY(writeFile(file, "cover"));

    QVERIFY(!library.removeCoverImage(id).isEmpty());
    for (const auto &file : files)
        QVERIFY2(QFileInfo::exists(file), qPrintable(file));
}

void LibraryCoverTest::rejectsSymlink()
{
    Library library(nullptr, nullptr, root->path());
    QVERIFY(QDir().mkpath(covers));
    const auto target = QDir(root->path()).filePath(u"outside.png"_s);
    QVERIFY(writeFile(target, "outside"));
    const auto uuid = newUuid();
    const auto link = QDir(covers).filePath(uuid + u".png"_s);
    QVERIFY(QFile::link(target, link));
    // A folder with a cover's name is not a cover either.
    const auto folderUuid = newUuid();
    QVERIFY(QDir(covers).mkdir(folderUuid + u".png"_s));

    QVERIFY(!library.removeCoverImage(u"image:"_s + uuid).isEmpty());
    QVERIFY(QFileInfo(link).isSymLink());
    QVERIFY(QFileInfo::exists(target));
    QVERIFY(!library.removeCoverImage(u"image:"_s + folderUuid).isEmpty());
    QVERIFY(QFileInfo(QDir(covers).filePath(folderUuid + u".png"_s)).isDir());
}

QTEST_GUILESS_MAIN(LibraryCoverTest)
#include "librarycovertest.moc"
