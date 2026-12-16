#include "static.h"
#include "test_http_server.h"
#include "yacreader_global.h"
#include "yacreader_http_session_store.h"
#include "yacreader_libraries.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

class ServerV3RoutesTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();
    void versionIsTheVersionOfV3();
    void versionAcceptsOnlyGet();
    void unknownRoutesAreNotFound();
    void v3UsesTheSessionOfV2();
    void folderContentHasTheOrderOfTheDesktop();
    void folderContentOfAMissingFolderIsNotFound();
    void readingListContentHasEveryEntryOfTheListAndItsChildLists();
    void labelContentHasEveryEntry();
    void contentOfAMissingListIsNotFound();
    void readingListsSectionHasTheOrderOfTheSidebar();
    void smartListsSectionHasTheOrderOfTheSidebar();
    void contentOfAMissingListFolderIsNotFound();
    void smartListContentHasTheSearchOrder();
    void coverServesComicFolderAndPlaceholderCovers();
    void coverIsTheFileOnDisk();
    void coverIsRevalidatedWithItsETag();
    void tagsHaveTheOrderOfTheSidebar();
    void recentHasTheComicsAddedInTheLastDays();
    void favoritesHaveTheOrderOfTheList();
    void readingHasTheOpenedComicsThatAreNotRead();
    void searchHasTheFoldersAndTheComicsOfTheDesktopSearch();
    void listItemsAreTheItemsOfTheSections();
    void coversOutsideTheCoversFolderAreNotFound();
    void comicRatingChangesOnlyTheRating();
    void comicRatingOutOfRangeChangesNothing();
    void comicRatingIsNotInV2();
    void comicUpdateOfAMissingComicIsNotFound();
    void folderUpdateChangesTheFolder();
    void wrongFolderUpdateChangesNothing();
    void libraryTypeChangesAllFoldersAndComics();
    void wrongLibraryUpdateChangesNothing();
    void missingComicsHaveTheirListItemAndAllTheirMetadata();
    void missingComicsThatAreNotInTheLibraryAreNotFound();
    void folderInfoHasTheComicsAndPlaceholdersOfTheWholeTree();
    void comicFileIsTheFileOfTheComic();
    void comicFileRangeContinuesADownload();
    void comicFileWithoutAFileIsNotFound();
    void comicFileRangeOfAnotherVersionSendsTheWholeFile();

private:
    bool exec(const QString &sql);
    void saveCover(const QString &path, const QSize &size);
    QJsonArray items(const QString &path);
    std::unique_ptr<QTemporaryDir> root;
    QString libraryPath;
    int libraryId = -1;
    std::unique_ptr<TestHttpServer> server;
};

static const QString libraryName = "Server v3 routes";

void ServerV3RoutesTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    root = std::make_unique<QTemporaryDir>();
    QVERIFY(root->isValid());
    libraryPath = QDir::cleanPath(root->filePath("library"));
    libraryId = createTestLibrary(libraryName, libraryPath);
    QVERIFY(libraryId >= 0);

    QVERIFY(exec("INSERT INTO folder (id, parentId, name, path) VALUES (2, 1, 'Series', '/Series'), "
                 "(3, 2, 'A sub', '/Series/A sub'), (4, 2, 'b sub', '/Series/b sub'), (5, 2, 'a sub', '/Series/a sub')"));
    QVERIFY(exec("INSERT INTO comic_info (id, hash, number, title, series, numPages) VALUES "
                 "(1, 'hash-1', '10', 'Ten', 'Beta', 20), (2, 'hash-2', '2', 'Two', 'Beta', 20), (3, 'hash-3', NULL, NULL, 'Alpha', 20), (4, 'hash-4', '1', 'Deleted', NULL, 20)"));
    QVERIFY(exec("INSERT INTO comic (id, parentId, comicInfoId, fileName, path) VALUES "
                 "(1, 2, 1, 'c1.cbz', '/Series/c1.cbz'), (2, 2, 2, 'c2.cbz', '/Series/c2.cbz'), (3, 2, 3, 'c3.cbz', '/Series/c3.cbz')"));
    QVERIFY(exec("INSERT INTO placeholder (id, series, number, coverKey) VALUES (1, 'Series', '3', 'key-1'), (2, 'Series', NULL, NULL)"));
    QVERIFY(exec("INSERT INTO folder_placeholder (folder_id, placeholder_id) VALUES (2, 1), (2, 2)"));
    // child lists in their manual order: 3, then 2
    QVERIFY(exec("INSERT INTO reading_list (id, parentId, ordering, name) VALUES (1, NULL, 0, 'List'), (2, 1, 1, 'Second child'), (3, 1, 0, 'First child')"));
    QVERIFY(exec("INSERT INTO reading_list_entry (id, reading_list_id, ordering, comic_info_id, placeholder_id, last_known_name, last_known_path) VALUES "
                 "(1, 1, 0, 2, NULL, NULL, NULL), (2, 1, 1, NULL, 1, NULL, NULL), (3, 1, 2, 4, NULL, 'c4.cbz', '/Series/c4.cbz'), (4, 1, 3, 1, NULL, NULL, NULL), "
                 "(5, 1, 4, 2, NULL, NULL, NULL), (6, 2, 0, NULL, 2, NULL, NULL), (7, 3, 0, 3, NULL, NULL, NULL)"));
    QVERIFY(exec("INSERT INTO reading_list_folder (id, parent_id, name, ordering) VALUES (1, NULL, 'Marvel', 0), (2, NULL, 'dc', 1), (3, 1, 'Events', 0)"));
    // equal names without case: the last one loaded comes first, as in the sidebar
    QVERIFY(exec("INSERT INTO reading_list (id, parentId, ordering, name, folder_id) VALUES (4, NULL, 0, 'Zeta', NULL), (5, NULL, 0, 'alpha', 1), (6, NULL, 0, 'batman', NULL), (7, NULL, 0, 'Batman', NULL)"));
    QVERIFY(exec("INSERT INTO reading_list_entry (id, reading_list_id, ordering, comic_info_id) VALUES (8, 5, 0, 4)"));
    QVERIFY(exec("INSERT INTO smart_list_folder (id, parent_id, name, ordering) VALUES (1, NULL, 'Saved', 0)"));
    QVERIFY(exec("INSERT INTO smart_list (id, name, query, ordering, folder_id) VALUES (1, 'Unread', 'read:false', 0, NULL), (2, 'rated', 'rating>=4', 0, 1), (3, 'Broken', 'series:(batman', 0, NULL)"));
    QVERIFY(exec("INSERT INTO label (id, name, color, ordering) VALUES (1, 'Tag', 'red', 0), (2, 'Empty', 'blue', 1), (3, 'apple', 'red', 0)"));
    QVERIFY(exec("INSERT INTO label_entry (id, label_id, ordering, comic_info_id, placeholder_id) VALUES (1, 1, 0, 4, NULL), (2, 1, 1, NULL, 1), (3, 1, 2, 1, NULL)"));

    const auto dataPath = YACReader::LibraryPaths::libraryDataPath(libraryPath);
    saveCover(YACReader::LibraryPaths::coverPathFromLibraryDataPath(dataPath, "hash-2"), { 60, 80 });
    saveCover(YACReader::LibraryPaths::coverPathFromLibraryDataPath(dataPath, "hash-4"), { 64, 96 });
    saveCover(YACReader::LibraryPaths::customFolderCoverPathFromDataPath(dataPath, "3"), { 50, 50 });
    saveCover(YACReader::LibraryPaths::placeholderCoverPathFromDataPath(dataPath, "key-1"), { 30, 40 });

    server = std::make_unique<TestHttpServer>(root->path());
    QVERIFY(server->isListening());
}

