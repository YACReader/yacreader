#include "compressed_archive.h"
#include "zip_index.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <memory>
#include <zlib.h>

namespace {
struct File {
    QByteArray name;
    QByteArray data;
    quint16 method = 0;
    quint16 flags = 0;
    QByteArray localExtra;
    QByteArray extra;
    QByteArray compressedData;
};

quint32 crc(const QByteArray &data)
{
    return ::crc32(0, reinterpret_cast<const Bytef *>(data.constData()), data.size());
}

QByteArray deflated(const QByteArray &data)
{
    uLongf size = compressBound(data.size());
    QByteArray result(size, Qt::Uninitialized);
    if (compress(reinterpret_cast<Bytef *>(result.data()), &size, reinterpret_cast<const Bytef *>(data.constData()), data.size()) != Z_OK)
        return { };
    // ZIP uses raw deflate, without zlib's header and Adler-32 trailer.
    return result.mid(2, size - 6);
}

QByteArray unicodePath(const QByteArray &raw, const QByteArray &utf8)
{
    QByteArray field;
    QDataStream out(&field, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out << quint16(0x7075) << quint16(utf8.size() + 5) << quint8(1) << crc(raw);
    return field + utf8;
}

// Write records individually so tests can vary local and central metadata independently.
QByteArray zip(const QList<File> &files, bool zip64 = false, const QByteArray &comment = { })
{
    QByteArray bytes, directory;
    QDataStream local(&bytes, QIODevice::WriteOnly);
    QDataStream central(&directory, QIODevice::WriteOnly);
    local.setByteOrder(QDataStream::LittleEndian);
    central.setByteOrder(QDataStream::LittleEndian);
    const quint16 version = zip64 ? 45 : 20;
    for (const auto &file : files) {
        const auto payload = file.method == 8 ? deflated(file.data) : (file.compressedData.isNull() ? file.data : file.compressedData);
        const quint32 offset = bytes.size();
        const quint32 size = file.data.size();
        const quint32 compressed = payload.size();
        const quint32 checksum = crc(file.data);
        const bool descriptor = file.flags & 8;
        local << quint32(0x04034b50) << version << file.flags << file.method << quint32(0);
        local << (descriptor ? 0u : checksum) << (descriptor ? 0u : compressed) << (descriptor ? 0u : size);
        local << quint16(file.name.size()) << quint16(file.localExtra.size());
        local.writeRawData(file.name.constData(), file.name.size());
        local.writeRawData(file.localExtra.constData(), file.localExtra.size());
        local.writeRawData(payload.constData(), payload.size());
        if (descriptor)
            local << quint32(0x08074b50) << checksum << compressed << size;

        central << quint32(0x02014b50) << version << version << file.flags << file.method << quint32(0) << checksum;
        central << (zip64 ? UINT32_MAX : compressed) << (zip64 ? UINT32_MAX : size);
        central << quint16(file.name.size()) << quint16(file.extra.size() + (zip64 ? 32 : 0)) << quint16(0);
        central << quint16(zip64 ? UINT16_MAX : 0) << quint16(0) << quint32(0) << (zip64 ? UINT32_MAX : offset);
        central.writeRawData(file.name.constData(), file.name.size());
        if (zip64)
            central << quint16(1) << quint16(28) << quint64(size) << quint64(compressed) << quint64(offset) << quint32(0);
        central.writeRawData(file.extra.constData(), file.extra.size());
    }
    const quint32 start = bytes.size();
    local.writeRawData(directory.constData(), directory.size());
    if (zip64) {
        const quint64 end = bytes.size();
        local << quint32(0x06064b50) << quint64(44) << version << version << quint32(0) << quint32(0);
        local << quint64(files.size()) << quint64(files.size()) << quint64(directory.size()) << quint64(start);
        local << quint32(0x07064b50) << quint32(0) << end << quint32(1);
    }
    const quint16 count = zip64 ? UINT16_MAX : files.size();
    local << quint32(0x06054b50) << quint32(0) << count << count;
    local << (zip64 ? UINT32_MAX : quint32(directory.size())) << (zip64 ? UINT32_MAX : start) << quint16(comment.size());
    return bytes + comment;
}

class Delegate : public ExtractDelegate
{
public:
    QList<int> extracted, corrupt, fatal;
    QList<QByteArray> data;
    int cancelAfter = -1;

    void fileExtracted(int index, const QByteArray &bytes) override
    {
        extracted.append(index);
        data.append(bytes);
    }
    void crcError(int index) override { corrupt.append(index); }
    void unknownError(int index) override { fatal.append(index); }
    bool isCancelled() override { return extracted.size() == cancelAfter; }
};
}

class LibarchiveZipIndexTest : public QObject
{
    Q_OBJECT

