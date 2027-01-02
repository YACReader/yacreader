#ifndef ZIP_INDEX_H
#define ZIP_INDEX_H

#include <QFile>
#include <QStringList>

enum class ArchiveReadStatus {
    Ok,
    CrcError,
    FatalError
};

class ZipIndex
{
public:
    using ReadStatus = ArchiveReadStatus;

    static constexpr qint64 maxEntrySize = 512 * 1024 * 1024;

    bool open(const QString &filename);
    QStringList fileNames() const;
    ReadStatus read(quint32 index, QByteArray &bytes);

private:
    struct Entry {
        quint64 offset;
        quint64 compressedSize;
        quint64 size;
        quint32 crc;
        quint16 method;
        QString name;
    };

    bool readDirectory();
    bool parseEntry(QByteArrayView &directory);
    bool parseExtra(QByteArrayView extra, Entry &entry, quint32 &disk, QByteArrayView rawName);

    QFile file;
    quint64 directoryOffset = 0;
    QList<Entry> entries;
};

#endif // ZIP_INDEX_H