void ServerV3RoutesTest::cleanupTestCase()
{
    server.reset();
    YACReaderLibraries libraries;
    libraries.load();
    libraries.remove(libraryName);
    libraries.save();
    root.reset();
}

void ServerV3RoutesTest::versionIsTheVersionOfV3()
{
    for (const auto &path : { QString("/v3/version"), QString("/v3/version/") }) {
        const auto answer = server->request("GET", path);
        QCOMPARE(answer.status, 200);
        QCOMPARE(answer.body, QByteArray("3.3"));
    }
    QCOMPARE(server->request("GET", "/v2/version").body, QByteArray("2.3"));
}

void ServerV3RoutesTest::versionAcceptsOnlyGet()
{
    for (const auto &method : { QByteArray("POST"), QByteArray("PATCH"), QByteArray("PUT"), QByteArray("DELETE") })
        QCOMPARE(server->request(method, "/v3/version").status, 405);
}

void ServerV3RoutesTest::unknownRoutesAreNotFound()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    // the routes that stay in v2 are not in v3
    for (const auto &path : { QString("/v3"), QString("/v3/"), QString("/v3/versions"), QString("/v3/libraries"),
                              library + "/comic/1/fullinfo", QString("/v3/library/77/folder/1/content") }) {
        const auto answer = server->request("GET", path);
        QCOMPARE(answer.status, 404);
        QCOMPARE(answer.body, QByteArray("404 not found"));
    }
}

void ServerV3RoutesTest::v3UsesTheSessionOfV2()
{
    const QByteArray token = "v3-session-token";
    QVERIFY(Static::yacreaderSessionStore->getYACReaderSessionHttpSession(token) == nullptr);
    QCOMPARE(server->request("GET", "/v3/version", { }, { { "x-request-id", token } }).status, 200);
    const auto session = Static::yacreaderSessionStore->getYACReaderSessionHttpSession(token);
    QVERIFY(session != nullptr);

    QCOMPARE(server->request("GET", "/v2/version", { }, { { "x-request-id", token } }).status, 200);
    QCOMPARE(Static::yacreaderSessionStore->getYACReaderSessionHttpSession(token), session);
}

bool ServerV3RoutesTest::exec(const QString &sql)
{
    return execInLibrary(libraryPath, sql);
}

void ServerV3RoutesTest::saveCover(const QString &path, const QSize &size)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    QVERIFY(image.save(path, "JPG"));
}

QJsonArray ServerV3RoutesTest::items(const QString &path)
{
    const auto answer = server->request("GET", path);
    if (answer.status != 200 || answer.contentType != "application/json")
        qWarning() << path << answer.status << answer.contentType;
    return QJsonDocument::fromJson(answer.body).array();
}

static QStringList itemKeys(const QJsonArray &items)
{
    QStringList keys;
    for (const auto &item : items) {
        const auto object = item.toObject();
        const auto type = object.value("type").toString();
        const auto id = type == "placeholder" ? "placeholder_id" : (type == "deleted_comic" ? "comic_info_id" : "id");
        auto key = type + " " + object.value(id).toString();
        if (object.contains("entry_id"))
            key += " entry " + object.value("entry_id").toString();
        if (object.contains("reading_list_id"))
            key += " list " + object.value("reading_list_id").toString();
        keys.append(key);
    }
    return keys;
}

// subfolders by name, as the folders tree; then comics and placeholders by number, numbered first, then file name
void ServerV3RoutesTest::folderContentHasTheOrderOfTheDesktop()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto content = items(library + "/folder/2/content");
    QCOMPARE(itemKeys(content), QStringList({ "folder 3", "folder 5", "folder 4", "comic 2", "placeholder 1", "comic 1", "placeholder 2", "comic 3" }));

    const auto placeholder = content.at(4).toObject();
    QCOMPARE(placeholder.value("parent_id").toString(), QString("2"));
    QCOMPARE(placeholder.value("cover").toString(), QString("/placeholders/key-1.jpg"));
    QCOMPARE(placeholder.value("library_id").toString(), QString::number(libraryId));
    QVERIFY(!content.at(6).toObject().contains("cover"));
    QCOMPARE(content.at(3).toObject().value("file_name").toString(), QString("c2.cbz"));

    QCOMPARE(itemKeys(items(library + "/folder/1/content")), QStringList({ "folder 2" }));
    QCOMPARE(itemKeys(items(library + "/folder/4/content")), QStringList());
    QCOMPARE(server->request("POST", library + "/folder/2/content").status, 405);
}

void ServerV3RoutesTest::folderContentOfAMissingFolderIsNotFound()
{
    QCOMPARE(server->request("GET", QString("/v3/library/%1/folder/99/content").arg(libraryId)).status, 404);
    QCOMPARE(server->request("GET", "/v3/library/77/folder/2/content").status, 404);
}