    QTemporaryDir directory;

    QString save(const QByteArray &bytes, const QString &name = "book.cbz")
    {
        QFile file(directory.filePath(name));
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size())
            return { };
        return file.fileName();
    }

private slots:
    void initTestCase() { QVERIFY(directory.isValid()); }

    void randomAccess()
    {
        QByteArray page(256 * 1024, Qt::Uninitialized);
        QRandomGenerator random(42);
        for (char &byte : page)
            byte = char(random.generate());
        const QList<File> files {
            { "pages/", { } },
            { "pages/10.jpg", "first" },
            { "pages/2.jpg", page, 8, 8, QByteArray::fromHex("feca0300010203") },
            { "pages/1.jpg", "last", 0, 8 }
        };
        const QString path = save(zip(files, false, QByteArray(65513, 'x') + "PK\x05\x06" + QByteArray(18, 0)), "漫画.cbr");
        ZipIndex index;
        QVERIFY(index.open(path));
        CompressedArchive archive(path);
        QVERIFY(archive.isValid());
        QCOMPARE(archive.getNumFiles(), files.size());
        QCOMPARE(archive.getFileNames(), QStringList({ "pages/", "pages/10.jpg", "pages/2.jpg", "pages/1.jpg" }));
        // The indexed backend retains its open descriptor across reads.
        QVERIFY(QFile::remove(path));
        for (int i : { 2, 1, 3, 0, 2, 2 }) {
            const auto bytes = archive.getRawDataAtIndex(i);
            QCOMPARE(bytes, files[i].data);
            QCOMPARE(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256), QCryptographicHash::hash(files[i].data, QCryptographicHash::Sha256));
        }
        QVERIFY(archive.getRawDataAtIndex(-1).isEmpty());
        QVERIFY(archive.getRawDataAtIndex(files.size()).isEmpty());

