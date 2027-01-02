#include "zip_index.h"

#include <QtEndian>

#include <algorithm>
#include <utility>
#include <zlib.h>

namespace {
constexpr quint32 localHeader = 0x04034b50;
constexpr quint32 centralHeader = 0x02014b50;
constexpr quint32 endRecord = 0x06054b50;
constexpr quint32 zip64Locator = 0x07064b50;
constexpr quint32 zip64EndRecord = 0x06064b50;
constexpr quint64 maxDirectorySize = 64 * 1024 * 1024;
constexpr quint64 maxEntries = 200000;
constexpr quint16 encrypted = 1;
constexpr quint16 utf8 = 1 << 11;

// Check ranges by subtraction so even untrusted ZIP64 offsets cannot wrap.
bool fits(quint64 offset, quint64 length, quint64 end)
{
    return offset <= end && length <= end - offset;
}

quint16 u16(QByteArrayView data, qsizetype pos)
{
    return qFromLittleEndian<quint16>(data.data() + pos);
}

quint32 u32(QByteArrayView data, qsizetype pos)
{
    return qFromLittleEndian<quint32>(data.data() + pos);
}

quint64 u64(QByteArrayView data, qsizetype pos)
{
    return qFromLittleEndian<quint64>(data.data() + pos);
}

quint32 checksum(QByteArrayView data)
{
    static_assert(ZipIndex::maxEntrySize <= UINT32_MAX);
    return ::crc32(0, reinterpret_cast<const Bytef *>(data.data()), data.size());
}

QString decodeName(QByteArrayView raw, quint16 flags)
{
    if ((flags & utf8) || raw.isValidUtf8())
        return QString::fromUtf8(raw);

    static constexpr char16_t cp437[] =
            u"ÇüéâäàåçêëèïîìÄÅ"
            u"ÉæÆôöòûùÿÖÜ¢£¥₧ƒ"
            u"áíóúñÑªº¿⌐¬½¼¡«»"
            u"░▒▓│┤╡╢╖╕╣║╗╝╜╛┐"
            u"└┴┬├─┼╞╟╚╔╩╦╠═╬╧"
            u"╨╤╥╙╘╒╓╫╪┘┌█▄▌▐▀"
            u"αßΓπΣσµτΦΘΩδ∞φε∩"
            u"≡±≥≤⌠⌡÷≈°∙·√ⁿ²■\u00a0";
    QString name;
    name.reserve(raw.size());
    for (unsigned char c : raw)
        name.append(QChar(c < 128 ? c : cp437[c - 128]));
    return name;
}

struct Directory {
    quint64 offset;
    quint64 size;
    quint64 count;

    bool endsAt(quint64 position) const
    {
        return offset <= position && size == position - offset;
    }
};

bool locateDirectory(QFile &file, QByteArrayView record, quint64 position, Directory &directory)
{
    if (u16(record, 4) != 0 || u16(record, 6) != 0 || u16(record, 8) != u16(record, 10))
        return false;

    directory = { u32(record, 16), u32(record, 12), u16(record, 10) };
    const bool saturated = directory.offset == UINT32_MAX || directory.size == UINT32_MAX || directory.count == UINT16_MAX;
    if (saturated || !directory.endsAt(position)) {
        // Some writers emit a ZIP64 end record even when the classic fields fit.
        if (position < 20 || !file.seek(position - 20))
            return false;
        const QByteArray locator = file.read(20);
        if (locator.size() != 20 || u32(locator, 0) != zip64Locator || u32(locator, 4) != 0 || u32(locator, 16) != 1)
            return false;

        const quint64 offset = u64(locator, 8);
        if (!fits(offset, 56, position - 20) || !file.seek(offset))
            return false;
        const QByteArray end = file.read(56);
        if (end.size() != 56 || u32(end, 0) != zip64EndRecord || u64(end, 4) != position - 20 - offset - 12)
            return false;
        if (u32(end, 16) != 0 || u32(end, 20) != 0 || u64(end, 24) != u64(end, 32))
            return false;
        if ((directory.count != UINT16_MAX && directory.count != u64(end, 32)) ||
            (directory.size != UINT32_MAX && directory.size != u64(end, 40)) ||
            (directory.offset != UINT32_MAX && directory.offset != u64(end, 48)))
            return false;

        directory = { u64(end, 48), u64(end, 40), u64(end, 32) };
        position = offset;
    }

    return directory.endsAt(position) && directory.size <= maxDirectorySize &&
            directory.count > 0 && directory.count <= maxEntries && directory.count <= directory.size / 46;
}

bool inflateEntry(QFile &file, quint64 remaining, quint64 size, QByteArray &bytes)
{
    constexpr quint64 blockSize = 65536;
    constexpr quint64 maxReserve = 16 * 1024 * 1024;
    QByteArray input(blockSize, Qt::Uninitialized);
    bytes.reserve(std::min(size, std::clamp(remaining, blockSize / 4, maxReserve / 4) * 4));

    z_stream stream { };
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
        return false;

    Bytef excess;
    int result = Z_OK;
    while (result == Z_OK) {
        if (!stream.avail_in && remaining) {
            const qint64 length = std::min<quint64>(remaining, blockSize);
            if (file.read(input.data(), length) != length)
                break;
            stream.next_in = reinterpret_cast<Bytef *>(input.data());
            stream.avail_in = length;
            remaining -= length;
        }

        // Grow only as output is produced. Even a full or empty entry may
        // still need an end marker, so allow one byte to detect excess output.
        if (!stream.avail_out) {
            const auto length = std::min(blockSize, size - stream.total_out);
            bytes.resize(stream.total_out + length);
            stream.next_out = length ? reinterpret_cast<Bytef *>(bytes.data()) + stream.total_out : &excess;
            stream.avail_out = length ? length : 1;
        }
        result = inflate(&stream, Z_NO_FLUSH);
        if (stream.total_out > size)
            break;
    }
    const bool ok = result == Z_STREAM_END && !remaining && !stream.avail_in && stream.total_out == size;
    inflateEnd(&stream);
    return ok;
}
}