// a repeated comic is one item for each entry; the child lists follow in their order, flat
void ServerV3RoutesTest::readingListContentHasEveryEntryOfTheListAndItsChildLists()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto content = items(library + "/reading_list/1/content");
    QCOMPARE(itemKeys(content), QStringList({ "comic 2 entry 1 list 1", "placeholder 1 entry 2 list 1", "deleted_comic 4 entry 3 list 1", "comic 1 entry 4 list 1", "comic 2 entry 5 list 1", "comic 3 entry 7 list 3", "placeholder 2 entry 6 list 2" }));
    const auto deleted = content.at(2).toObject();
    QCOMPARE(deleted.value("last_known_name").toString(), QString("c4.cbz"));
    QCOMPARE(deleted.value("hash").toString(), QString("hash-4"));
    QCOMPARE(deleted.value("title").toString(), QString("Deleted"));
    QVERIFY(!deleted.contains("id"));
    QCOMPARE(content.at(1).toObject().value("cover").toString(), QString("/placeholders/key-1.jpg"));

    QCOMPARE(itemKeys(items(library + "/reading_list/2/content")), QStringList({ "placeholder 2 entry 6 list 2" }));
    QCOMPARE(server->request("POST", library + "/reading_list/1/content").status, 405);
}

void ServerV3RoutesTest::labelContentHasEveryEntry()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    QCOMPARE(itemKeys(items(library + "/tag/1/content")), QStringList({ "deleted_comic 4 entry 1", "placeholder 1 entry 2", "comic 1 entry 3" }));
    QCOMPARE(itemKeys(items(library + "/tag/2/content")), QStringList());
}

void ServerV3RoutesTest::contentOfAMissingListIsNotFound()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    QCOMPARE(server->request("GET", library + "/reading_list/99/content").status, 404);
    QCOMPARE(server->request("GET", library + "/tag/99/content").status, 404);
    QCOMPARE(server->request("GET", "/v3/library/77/reading_list/1/content").status, 404);
    QCOMPARE(server->request("GET", library + "/smart_list/99/content").status, 404);
    QCOMPARE(server->request("GET", "/v3/library/77/smart_list/1/content").status, 404);
}

// the folders, then the top level lists, each group by name; child lists are only in the content of their parent
void ServerV3RoutesTest::readingListsSectionHasTheOrderOfTheSidebar()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto top = items(library + "/reading_lists");
    QCOMPARE(itemKeys(top), QStringList({ "reading_list_folder 2", "reading_list_folder 1", "reading_list 7", "reading_list 6", "reading_list 1", "reading_list 4" }));
    QCOMPARE(top.at(0).toObject().value("folder_name").toString(), QString("dc"));
    QVERIFY(!top.at(0).toObject().contains("parent_id"));
    const auto list = top.at(4).toObject();
    QCOMPARE(list.value("reading_list_name").toString(), QString("List"));
    QCOMPARE(list.value("first_comic_hash").toString(), QString("hash-2"));
    QCOMPARE(list.value("library_id").toString(), QString::number(libraryId));
    QVERIFY(!list.contains("folder_id"));
    QVERIFY(!top.at(5).toObject().contains("first_comic_hash"));
    QCOMPARE(items(library + "/reading_lists/"), top);

    const auto marvel = items(library + "/reading_list_folder/1/content");
    QCOMPARE(itemKeys(marvel), QStringList({ "reading_list_folder 3", "reading_list 5" }));
    QCOMPARE(marvel.at(0).toObject().value("parent_id").toString(), QString("1"));
    QCOMPARE(marvel.at(1).toObject().value("folder_id").toString(), QString("1"));
    QCOMPARE(marvel.at(1).toObject().value("first_comic_hash").toString(), QString("hash-4"));
    QCOMPARE(itemKeys(items(library + "/reading_list_folder/3/content")), QStringList());
    QCOMPARE(server->request("POST", library + "/reading_lists").status, 405);
}

void ServerV3RoutesTest::smartListsSectionHasTheOrderOfTheSidebar()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto top = items(library + "/smart_lists");
    QCOMPARE(itemKeys(top), QStringList({ "smart_list_folder 1", "smart_list 3", "smart_list 1" }));
    QCOMPARE(top.at(0).toObject().value("folder_name").toString(), QString("Saved"));
    QCOMPARE(top.at(2).toObject().value("smart_list_name").toString(), QString("Unread"));
    QVERIFY(!top.at(2).toObject().contains("folder_id"));

    const auto saved = items(library + "/smart_list_folder/1/content");
    QCOMPARE(itemKeys(saved), QStringList({ "smart_list 2" }));
    QCOMPARE(saved.at(0).toObject().value("folder_id").toString(), QString("1"));
    QCOMPARE(server->request("POST", library + "/smart_list_folder/1/content").status, 405);
}

void ServerV3RoutesTest::contentOfAMissingListFolderIsNotFound()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    QCOMPARE(server->request("GET", library + "/reading_list_folder/99/content").status, 404);
    // the ids of the two kinds of folders are in two tables
    QCOMPARE(server->request("GET", library + "/smart_list_folder/3/content").status, 404);
    QCOMPARE(server->request("GET", "/v3/library/77/reading_lists").status, 404);
    QCOMPARE(server->request("GET", "/v3/library/77/smart_list_folder/1/content").status, 404);
}

// comics with a file only, by series, volume, number, and file name; the folder order has no series
void ServerV3RoutesTest::smartListContentHasTheSearchOrder()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto content = items(library + "/smart_list/1/content");
    QCOMPARE(itemKeys(content), QStringList({ "comic 3", "comic 2", "comic 1" }));
    QCOMPARE(content.at(1).toObject().value("file_name").toString(), QString("c2.cbz"));
    QCOMPARE(itemKeys(items(library + "/smart_list/2/content")), QStringList());
    // a query that cannot be parsed has no comics, as in the desktop
    const auto broken = server->request("GET", library + "/smart_list/3/content");
    QCOMPARE(broken.status, 200);
    QCOMPARE(broken.body, QByteArray("[]"));
    QCOMPARE(server->request("POST", library + "/smart_list/1/content").status, 405);
}

