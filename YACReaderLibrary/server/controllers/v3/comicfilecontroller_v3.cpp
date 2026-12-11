#include "comicfilecontroller_v3.h"

#include "comic_db.h"
#include "cover_request.h"
#include "db_helper.h"
#include "v3_response.h"
#include "yacreader_libraries.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

using stefanfrings::HttpRequest;
using stefanfrings::HttpResponse;

namespace {

struct ByteRange {
    qint64 start;
    qint64 end; // inclusive
};

// only one range, as "bytes=start-" or "bytes=start-end"; std::nullopt for a header that is not used, as RFC 9110 allows
std::optional<ByteRange> parseRange(const QByteArray &header, qint64 size, bool &unsatisfiable)
{
    unsatisfiable = false;
    static const QRegularExpression range("^bytes=(\\d+)-(\\d*)$");
    const auto match = range.match(QString::fromLatin1(header.trimmed()));
    if (!match.hasMatch())
        return std::nullopt;

    const qint64 start = match.captured(1).toLongLong();
    if (start >= size) {
        unsatisfiable = true;
        return std::nullopt;
    }
    const qint64 end = match.captured(2).isEmpty() ? size - 1 : match.captured(2).toLongLong();
    if (end < start)
        return std::nullopt;
    return ByteRange { start, std::min(end, size - 1) };
}

}

ComicFileControllerV3::ComicFileControllerV3(int libraryId, ComicId comicId)
    : libraryId(libraryId), comicId(comicId)
{
}

void ComicFileControllerV3::service(HttpRequest &request, HttpResponse &response)
{
    const auto comic = DBHelper::getComicInfo(libraryId, comicId.value());
    if (!comic) {
        V3Response::notFound(response);
        return;
    }

    QFile file(DBHelper::getLibraries().getPath(libraryId) + comic->file.path);
    if (!file.open(QIODevice::ReadOnly)) {
        V3Response::notFound(response);
        return;
    }

    const qint64 size = file.size();
    const auto etag = fileETag(QFileInfo(file));
    // a range of another version of the file is not used, the whole file is sent (RFC 9110 13.1.5)
    const auto ifRange = request.getHeader("If-Range");
    bool unsatisfiable = false;
    const auto range = ifRange.isEmpty() || ifRange == etag ? parseRange(request.getHeader("Range"), size, unsatisfiable) : std::nullopt;
    if (unsatisfiable) {
        response.setStatus(416, "Range Not Satisfiable");
        response.setHeader("Content-Range", "bytes */" + QByteArray::number(size));
        response.write("", true);
        return;
    }

    const qint64 start = range ? range->start : 0;
    if (!file.seek(start)) {
        V3Response::serverError(response);
        return;
    }

    const qint64 length = range ? range->end - range->start + 1 : size;
    if (range) {
        response.setStatus(206, "Partial Content");
        response.setHeader("Content-Range", QString("bytes %1-%2/%3").arg(range->start).arg(range->end).arg(size).toLatin1());
    }
    response.setHeader("Content-Type", "application/octet-stream");
    response.setHeader("Accept-Ranges", "bytes");
    response.setHeader("ETag", etag);
    response.setHeader("Content-Length", QByteArray::number(length));
    // set before the first write: if the file can not be read later, the closed connection tells the client that bytes are missing
    response.setHeader("Connection", "close");

    qint64 remaining = length;
    while (remaining > 0 && response.isConnected()) {
        const QByteArray chunk = file.read(std::min<qint64>(remaining, 65536));
        if (chunk.isEmpty())
            break;
        remaining -= chunk.size();
        response.write(chunk, remaining == 0);
    }
}
