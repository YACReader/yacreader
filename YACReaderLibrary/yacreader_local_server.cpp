#include "yacreader_local_server.h"

#include "QsLog.h"
#include "comic_db.h"
#include "db_helper.h"
#include "yacreader_global.h"

#include <QDeadlineTimer>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using namespace YACReader;

QMutex YACReaderClientConnectionWorker::dbMutex;
// int YACReaderClientConnectionWorker::count = 0;
YACReaderLocalServer::YACReaderLocalServer(QObject *parent)
    : QObject(parent)
{
    localServer = new QLocalServer(this);
    QLocalServer::removeServer(YACREADERLIBRARY_GUID);
    if (!localServer->listen(YACREADERLIBRARY_GUID)) {
        QLOG_ERROR() << "Unable to create local server";
    }

    connect(localServer, &QLocalServer::newConnection, this, &YACReaderLocalServer::sendResponse);
}

bool YACReaderLocalServer::isListening()
{
    return localServer->isListening();
}

/*void YACReaderLocalServer::run()
{
        while(1)
                exec();
}*/

void YACReaderLocalServer::sendResponse()
{
    QLocalSocket *clientConnection = localServer->nextPendingConnection();
    // connect(clientConnection, SIGNAL(disconnected()),clientConnection, SLOT(deleteLater()));
    clientConnection->setParent(0);

    auto worker = new YACReaderClientConnectionWorker(clientConnection);
    if (worker != 0) {
        clientConnection->moveToThread(worker);
        connect(worker, &YACReaderClientConnectionWorker::activationRequested, this, &YACReaderLocalServer::activationRequested);
        connect(worker, &YACReaderClientConnectionWorker::comicUpdated, this, &YACReaderLocalServer::comicUpdated);
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    }

    QLOG_TRACE() << "connection incoming";
    // clientConnection->waitForBytesWritten();*/
    // clientConnection->disconnectFromServer();
}

bool YACReaderLocalServer::isRunning(RunningInstanceAction action)
{
    QLocalSocket socket;
    socket.connectToServer(YACREADERLIBRARY_GUID);
    if (!socket.waitForConnected(500))
        return false;

    if (action == RunningInstanceAction::ActivateWindow) {
#ifdef Q_OS_WIN
        // Pass the launcher's foreground permission to the existing instance.
        ULONG pid = 0;
        if (GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(socket.socketDescriptor()), &pid))
            AllowSetForegroundWindow(pid);
#endif
        QByteArray request;
        QDataStream out(&request, QIODevice::WriteOnly);
        out << quint32(sizeof(quint8)) << quint8(YACReader::ActivateLibraryWindow);
        QDeadlineTimer deadline(2000);
        bool sent = out.status() == QDataStream::Ok && socket.write(request) == request.size();
        while (sent && socket.bytesToWrite() > 0)
            sent = !deadline.hasExpired() && socket.waitForBytesWritten(deadline.remainingTime());
        if (!sent)
            QLOG_WARN() << "Unable to request library window activation" << socket.errorString();
    }
    return true;
}

void YACReaderLocalServer::close()
{
    localServer->close();
}

YACReaderClientConnectionWorker::YACReaderClientConnectionWorker(QLocalSocket *cc)
    : QThread(), clientConnection(cc)
{
}