// by color, then by name in natural order without case; v2 sorts by name with SQL ("Tag" before "apple")
void ServerV3RoutesTest::tagsHaveTheOrderOfTheSidebar()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto tags = items(library + "/tags");
    QCOMPARE(itemKeys(tags), QStringList({ "label 3", "label 1", "label 2" }));
    QCOMPARE(tags.at(0).toObject().value("label_name").toString(), QString("apple"));
    QCOMPARE(tags.at(2).toObject().value("color_id").toInt(), 1);
    QCOMPARE(items(library + "/tags/"), tags);
    QCOMPARE(server->request("GET", "/v3/library/77/tags").status, 404);
    QCOMPARE(server->request("POST", library + "/tags").status, 405);
}

// comics with a file only, the newest first
void ServerV3RoutesTest::recentHasTheComicsAddedInTheLastDays()
{
    const auto now = QDateTime::currentSecsSinceEpoch();
    QVERIFY(exec(QString("UPDATE comic_info SET added = CASE id WHEN 1 THEN %1 WHEN 2 THEN %2 WHEN 3 THEN %3 ELSE %4 END").arg(now - 2 * 86400).arg(now - 10 * 86400).arg(now - 3600).arg(now)));
    const auto library = QString("/v3/library/%1").arg(libraryId);
    QCOMPARE(itemKeys(items(library + "/recent")), QStringList({ "comic 3", "comic 1" }));
    QCOMPARE(itemKeys(items(library + "/recent/?days=30")), QStringList({ "comic 3", "comic 1", "comic 2" }));
    QCOMPARE(itemKeys(items(library + "/recent?days=1")), QStringList({ "comic 3" }));
    for (const auto &days : { QString("0"), QString("-1"), QString("abc"), QString(""), QString("99999999999") }) {
        const auto answer = server->request("GET", library + "/recent?days=" + days);
        QCOMPARE(answer.status, 400);
        QCOMPARE(answer.body, QByteArray("400 bad request"));
    }
    QCOMPARE(server->request("GET", "/v3/library/77/recent").status, 404);
    QCOMPARE(server->request("POST", library + "/recent").status, 405);
}

void ServerV3RoutesTest::favoritesHaveTheOrderOfTheList()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    QCOMPARE(itemKeys(items(library + "/favs")), QStringList());

    QVERIFY(exec("INSERT INTO comic_default_reading_list (comic_id, default_reading_list_id, ordering) VALUES (2, 1, 1), (3, 1, 0)"));
    const auto favorites = items(library + "/favs/");
    QCOMPARE(itemKeys(favorites), QStringList({ "comic 3", "comic 2" }));
    QCOMPARE(favorites.at(1).toObject().value("series").toString(), QString("Beta"));
    QCOMPARE(favorites.at(1).toObject().value("title").toString(), QString("Two"));
    QCOMPARE(favorites.at(1).toObject().value("universal_number").toString(), QString("2"));
    QVERIFY(exec("DELETE FROM comic_default_reading_list"));

    QCOMPARE(server->request("GET", "/v3/library/77/favs").status, 404);
    QCOMPARE(server->request("POST", library + "/favs").status, 405);
}

void ServerV3RoutesTest::readingHasTheOpenedComicsThatAreNotRead()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    QCOMPARE(itemKeys(items(library + "/reading")), QStringList());

    QVERIFY(exec("UPDATE comic_info SET hasBeenOpened = 1, read = 0, lastTimeOpened = 100 WHERE id = 1"));
    QVERIFY(exec("UPDATE comic_info SET hasBeenOpened = 1, read = 0, lastTimeOpened = 300 WHERE id = 2"));
    QVERIFY(exec("UPDATE comic_info SET hasBeenOpened = 1, read = 1, lastTimeOpened = 200 WHERE id = 3"));
    const auto reading = items(library + "/reading/");
    QCOMPARE(itemKeys(reading), QStringList({ "comic 2", "comic 1" }));
    QCOMPARE(reading.at(0).toObject().value("series").toString(), QString("Beta"));
    QCOMPARE(reading.at(0).toObject().value("title").toString(), QString("Two"));
    QCOMPARE(reading.at(0).toObject().value("universal_number").toString(), QString("2"));
    QVERIFY(exec("UPDATE comic_info SET hasBeenOpened = 0, read = 0, lastTimeOpened = NULL"));

    QCOMPARE(server->request("GET", "/v3/library/77/reading").status, 404);
    QCOMPARE(server->request("POST", library + "/reading").status, 405);
}

void ServerV3RoutesTest::searchHasTheFoldersAndTheComicsOfTheDesktopSearch()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto search = [&](const QByteArray &body) {
        const auto answer = server->request("POST", library + "/search", body);
        if (answer.status != 200 || answer.contentType != "application/json")
            qWarning() << body << answer.status << answer.contentType;
        return QJsonDocument::fromJson(answer.body).array();
    };

    // the folder of the comics that match, then the comics by series, volume, and number
    const auto results = search("{\"query\":\"beta\"}");
    QCOMPARE(itemKeys(results), QStringList({ "folder 2", "comic 2", "comic 1" }));
    QCOMPARE(results.at(1).toObject().value("series").toString(), QString("Beta"));
    QCOMPARE(results.at(1).toObject().value("title").toString(), QString("Two"));
    QCOMPARE(results.at(1).toObject().value("universal_number").toString(), QString("2"));
    // a query that cannot be parsed and a body without a query have no results
    QCOMPARE(itemKeys(search("{\"query\":\"series:(batman\"}")), QStringList());
    QCOMPARE(itemKeys(search("{}")), QStringList());
    QCOMPARE(itemKeys(search("")), QStringList());

    QCOMPARE(server->request("POST", "/v3/library/77/search", "{\"query\":\"beta\"}").status, 404);
    QCOMPARE(server->request("GET", library + "/search").status, 405);
}

static QJsonObject itemObject(TestHttpServer &server, const QString &path)
{
    const auto answer = server.request("GET", path);
    if (answer.status != 200 || answer.contentType != "application/json")
        qWarning() << path << answer.status << answer.contentType;
    return QJsonDocument::fromJson(answer.body).object();
}