bool ZipIndex::open(const QString &filename)
{
    file.close();
    entries.clear();
    file.setFileName(filename);
    if (file.open(QIODevice::ReadOnly) && !file.isSequential() && readDirectory())
        return true;

    file.close();
    entries.clear();
    return false;
}

QStringList ZipIndex::fileNames() const
{
    QStringList names;
    names.reserve(entries.size());
    for (const auto &entry : entries)
        names.append(entry.name);
    return names;
}

bool ZipIndex::readDirectory()
{
    const qint64 size = file.size();
    if (size < 22 || file.read(4) != "PK\x03\x04")
        return false;

    const qint64 length = std::min<qint64>(size, 22 + UINT16_MAX);
    if (!file.seek(size - length))
        return false;
    const QByteArray tail = file.read(length);
    if (tail.size() != length)
        return false;

    Directory directory;
    for (qsizetype pos = length - 22; pos >= 0; --pos) {
        if (u32(tail, pos) != endRecord || u16(tail, pos + 20) != length - pos - 22)
            continue;
        if (!locateDirectory(file, QByteArrayView(tail).sliced(pos), size - length + pos, directory))
            continue;

        directoryOffset = directory.offset;
        if (!file.seek(directoryOffset))
            return false;
        const QByteArray data = file.read(directory.size);
        if (static_cast<quint64>(data.size()) != directory.size)
            return false;
        QByteArrayView records(data);
        entries.reserve(directory.count);
        for (quint64 i = 0; i < directory.count; ++i) {
            if (!parseEntry(records))
                return false;
        }
        if (!records.isEmpty())
            return false;

        // libarchive visits local headers in physical order. Reject even the
        // minimum possible overlap here, then check variable lengths on read.
        std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) { return a.offset < b.offset; });
        for (qsizetype i = 0; i < entries.size(); ++i) {
            const auto &entry = entries.at(i);
            const auto end = i + 1 < entries.size() ? entries.at(i + 1).offset : directoryOffset;
            if (!fits(entry.offset, 30, end) || !fits(entry.offset + 30, entry.compressedSize, end))
                return false;
        }
        return true;
    }
    return false;
}