        Delegate delegate;
        delegate.cancelAfter = 2;
        archive.getAllData({ 3, 2, 1 }, &delegate);
        QCOMPARE(delegate.extracted, QList<int>({ 3, 2 }));
        QCOMPARE(delegate.data, QList<QByteArray>({ "last", page }));
        QVERIFY(delegate.fatal.isEmpty());
        QVERIFY(delegate.corrupt.isEmpty());
    }

    void zip64()
    {
        const auto path = save(zip({ { "1", "one" }, { "2", "two", 8 } }, true));
        ZipIndex index;
        QVERIFY(index.open(path));
        CompressedArchive archive(path);
        QCOMPARE(archive.getRawDataAtIndex(1), "two");
        QCOMPARE(archive.getRawDataAtIndex(0), "one");
    }

    void zip64UnsaturatedEndRecord()
    {
        auto bytes = zip({ { "a", "one" } }, true);
        const auto cd = bytes.indexOf("PK\x01\x02");
        const auto end64 = bytes.indexOf("PK\x06\x06");
        auto *end = bytes.data() + bytes.size() - 22;
        qToLittleEndian<quint16>(1, end + 8);
        qToLittleEndian<quint16>(1, end + 10);
        qToLittleEndian<quint32>(end64 - cd, end + 12);
        qToLittleEndian<quint32>(cd, end + 16);
        ZipIndex index;
        QVERIFY(index.open(save(bytes)));
        QCOMPARE(index.fileNames(), QStringList({ "a" }));
    }

    void zip64OffsetOnly()
    {
        // Neither size is saturated, so the first ZIP64 value is the offset. Ignore two trailing bytes.
        const auto extra = QByteArray::fromHex("01000a000000000000000000abcd");
        auto bytes = zip({ { "a", "one", 8, 0, { }, extra } });
        qToLittleEndian<quint32>(UINT32_MAX, bytes.data() + bytes.indexOf("PK\x01\x02") + 42);
        ZipIndex index;
        QVERIFY(index.open(save(bytes)));
        QByteArray data;
        QCOMPARE(index.read(0, data), ZipIndex::ReadStatus::Ok);
        QCOMPARE(data, "one");
    }

    void filenames()
    {
        const auto path = save(zip({ { "本.jpg", "1", 0, 0x800 },
                                     { "raw", "2", 0, 0, { }, unicodePath("raw", "頁.jpg") },
                                     { "plain", "3", 0, 0, { }, unicodePath("wrong", "ignored") },
                                     { "表紙.jpg", "4" },
                                     { "caf\x82.jpg", "5" },
                                     { "end\xc3", "6" },
                                     { "original", "7", 0, 0, { }, unicodePath("original", "") } }));
        ZipIndex index;
        QVERIFY(index.open(path));
        CompressedArchive archive(path);
        QCOMPARE(archive.getFileNames(), QStringList({ "本.jpg", "頁.jpg", "plain", "表紙.jpg", "café.jpg", "end├", "original" }));
        QCOMPARE(archive.getRawDataAtIndex(1), "2");
    }

    void emptyZip()
    {
        const auto path = save(zip({ }));
        ZipIndex index;
        QVERIFY(!index.open(path));
        QVERIFY(index.fileNames().isEmpty());
        QByteArray data;
        QCOMPARE(index.read(0, data), ZipIndex::ReadStatus::FatalError);
        CompressedArchive archive(path);
        QVERIFY(!archive.isValid());
        QCOMPARE(archive.getNumFiles(), 0);
    }

    void reorderedDirectory()
    {
        auto bytes = zip({ { "one", "first" }, { "second", "last", 8 } });
        const auto first = bytes.indexOf("PK\x01\x02");
        const auto second = bytes.indexOf("PK\x01\x02", first + 1);
        const auto end = bytes.size() - 22;
        bytes.replace(first, end - first, bytes.mid(second, end - second) + bytes.mid(first, second - first));
        const auto path = save(bytes);
        ZipIndex index;
        QVERIFY(index.open(path));
        CompressedArchive indexed(path);
        CompressedArchive fallback(save("MZ stub" + bytes, "fallback.cbz"));
        QVERIFY(fallback.isValid());
        QCOMPARE(indexed.getFileNames(), QStringList({ "one", "second" }));
        QCOMPARE(indexed.getFileNames(), fallback.getFileNames());
        QCOMPARE(indexed.getRawDataAtIndex(0), "first");
        QCOMPARE(indexed.getRawDataAtIndex(1), "last");
    }

    void overlappingEntries_data()
    {
        QTest::addColumn<quint32>("offset");
        QTest::newRow("duplicate") << quint32(0);
        QTest::newRow("header") << quint32(29);
        QTest::newRow("payload") << quint32(32);
    }

    void overlappingEntries()
    {
        QFETCH(quint32, offset);
        auto bytes = zip({ { "a", "one" }, { "b", "two" } });
        qToLittleEndian(offset, bytes.data() + bytes.lastIndexOf("PK\x01\x02") + 42);
        const auto path = save(bytes);
        ZipIndex index;
        QVERIFY(!index.open(path));
        QVERIFY(index.fileNames().isEmpty());
        // libarchive lists entries by local header offset; verify it handles the fallback safely.
        CompressedArchive archive(path);
        QVERIFY(archive.getNumFiles() >= 1);
        QCOMPARE(archive.getRawDataAtIndex(0), "one");
    }

    void crcAndEmptyEntries()
    {
        auto bytes = zip({ { "bad", "corrupt" }, { "empty", "" }, { "empty-deflated", "", 8 }, { "ok", "healthy", 8 } });
        bytes[bytes.indexOf("corrupt")] = 'X';
        const auto path = save(bytes);
        ZipIndex index;
        QVERIFY(index.open(path));
        CompressedArchive archive(path);
        QVERIFY(archive.isValid());
        QVERIFY(archive.getRawDataAtIndex(0).isEmpty());
        Delegate delegate;
        archive.getAllData({ 0, 1, 2, 3 }, &delegate);
        QCOMPARE(delegate.corrupt, QList<int>({ 0 }));
        QCOMPARE(delegate.extracted, QList<int>({ 1, 2, 3 }));
        QCOMPARE(delegate.data, QList<QByteArray>({ "", "", "healthy" }));
        QVERIFY(delegate.fatal.isEmpty());
    }

    void fallback_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("tar-as-cbz") << 0;
        QTest::newRow("bzip2-zip") << 1;
        QTest::newRow("self-extracting-zip") << 2;
    }

    void fallback()
    {
        QFETCH(int, kind);
        QString path;
        if (kind == 0) {
            path = directory.filePath("fallback.cbz");
            std::unique_ptr<struct archive, decltype(&archive_write_free)> writer(archive_write_new(), archive_write_free);
            auto *out = writer.get();
            QVERIFY(out);
            QCOMPARE(archive_write_set_format_ustar(out), ARCHIVE_OK);
            QCOMPARE(archive_write_open_filename(out, QFile::encodeName(path).constData()), ARCHIVE_OK);
            for (const auto &data : { QByteArray("a"), QByteArray("ab"), QByteArray("abc") }) {
                std::unique_ptr<archive_entry, decltype(&archive_entry_free)> entry(archive_entry_new(), archive_entry_free);
                archive_entry_set_pathname(entry.get(), data.constData());
                archive_entry_set_filetype(entry.get(), AE_IFREG);
                archive_entry_set_size(entry.get(), data.size());
                QCOMPARE(archive_write_header(out, entry.get()), ARCHIVE_OK);
                QCOMPARE(archive_write_data(out, data.constData(), data.size()), data.size());
            }
            QCOMPARE(archive_write_close(out), ARCHIVE_OK);
        } else if (kind == 1) {
            // BZIP2-compressed "abc" (method 12). Older libarchive writers
            // cannot generate this method even when their readers support it.
            const auto payload = QByteArray::fromHex("425a6839314159265359648cbb73000000010038002000219819846177245385090648cbb730");
            path = save(zip({ { "a", "a" }, { "ab", "ab" }, { "abc", "abc", 12, 0, { }, { }, payload } }));
        } else {
            path = save("MZ stub" + zip({ { "a", "a" }, { "ab", "ab", 8 }, { "abc", "abc", 8 } }));
        }

        ZipIndex index;
        QVERIFY(!index.open(path));
        CompressedArchive book(path);
        QVERIFY(book.isValid());
        QCOMPARE(book.getFileNames(), QStringList({ "a", "ab", "abc" }));
        QCOMPARE(book.getRawDataAtIndex(2), "abc");
        QCOMPARE(book.getRawDataAtIndex(0), "a");
        Delegate delegate;
        book.getAllData({ 1, 2 }, &delegate);
        QCOMPARE(delegate.data, QList<QByteArray>({ "ab", "abc" }));
        QVERIFY(delegate.fatal.isEmpty());
    }

    void unavailableFiles()
    {
        for (const auto &path : { directory.filePath("missing"), save({ }) }) {
            CompressedArchive archive(path);
            QVERIFY(!archive.isValid());
            QCOMPARE(archive.getNumFiles(), 0);
            ZipIndex index;
            QVERIFY(!index.open(path));
        }
    }

    void malformedDirectory_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        auto regular = zip({ { "a", "one", 8 } });
        const auto cd = regular.indexOf("PK\x01\x02");
        const auto end = regular.size() - 22;
        QTest::newRow("truncated") << regular.chopped(1);
        QTest::newRow("shifted") << (QByteArray("PK\x03\x04") + regular);
        QTest::newRow("bad extra") << zip({ { "a", "one", 0, 0, { }, QByteArray::fromHex("abcd020000") } });
        QTest::newRow("encrypted second entry") << zip({ { "a", "one" }, { "b", "two", 0, 1 } });
        auto changed = [](QByteArray data, qsizetype pos, auto value) {
            qToLittleEndian(value, data.data() + pos);
            return data;
        };
        QTest::newRow("multi-disk") << changed(regular, end + 4, quint16(1));
        QTest::newRow("entry disk") << changed(regular, cd + 34, quint16(1));
        QTest::newRow("count mismatch") << changed(regular, end + 8, quint16(2));
        QTest::newRow("off end") << changed(regular, end + 16, quint32(regular.size()));
        QTest::newRow("oversized") << changed(regular, cd + 24, quint32(512 * 1024 * 1024 + 1));
        QTest::newRow("implausible deflate size") << changed(regular, cd + 24, quint32(ZipIndex::maxEntrySize));
        QTest::newRow("embedded NUL") << zip({ { QByteArray("a\0b", 3), "one" } });
        QTest::newRow("Unix symlink") << changed(changed(regular, cd + 4, quint16(0x0314)), cd + 38, quint32(0xa0000000));
        const auto large = zip({ { "a", "one", 8 } }, true);
        const auto extra = large.indexOf("PK\x01\x02") + 46 + 1 + 4;
        QTest::newRow("zip64 entry offset") << changed(large, extra + 16, UINT64_MAX - 1);
        QTest::newRow("zip64 short extra") << changed(large, extra - 2, quint16(23));
        QTest::newRow("zip64 disk") << changed(large, extra + 24, quint32(1));
        QTest::newRow("zip64 locator") << changed(large, large.indexOf("PK\x06\x07") + 8, UINT64_MAX - 2);
        QTest::newRow("zip64 directory size") << changed(large, large.indexOf("PK\x06\x06") + 40, UINT64_MAX);
        QTest::newRow("zip64 directory offset") << changed(large, large.indexOf("PK\x06\x06") + 48, UINT64_MAX - 1);
    }

    void malformedDirectory()
    {
        QFETCH(QByteArray, bytes);
        const auto path = save(bytes);
        ZipIndex index;
        QVERIFY(!index.open(path));
        QVERIFY(index.fileNames().isEmpty());
        CompressedArchive archive(path);
        for (int i = 0; i < archive.getNumFiles(); ++i)
            archive.getRawDataAtIndex(i);
    }

    void brokenPayload_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        const QByteArray original = zip({ { "a", QByteArray(1000, 'a'), 8 }, { "b", "ok" } });
        const auto cd = original.indexOf("PK\x01\x02");
        auto bytes = original;
        qToLittleEndian<quint32>(1, bytes.data() + cd + 24);
        QTest::newRow("over-expansion") << bytes;
        bytes = original;
        qToLittleEndian<quint32>(1001, bytes.data() + cd + 24);
        QTest::newRow("short output") << bytes;
        bytes = original;
        qToLittleEndian<quint32>(2, bytes.data() + cd + 20);
        QTest::newRow("truncated stream") << bytes;
        bytes = original;
        qToLittleEndian<quint32>(0, bytes.data() + cd + 20);
        QTest::newRow("missing stream") << bytes;
        bytes = original;
        const auto compressed = qFromLittleEndian<quint32>(bytes.constData() + cd + 20);
        qToLittleEndian<quint32>(compressed + 1, bytes.data() + cd + 20);
        QTest::newRow("trailing bytes") << bytes;
        bytes = original;
        bytes[31] = char(0xff);
        QTest::newRow("bad stream") << bytes;
        bytes = original;
        qToLittleEndian<quint16>(UINT16_MAX, bytes.data() + 28);
        QTest::newRow("local extra overrun") << bytes;
        bytes = original;
        qToLittleEndian<quint32>(0, bytes.data() + cd + 16);
        QTest::newRow("central CRC") << bytes;
    }

    void brokenPayload()
    {
        QFETCH(QByteArray, bytes);
        const auto path = save(bytes);
        ZipIndex index;
        QVERIFY(index.open(path));
        CompressedArchive archive(path);
        QVERIFY(archive.getRawDataAtIndex(0).isEmpty());
        Delegate delegate;
        archive.getAllData({ 0, 1 }, &delegate);
        QCOMPARE(delegate.corrupt, QList<int>({ 0 }));
        QCOMPARE(delegate.data, QList<QByteArray>({ "ok" }));
        QVERIFY(delegate.fatal.isEmpty());
    }
};

QTEST_GUILESS_MAIN(LibarchiveZipIndexTest)
#include "main.moc"