// the same objects as in the sections, so a page with a URL can show its name and walk up its folders
void ServerV3RoutesTest::listItemsAreTheItemsOfTheSections()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto readingLists = items(library + "/reading_lists");
    QCOMPARE(itemObject(*server, library + "/reading_list/1"), readingLists.at(4).toObject());
    QCOMPARE(itemObject(*server, library + "/reading_list_folder/2/"), readingLists.at(0).toObject());
    const auto marvel = items(library + "/reading_list_folder/1/content");
    QCOMPARE(itemObject(*server, library + "/reading_list_folder/3"), marvel.at(0).toObject());
    QCOMPARE(itemObject(*server, library + "/reading_list/5"), marvel.at(1).toObject());
    const auto saved = items(library + "/smart_list_folder/1/content");
    QCOMPARE(itemObject(*server, library + "/smart_list/2"), saved.at(0).toObject());
    QCOMPARE(itemObject(*server, library + "/smart_list_folder/1"), items(library + "/smart_lists").at(0).toObject());

    // a child list is only in the content of its parent, but it has a page too
    const auto child = itemObject(*server, library + "/reading_list/3");
    QCOMPARE(child.value("reading_list_name").toString(), QString("First child"));
    QCOMPARE(child.value("first_comic_hash").toString(), QString("hash-3"));
    QVERIFY(!child.contains("parent_id"));

    for (const auto &path : { QString("/reading_list/99"), QString("/reading_list_folder/99"), QString("/smart_list/99"), QString("/smart_list_folder/3") })
        QCOMPARE(server->request("GET", library + path).status, 404);
    QCOMPARE(server->request("GET", "/v3/library/77/reading_list/1").status, 404);
    QCOMPARE(server->request("PATCH", library + "/reading_list/1").status, 405);
}

static QSize imageSize(const HttpAnswer &answer)
{
    return answer.status == 200 && answer.contentType == "image/jpeg" ? QImage::fromData(answer.body, "JPG").size() : QSize();
}

// the clients put the cover of a placeholder, as the custom_image of a folder, after "cover"
void ServerV3RoutesTest::coverServesComicFolderAndPlaceholderCovers()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    QCOMPARE(imageSize(server->request("GET", library + "/cover/hash-2.jpg")), QSize(60, 80));
    QCOMPARE(imageSize(server->request("GET", library + "/cover/hash-4.jpg")), QSize(64, 96));
    QCOMPARE(imageSize(server->request("GET", library + "/cover/folders/3.jpg")), QSize(50, 50));
    const auto placeholder = items(library + "/folder/2/content").at(4).toObject();
    QCOMPARE(imageSize(server->request("GET", library + "/cover" + placeholder.value("cover").toString())), QSize(30, 40));

    const auto missing = server->request("GET", library + "/cover/hash-3.jpg");
    QCOMPARE(missing.status, 404);
    QCOMPARE(missing.body, QByteArray("404 not found"));
    QCOMPARE(server->request("GET", "/v3/library/77/cover/hash-2.jpg").status, 404);
    QCOMPARE(server->request("POST", library + "/cover/hash-2.jpg").status, 405);
}

void ServerV3RoutesTest::coverIsTheFileOnDisk()
{
    const auto dataPath = YACReader::LibraryPaths::libraryDataPath(libraryPath);
    QFile file(YACReader::LibraryPaths::coverPathFromLibraryDataPath(dataPath, "hash-2"));
    QVERIFY(file.open(QIODevice::ReadOnly));

    const auto answer = server->request("GET", QString("/v3/library/%1/cover/hash-2.jpg").arg(libraryId));
    QCOMPARE(answer.status, 200);
    QCOMPARE(answer.contentType, QString("image/jpeg"));
    QCOMPARE(answer.body, file.readAll());
}

void ServerV3RoutesTest::coverIsRevalidatedWithItsETag()
{
    const auto dataPath = YACReader::LibraryPaths::libraryDataPath(libraryPath);
    saveCover(YACReader::LibraryPaths::coverPathFromLibraryDataPath(dataPath, "hash-etag"), { 20, 20 });
    const auto path = QString("/v3/library/%1/cover/hash-etag.jpg").arg(libraryId);

    const auto first = server->request("GET", path);
    QCOMPARE(first.status, 200);
    QCOMPARE(first.cacheControl, QByteArray("no-cache"));
    QVERIFY(!first.etag.isEmpty());

    const auto unchanged = server->request("GET", path, { }, { { "If-None-Match", first.etag } });
    QCOMPARE(unchanged.status, 304);
    QCOMPARE(unchanged.etag, first.etag);
    QVERIFY(unchanged.body.isEmpty());
    QVERIFY(!unchanged.hasContentLength);

    saveCover(YACReader::LibraryPaths::coverPathFromLibraryDataPath(dataPath, "hash-etag"), { 200, 300 });
    const auto replaced = server->request("GET", path, { }, { { "If-None-Match", first.etag } });
    QCOMPARE(replaced.status, 200);
    QVERIFY(replaced.etag != first.etag);
    QCOMPARE(imageSize(replaced), QSize(200, 300));
}

void ServerV3RoutesTest::coversOutsideTheCoversFolderAreNotFound()
{
    const auto dataPath = YACReader::LibraryPaths::libraryDataPath(libraryPath);
    saveCover(QDir(dataPath).filePath("outside.jpg"), { 20, 20 });
    saveCover(QDir(libraryPath).filePath("outside.jpg"), { 20, 20 });
    const auto library = QString("/v3/library/%1").arg(libraryId);
    for (const auto &path : { QString("/cover/..%2Foutside.jpg"), QString("/cover/..%2F..%2Foutside.jpg"), QString("/cover/folders%2F..%2F..%2Foutside.jpg"),
                              QString("/cover/..%5Coutside.jpg"), QString("/cover/") + QDir(dataPath).filePath("outside.jpg") }) {
        const auto answer = server->request("GET", library + path);
        QCOMPARE(answer.status, 404);
        QCOMPARE(answer.body, QByteArray("404 not found"));
    }
}

static QJsonObject jsonObject(const HttpAnswer &answer)
{
    return QJsonDocument::fromJson(answer.body).object();
}

void ServerV3RoutesTest::comicRatingChangesOnlyTheRating()
{
    const auto comic = QString("/v3/library/%1/comic/2").arg(libraryId);
    const auto fullInfo = QString("/v2/library/%1/comic/2/fullinfo").arg(libraryId);
    const auto before = jsonObject(server->request("GET", fullInfo));

    const auto answer = server->request("PATCH", comic, R"({"rating":4})");
    QCOMPARE(answer.status, 200);
    QCOMPARE(answer.contentType, QString("application/json"));
    // the body is the full comic JSON
    auto expected = before;
    expected["rating"] = 4;
    QCOMPARE(jsonObject(answer), expected);
    QCOMPARE(jsonObject(server->request("GET", fullInfo)), expected);

    const auto cleared = server->request("PATCH", comic + "/", R"({"rating":0})");
    QCOMPARE(cleared.status, 200);
    QCOMPARE(jsonObject(cleared).value("rating").toInt(), 0);

    QCOMPARE(server->request("PATCH", comic, QByteArray(R"({"rating":)") + QByteArray::number(before.value("rating").toInt()) + "}").status, 200);
    QCOMPARE(jsonObject(server->request("GET", fullInfo)), before);
}