bool ZipIndex::parseEntry(QByteArrayView &directory)
{
    if (directory.size() < 46 || u32(directory, 0) != centralHeader)
        return false;
    const quint16 flags = u16(directory, 8);
    Entry entry { u32(directory, 42), u32(directory, 20), u32(directory, 24), u32(directory, 16), u16(directory, 10), { } };
    if ((flags & encrypted) || (entry.method != 0 && entry.method != 8))
        return false;

    const int nameLength = u16(directory, 28);
    const int extraLength = u16(directory, 30);
    const int length = 46 + nameLength + extraLength + u16(directory, 32);
    if (!nameLength || length > directory.size())
        return false;
    const auto rawName = directory.sliced(46, nameLength);
    const bool unixSymlink = (u16(directory, 4) >> 8) == 3 && ((u32(directory, 38) >> 16) & 0xf000) == 0xa000;
    if (rawName.contains('\0') || unixSymlink)
        return false;
    const auto extra = directory.sliced(46 + nameLength, extraLength);
    quint32 disk = u16(directory, 34);
    if (!parseExtra(extra, entry, disk, rawName) || disk != 0 || entry.size > maxEntrySize)
        return false;
    // Deflate can expand by at most 1032:1. Allow 1 KiB of slack and
    // round up the required input size without multiplying a ZIP64 value.
    if (entry.method == 8 && entry.size > 1024 && (entry.size - 1024 + 1031) / 1032 > entry.compressedSize)
        return false;
    if (entry.method == 0 && entry.compressedSize != entry.size)
        return false;

    if (entry.name.isNull())
        entry.name = decodeName(rawName, flags);
    entries.append(std::move(entry));
    directory = directory.sliced(length);
    return true;
}

bool ZipIndex::parseExtra(QByteArrayView extra, Entry &entry, quint32 &disk, QByteArrayView rawName)
{
    const bool needsZip64 = entry.size == UINT32_MAX || entry.compressedSize == UINT32_MAX || entry.offset == UINT32_MAX || disk == UINT16_MAX;
    bool foundZip64 = false;
    bool foundUnicodePath = false;
    while (!extra.isEmpty()) {
        if (extra.size() < 4)
            return false;
        const auto tag = u16(extra, 0);
        const int length = u16(extra, 2);
        if (length > extra.size() - 4)
            return false;
        auto field = extra.sliced(4, length);
        extra = extra.sliced(4 + length);

        if (tag == 0x0001) {
            if (foundZip64)
                return false;
            foundZip64 = true;
            // ZIP64 stores only fields whose central directory value is saturated.
            for (auto *value : { &entry.size, &entry.compressedSize, &entry.offset }) {
                if (*value != UINT32_MAX)
                    continue;
                if (field.size() < 8)
                    return false;
                *value = u64(field, 0);
                field = field.sliced(8);
            }
            if (disk == UINT16_MAX) {
                if (field.size() < 4)
                    return false;
                disk = u32(field, 0);
            }
        } else if (tag == 0x7075) {
            if (foundUnicodePath || length < 5)
                return false;
            foundUnicodePath = true;
            if (length > 5 && field[0] == 1 && checksum(rawName) == u32(field, 1)) {
                if (field.sliced(5).contains('\0'))
                    return false;
                entry.name = QString::fromUtf8(field.sliced(5));
            }
        }
    }
    return !needsZip64 || foundZip64;
}

ZipIndex::ReadStatus ZipIndex::read(quint32 index, QByteArray &bytes)
{
    if (index >= entries.size())
        return ReadStatus::FatalError;

    const Entry &entry = entries.at(index);
    if (!file.seek(entry.offset))
        return ReadStatus::FatalError;
    const QByteArray header = file.read(30);
    if (header.size() != 30 || u32(header, 0) != localHeader || (u16(header, 6) & encrypted) || u16(header, 8) != entry.method)
        return ReadStatus::CrcError;

    // Local extra fields may differ from the directory. With a data descriptor
    // even the local sizes and CRC are placeholders, so always use the directory.
    const quint64 headerSize = 30 + u16(header, 26) + u16(header, 28);
    const auto end = index + 1 < entries.size() ? entries.at(index + 1).offset : directoryOffset;
    if (!fits(entry.offset, headerSize, end))
        return ReadStatus::CrcError;
    const quint64 offset = entry.offset + headerSize;
    if (!fits(offset, entry.compressedSize, end))
        return ReadStatus::CrcError;
    if (!file.seek(offset))
        return ReadStatus::FatalError;

    QByteArray data;
    if (entry.method == 0) {
        data = file.read(entry.size);
        if (static_cast<quint64>(data.size()) != entry.size)
            return ReadStatus::CrcError;
    } else if (!inflateEntry(file, entry.compressedSize, entry.size, data)) {
        return ReadStatus::CrcError;
    }
    if (checksum(data) != entry.crc)
        return ReadStatus::CrcError;
    bytes = std::move(data);
    return ReadStatus::Ok;
}