YACReaderClientConnectionWorker::~YACReaderClientConnectionWorker()
{
}
/*#include <QFile>
#include <QTextStream>
#include <QDateTime>*/
void YACReaderClientConnectionWorker::run()
{
    /*{
        QFile f(QString("c:/temp/thread%1.txt").arg(count));
        f.open(QIODevice::Append);
        QTextStream out(&f);
        out << QString("Thread%1 starts").arg(count) << endl;
        f.close();
        }
        uint t1 = QDateTime::currentMSecsSinceEpoch();*/

    quint64 libraryId;
    ComicDB comic;
    OpenComicSource source = { OpenComicSource::ReadingList, 0 };
    qulonglong nextComicId;
    int tries = 0;
    int dataAvailable = 0;
    QByteArray packageSize;
    clientConnection->waitForReadyRead(1000);
    while (((long unsigned int)packageSize.size() < sizeof(quint32)) && (tries < 20)) {
        packageSize.append(clientConnection->read(sizeof(quint32) - packageSize.size()));
        clientConnection->waitForReadyRead(100);
        if (dataAvailable == packageSize.size()) {
            tries++;
        }
        dataAvailable = packageSize.size();
    }
    if (tries == 20) {
        QLOG_ERROR() << "Local connection: unable to read the message size" << clientConnection->errorString();
        return;
    }

    QDataStream sizeStream(packageSize);
    sizeStream.setVersion(QDataStream::Qt_4_8);
    quint32 totalSize = 0;
    sizeStream >> totalSize;

    tries = 0;
    QByteArray data;
    int dataRead = 0;
    while ((quint32)data.size() < totalSize && tries < 200) {
        data.append(clientConnection->readAll());
        if ((quint32)data.length() < totalSize)
            clientConnection->waitForReadyRead(100);
        if (dataRead == data.length()) // no bytes were read
            tries++;
        dataRead = data.length();
    }
    if (tries == 200) {
        QLOG_ERROR() << QString("Local connection: unable to read message (%1,%2)").arg(data.size()).arg(totalSize);
        return;
    }
    QDataStream dataStream(data);
    quint8 msgType;
    dataStream >> msgType;

    switch (msgType) {
    case YACReader::ActivateLibraryWindow:
        emit activationRequested();
        break;
    case YACReader::RequestComicInfo: {
        dataStream >> libraryId;
        dataStream >> source;
        dataStream >> comic;

        QList<ComicDB> siblings;
        qint32 position = -1;

        if (source.source == OpenComicSource::ReadingList) {
            getComicInfoFromReadingList(libraryId, source, comic, siblings, position);
        } else {
            getComicInfo(libraryId, comic, siblings, position);
        }

        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_4_8);
        out << (quint32)0;
        out << comic;
        out << siblings;
        out << position;
        out.device()->seek(0);
        out << (quint32)(block.size() - sizeof(quint32));

        int written = 0;
        tries = 0;
        while (written != block.size() && tries < 200) {
            int ret = clientConnection->write(block);
            clientConnection->waitForBytesWritten(10);
            if (ret != -1) {
                written += ret;
                clientConnection->flush();
            } else
                tries++;
        }
        if (tries == 200 && written != block.size()) {
            QLOG_ERROR() << QString("Local connection (comic info requested): unable to send response (%1,%2)").arg(written).arg(block.size());
        }
        break;
    }
    case YACReader::SendComicInfo: {
        bool nextComicInfoAvailable;

        dataStream >> libraryId;
        dataStream >> comic;

        if (dataStream.atEnd()) {
            nextComicInfoAvailable = false;
        } else {
            nextComicInfoAvailable = true;
            dataStream >> nextComicId;
        }

        if (nextComicInfoAvailable) {
            updateComic(libraryId, comic, nextComicId);
        } else {
            updateComic(libraryId, comic);
        }
        break;
    }
    }

    clientConnection->waitForDisconnected();
    clientConnection->deleteLater();
    /*count++;
        uint t2 = QDateTime::currentMSecsSinceEpoch();
        {
        QFile f(QString("c:/temp/thread%1.txt").arg(count));
        f.open(QIODevice::Append);
        QTextStream out(&f);
        out << QString("Thread%1 ends : time - %2").arg(count).arg(t2-t1) << endl;
        f.close();
        }*/
}

static ComicDB loadRequestedComic(quint64 libraryId, qulonglong id)
{
    if (auto comic = DBHelper::getComicInfo(libraryId, id)) {
        return *comic;
    }

    ComicDB missing;
    missing.file.id = ComicId(id);
    return missing;
}

void YACReaderClientConnectionWorker::getComicInfo(quint64 libraryId, ComicDB &comic, QList<ComicDB> &siblings, qint32 &position)
{
    QMutexLocker locker(&dbMutex);
    comic = loadRequestedComic(libraryId, comic.file.id.value());
    siblings = DBHelper::getSiblings(libraryId, comic.file.folderId.value());
    position = siblings.indexOf(comic);
}

void YACReaderClientConnectionWorker::getComicInfoFromReadingList(quint64 libraryId, const OpenComicSource &source, ComicDB &comic, QList<ComicDB> &siblings, qint32 &position)
{
    QMutexLocker locker(&dbMutex);
    comic = loadRequestedComic(libraryId, comic.file.id.value());
    QList<ListItemId> entryIds;
    siblings = DBHelper::getReadingListFullContent(libraryId, source.sourceId, &entryIds);

    // the entry can be gone, or show another comic, since the library started the reader
    position = -1;
    for (qsizetype i = 0; i < entryIds.size(); i++) {
        if (entryIds.at(i).id == source.entryId && siblings.at(i) == comic) {
            position = i;
            break;
        }
    }
    if (position == -1)
        position = siblings.indexOf(comic);
}

// The reader sends only its current page: the last page means that the comic was read. The other updates of a comic
// must not apply this rule, or a new comic or an unread comic with 1 page becomes read.
static void markAsReadOnTheLastPage(ComicInfo &info)
{
    if (info.currentPage == info.numPages.toInt()) {
        info.read = true;
    }
}

void YACReaderClientConnectionWorker::updateComic(quint64 libraryId, ComicDB &comic)
{
    QMutexLocker locker(&dbMutex);
    markAsReadOnTheLastPage(comic.info);
    DBHelper::update(libraryId, comic.info);
    emit comicUpdated(libraryId, comic);
}

void YACReaderClientConnectionWorker::updateComic(quint64 libraryId, ComicDB &comic, qulonglong nextComicId)
{
    QMutexLocker locker(&dbMutex);
    markAsReadOnTheLastPage(comic.info);
    DBHelper::update(libraryId, comic.info);
    DBHelper::setComicAsReading(libraryId, ComicId(nextComicId));

    emit comicUpdated(libraryId, comic);
}