void ServerV3RoutesTest::comicRatingOutOfRangeChangesNothing()
{
    const auto comic = QString("/v3/library/%1/comic/2").arg(libraryId);
    const auto fullInfo = QString("/v2/library/%1/comic/2/fullinfo").arg(libraryId);
    const auto before = jsonObject(server->request("GET", fullInfo));

    for (const auto &body : { R"({"rating":6})", R"({"rating":-1})", R"({"rating":2.5})", R"({"rating":"2"})", R"({"rating":true})", R"({"read":true,"rating":9})" }) {
        const auto answer = server->request("PATCH", comic, body);
        QCOMPARE(answer.status, 400);
        QCOMPARE(jsonObject(answer), QJsonObject({ { "error", "invalid_value" }, { "field", "rating" } }));
    }
    QCOMPARE(server->request("PATCH", comic, R"({"rating":2})", { { "Content-Type", "text/plain" } }).status, 415);
    QCOMPARE(jsonObject(server->request("GET", fullInfo)), before);
}

// v2 is frozen
void ServerV3RoutesTest::comicRatingIsNotInV2()
{
    const auto answer = server->request("PATCH", QString("/v2/library/%1/comic/2").arg(libraryId), R"({"rating":2})");
    QCOMPARE(answer.status, 400);
    QCOMPARE(jsonObject(answer), QJsonObject({ { "error", "unknown_field" }, { "field", "rating" } }));
}

void ServerV3RoutesTest::comicUpdateOfAMissingComicIsNotFound()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    // comic_info 4 is a deleted comic: it has no comic id
    const auto answer = server->request("PATCH", library + "/comic/4", R"({"rating":2})");
    QCOMPARE(answer.status, 404);
    QCOMPARE(jsonObject(answer), QJsonObject({ { "error", "comic_not_found" } }));
    QCOMPARE(server->request("PATCH", "/v3/library/77/comic/2", R"({"rating":2})").status, 404);
    QCOMPARE(server->request("GET", library + "/comic/2").status, 405);
}

// the same fields, checks and answer as the v2 folder update
void ServerV3RoutesTest::folderUpdateChangesTheFolder()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto metadata = QString("/v2/library/%1/folder/3/metadata").arg(libraryId);
    const auto before = jsonObject(server->request("GET", metadata));

    const auto answer = server->request("PATCH", library + "/folder/3", QJsonDocument(QJsonObject { { "finished", !before.value("finished").toBool() }, { "completed", !before.value("completed").toBool() } }).toJson());
    QCOMPARE(answer.status, 200);
    QCOMPARE(answer.contentType, QString("application/json"));
    auto expected = before;
    expected["finished"] = !before.value("finished").toBool();
    expected["completed"] = !before.value("completed").toBool();
    QCOMPARE(jsonObject(answer), expected);
    QCOMPARE(jsonObject(server->request("GET", metadata)), expected);

    // the type applies to the folder and all its content
    QCOMPARE(jsonObject(server->request("PATCH", library + "/folder/2/", R"({"file_type":1})")).value("file_type").toInt(), 1);
    QCOMPARE(jsonObject(server->request("GET", metadata)).value("file_type").toInt(), 1);
    QCOMPARE(jsonObject(server->request("GET", QString("/v2/library/%1/comic/2/fullinfo").arg(libraryId))).value("file_type").toInt(), 1);

    QCOMPARE(server->request("PATCH", library + "/folder/2", R"({"file_type":0})").status, 200);
    QCOMPARE(server->request("PATCH", library + "/folder/3", QJsonDocument(QJsonObject { { "finished", before.value("finished") }, { "completed", before.value("completed") } }).toJson()).status, 200);
    QCOMPARE(jsonObject(server->request("GET", metadata)), before);
}

void ServerV3RoutesTest::wrongFolderUpdateChangesNothing()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto metadata = QString("/v2/library/%1/folder/3/metadata").arg(libraryId);
    const auto before = jsonObject(server->request("GET", metadata));

    QCOMPARE(jsonObject(server->request("PATCH", library + "/folder/3", R"({"finished":true,"rating":2})")), QJsonObject({ { "error", "unknown_field" }, { "field", "rating" } }));
    QCOMPARE(jsonObject(server->request("PATCH", library + "/folder/3", R"({"finished":1})")), QJsonObject({ { "error", "invalid_value" }, { "field", "finished" } }));
    QCOMPARE(jsonObject(server->request("PATCH", library + "/folder/3", R"({})")), QJsonObject({ { "error", "no_fields" } }));
    QCOMPARE(server->request("PATCH", library + "/folder/3", R"({"finished":true})", { { "Content-Type", "text/plain" } }).status, 415);
    const auto missing = server->request("PATCH", library + "/folder/99", R"({"finished":true})");
    QCOMPARE(missing.status, 404);
    QCOMPARE(jsonObject(missing), QJsonObject({ { "error", "folder_not_found" } }));
    QCOMPARE(server->request("PATCH", "/v3/library/77/folder/3", R"({"finished":true})").status, 404);
    QCOMPARE(server->request("GET", library + "/folder/3").status, 405);
    QCOMPARE(jsonObject(server->request("GET", metadata)), before);
}

static QJsonObject withoutEntry(QJsonObject item)
{
    for (const auto &key : { "entry_id", "reading_list_id", "last_known_name", "parent_id" })
        item.remove(key);
    return item;
}

void ServerV3RoutesTest::missingComicsHaveTheirListItemAndAllTheirMetadata()
{
    QVERIFY(exec("UPDATE comic_info SET writer = 'Writer', synopsis = 'Synopsis', arcNumber = '2', color = 1 WHERE id IN (2, 4)"));
    QVERIFY(exec("UPDATE comic_info SET rating = 3 WHERE id = 4"));
    QVERIFY(exec("UPDATE placeholder SET writer = 'Writer', synopsis = 'Synopsis', arcNumber = '2', color = 1 WHERE id = 1"));
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto listItems = items(library + "/reading_list/1/content");

    const auto deleted = server->request("GET", library + "/deleted_comic/4");
    QCOMPARE(deleted.status, 200);
    QCOMPARE(deleted.contentType, QString("application/json"));
    const auto deletedJson = jsonObject(deleted);
    auto deletedItem = withoutEntry(listItems.at(2).toObject());
    QCOMPARE(deletedItem.value("type").toString(), QString("deleted_comic"));
    for (const auto &key : deletedItem.keys())
        QCOMPARE(deletedJson.value(key), deletedItem.value(key));
    QCOMPARE(deletedJson.value("rating").toInt(), 3);

    const auto placeholder = server->request("GET", library + "/placeholder/1/");
    QCOMPARE(placeholder.status, 200);
    const auto placeholderJson = jsonObject(placeholder);
    const auto placeholderItem = withoutEntry(listItems.at(1).toObject());
    QCOMPARE(placeholderItem.value("type").toString(), QString("placeholder"));
    for (const auto &key : placeholderItem.keys())
        QCOMPARE(placeholderJson.value(key), placeholderItem.value(key));
    // a placeholder has no rating and no reading state
    QVERIFY(!placeholderJson.contains("rating"));
    QVERIFY(!placeholderJson.contains("current_page"));

    // the descriptive fields have the names and the types of the full comic info
    const auto comic = jsonObject(server->request("GET", QString("/v2/library/%1/comic/2/fullinfo").arg(libraryId)));
    for (const auto &key : { "writer", "synopsis", "arc_number", "color", "universal_number" }) {
        QVERIFY2(comic.contains(key), key);
        QCOMPARE(deletedJson.value(key).type(), comic.value(key).type());
        QCOMPARE(placeholderJson.value(key).type(), comic.value(key).type());
    }
    QCOMPARE(deletedJson.value("writer").toString(), QString("Writer"));
    QCOMPARE(placeholderJson.value("synopsis").toString(), QString("Synopsis"));
    QCOMPARE(placeholderJson.value("arc_number").toString(), QString("2"));
    QCOMPARE(placeholderJson.value("color").toBool(), true);

    QVERIFY(exec("UPDATE comic_info SET writer = NULL, synopsis = NULL, arcNumber = NULL, color = NULL WHERE id IN (2, 4)"));
    QVERIFY(exec("UPDATE placeholder SET writer = NULL, synopsis = NULL, arcNumber = NULL, color = NULL WHERE id = 1"));
}

void ServerV3RoutesTest::missingComicsThatAreNotInTheLibraryAreNotFound()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    QCOMPARE(server->request("GET", library + "/deleted_comic/99").status, 404);
    QCOMPARE(server->request("GET", library + "/placeholder/99").status, 404);
    QCOMPARE(server->request("GET", "/v3/library/77/deleted_comic/4").status, 404);
    QCOMPARE(server->request("GET", "/v3/library/77/placeholder/1").status, 404);
    QCOMPARE(server->request("POST", library + "/deleted_comic/4").status, 405);
    QCOMPARE(server->request("PATCH", library + "/placeholder/1", R"({"rating":2})").status, 405);
}

void ServerV3RoutesTest::libraryTypeChangesAllFoldersAndComics()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto v2Library = QString("/v2/library/%1").arg(libraryId);
    YACReaderLibraries libraries;
    libraries.load();

    const auto answer = server->request("PATCH", library, R"({"file_type":2})");
    QCOMPARE(answer.status, 200);
    QCOMPARE(answer.contentType, QString("application/json"));
    QCOMPARE(jsonObject(answer), QJsonObject({ { "library_id", QString::number(libraryId) }, { "library_uuid", libraries.getLibraryIdFromLegacyId(libraryId).toString() }, { "file_type", 2 } }));
    for (const auto &folder : { "1", "2", "3", "4", "5" })
        QCOMPARE(jsonObject(server->request("GET", v2Library + "/folder/" + folder + "/metadata")).value("file_type").toInt(), 2);
    for (const auto &comic : { "1", "2", "3" })
        QCOMPARE(jsonObject(server->request("GET", v2Library + "/comic/" + comic + "/fullinfo")).value("file_type").toInt(), 2);
    // missing comics too, as in YACReaderLibrary
    QCOMPARE(jsonObject(server->request("GET", library + "/deleted_comic/4")).value("file_type").toInt(), 2);

    QCOMPARE(jsonObject(server->request("PATCH", library + "/", R"({"file_type":0})")).value("file_type").toInt(), 0);
    QCOMPARE(jsonObject(server->request("GET", v2Library + "/comic/2/fullinfo")).value("file_type").toInt(), 0);
}

void ServerV3RoutesTest::wrongLibraryUpdateChangesNothing()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto rootFolder = QString("/v2/library/%1/folder/1/metadata").arg(libraryId);

    for (const auto &body : { R"({"file_type":5})", R"({"file_type":-1})", R"({"file_type":1.5})", R"({"file_type":"1"})", R"({"file_type":true})" }) {
        const auto answer = server->request("PATCH", library, body);
        QCOMPARE(answer.status, 400);
        QCOMPARE(jsonObject(answer), QJsonObject({ { "error", "invalid_value" }, { "field", "file_type" } }));
    }
    QCOMPARE(jsonObject(server->request("PATCH", library, R"({"file_type":1,"finished":true})")), QJsonObject({ { "error", "unknown_field" }, { "field", "finished" } }));
    QCOMPARE(jsonObject(server->request("PATCH", library, R"({})")), QJsonObject({ { "error", "no_fields" } }));
    QCOMPARE(jsonObject(server->request("PATCH", library, R"([1])")), QJsonObject({ { "error", "invalid_json" } }));
    QCOMPARE(server->request("PATCH", library, R"({"file_type":1})", { { "Content-Type", "text/plain" } }).status, 415);
    QCOMPARE(server->request("PATCH", "/v3/library/77", R"({"file_type":1})").status, 404);
    QCOMPARE(server->request("GET", library).status, 405);
    QCOMPARE(jsonObject(server->request("GET", rootFolder)).value("file_type").toInt(), 0);
}

// adds comics and placeholders to the subfolders, so it runs last
void ServerV3RoutesTest::folderInfoHasTheComicsAndPlaceholdersOfTheWholeTree()
{
    QVERIFY(exec("INSERT INTO folder (id, parentId, name, path) VALUES (6, 5, 'Inner', '/Series/a sub/Inner')"));
    QVERIFY(exec("INSERT INTO comic_info (id, hash, number, numPages) VALUES (5, 'hash-5', '1', 20), (6, 'hash-6', '2', 20)"));
    QVERIFY(exec("INSERT INTO comic (id, parentId, comicInfoId, fileName, path) VALUES "
                 "(5, 5, 5, 'c5.cbz', '/Series/a sub/c5.cbz'), (6, 6, 6, 'c6.cbz', '/Series/a sub/Inner/c6.cbz')"));
    QVERIFY(exec("INSERT INTO placeholder (id, series, number) VALUES (3, 'Sub', '1')"));
    QVERIFY(exec("INSERT INTO folder_placeholder (folder_id, placeholder_id) VALUES (3, 3)"));

    const auto library = QString("/v3/library/%1").arg(libraryId);
    const auto info = items(library + "/folder/2/info");
    // the folder in the order of its content, then its subfolders by name ("A sub", "a sub" with "Inner", "b sub")
    QCOMPARE(itemKeys(info), QStringList({ "comic 2", "placeholder 1", "comic 1", "placeholder 2", "comic 3", "placeholder 3", "comic 5", "comic 6" }));
    QStringList parents;
    for (const auto &item : info)
        parents.append(item.toObject().value("parent_id").toString());
    QCOMPARE(parents, QStringList({ "2", "2", "2", "2", "2", "3", "5", "6" }));
    const auto content = items(library + "/folder/2/content");
    QCOMPARE(info.at(0).toObject(), content.at(3).toObject());
    QCOMPARE(info.at(1).toObject(), content.at(4).toObject());

    QCOMPARE(itemKeys(items(library + "/folder/5/info/")), QStringList({ "comic 5", "comic 6" }));
    QCOMPARE(itemKeys(items(library + "/folder/4/info")), QStringList());
    QCOMPARE(server->request("GET", library + "/folder/99/info").status, 404);
    QCOMPARE(server->request("GET", "/v3/library/77/folder/2/info").status, 404);
    QCOMPARE(server->request("POST", library + "/folder/2/info").status, 405);
}

// larger than one chunk of the controller
static QByteArray writeComicFile(const QString &path, int size = 200000)
{
    QByteArray content;
    for (int i = 0; i < size; i++)
        content.append(char(i % 251));
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size())
        return { };
    return content;
}

void ServerV3RoutesTest::comicFileIsTheFileOfTheComic()
{
    const auto content = writeComicFile(libraryPath + "/Series/c1.cbz");
    QVERIFY(!content.isEmpty());
    const auto path = QString("/v3/library/%1/comic/1/file").arg(libraryId);

    const auto answer = server->request("GET", path);
    QCOMPARE(answer.status, 200);
    QCOMPARE(answer.contentType, QString("application/octet-stream"));
    QVERIFY(answer.hasContentLength);
    QCOMPARE(answer.body, content);
    QCOMPARE(server->request("POST", path).status, 405);
}

void ServerV3RoutesTest::comicFileRangeContinuesADownload()
{
    const auto content = writeComicFile(libraryPath + "/Series/c1.cbz");
    QVERIFY(!content.isEmpty());
    const auto path = QString("/v3/library/%1/comic/1/file").arg(libraryId);

    const auto rest = server->request("GET", path, { }, { { "Range", "bytes=70000-" } });
    QCOMPARE(rest.status, 206);
    QCOMPARE(rest.contentRange, QByteArray("bytes 70000-199999/200000"));
    QCOMPARE(rest.body, content.mid(70000));

    const auto part = server->request("GET", path, { }, { { "Range", "bytes=10-19" } });
    QCOMPARE(part.status, 206);
    QCOMPARE(part.body, content.mid(10, 10));

    const auto after = server->request("GET", path, { }, { { "Range", "bytes=200000-" } });
    QCOMPARE(after.status, 416);
    QCOMPARE(after.contentRange, QByteArray("bytes */200000"));

    // a range that is not used gives the whole file
    const auto suffix = server->request("GET", path, { }, { { "Range", "bytes=-100" } });
    QCOMPARE(suffix.status, 200);
    QCOMPARE(suffix.body, content);
}

void ServerV3RoutesTest::comicFileWithoutAFileIsNotFound()
{
    const auto library = QString("/v3/library/%1").arg(libraryId);
    // the comic of the DB without its file on disk, a deleted comic, a comic that is not in the DB, a library that is not there
    QFile::remove(libraryPath + "/Series/c2.cbz");
    QCOMPARE(server->request("GET", library + "/comic/2/file").status, 404);
    QCOMPARE(server->request("GET", library + "/comic/4/file").status, 404);
    QCOMPARE(server->request("GET", library + "/comic/99/file").status, 404);
    QCOMPARE(server->request("GET", "/v3/library/77/comic/1/file").status, 404);
}

// a client continues a download with the ETag of its first answer
void ServerV3RoutesTest::comicFileRangeOfAnotherVersionSendsTheWholeFile()
{
    const auto content = writeComicFile(libraryPath + "/Series/c1.cbz");
    QVERIFY(!content.isEmpty());
    const auto path = QString("/v3/library/%1/comic/1/file").arg(libraryId);

    const auto first = server->request("GET", path);
    QVERIFY(!first.etag.isEmpty());

    const auto same = server->request("GET", path, { }, { { "Range", "bytes=70000-" }, { "If-Range", first.etag } });
    QCOMPARE(same.status, 206);
    QCOMPARE(same.etag, first.etag);
    QCOMPARE(same.body, content.mid(70000));

    const auto replaced = writeComicFile(libraryPath + "/Series/c1.cbz", 150000);
    QVERIFY(!replaced.isEmpty());
    const auto other = server->request("GET", path, { }, { { "Range", "bytes=70000-" }, { "If-Range", first.etag } });
    QCOMPARE(other.status, 200);
    QVERIFY(other.etag != first.etag);
    QCOMPARE(other.body, replaced);
}

QTEST_GUILESS_MAIN(ServerV3RoutesTest)

#include "main.moc"
