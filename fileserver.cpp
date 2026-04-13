#include "FileServer.h"
#include <QDataStream>
#include <QDir>
#include <QStandardPaths>
#include <QDebug>
#include <QFileInfo>

FileServer::FileServer(QObject *parent)
    : QObject(parent)
    , server(new QTcpServer(this))
    , m_port(0)
{
    connect(server, &QTcpServer::newConnection, this, &FileServer::onNewConnection);
}

bool FileServer::startServer(quint16 startPort, int maxAttempts)
{
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        quint16 port = startPort + attempt;
        if (server->listen(QHostAddress::Any, port)) {
            m_port = port;
            qDebug() << "File server started on port" << port;
            emit serverStarted(port);
            return true;
        }
        qDebug() << "Failed to bind to port" << port << ":" << server->errorString();
    }
    emit serverStartFailed(
        QString("Could not start file server on ports %1-%2: %3")
            .arg(startPort).arg(startPort + maxAttempts - 1)
            .arg(server->errorString()));
    return false;
}

void FileServer::stopServer()
{
    server->close();
    m_port = 0;
}

void FileServer::onNewConnection()
{
    while (server->hasPendingConnections()) {
        QTcpSocket *socket = server->nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead,    this, &FileServer::onReadyRead);
        connect(socket, &QTcpSocket::disconnected, this, &FileServer::onDisconnected);

        // Initialise per-socket state
        socketBuffers[socket]    = QByteArray();
        pendingFiles[socket]     = nullptr;
        expectedSizes[socket]    = 0;
        receivedSizes[socket]    = 0;
        senderNames[socket]      = QString();       // FIX: track sender per socket
        senderIps[socket]        = socket->peerAddress().toString();  // FIX: capture IP at connect time
    }
}

void FileServer::onReadyRead()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) return;
    processFileData(socket);
}

// ---------------------------------------------------------------------------
//  Protocol written by FileClient:
//    [quint32 headerLen][header payload]  then  raw file bytes
//  Header payload (QDataStream):  QString type, QString sender, QString fileName, qint64 totalSize
// ---------------------------------------------------------------------------
void FileServer::processFileData(QTcpSocket *socket)
{
    // Accumulate into the per-socket buffer
    socketBuffers[socket] += socket->readAll();
    QByteArray &buf = socketBuffers[socket];

    // ---- Phase 1: parse the header if we haven't yet ----
    if (expectedSizes[socket] == 0) {
        // Need at least 4 bytes for the header-length prefix
        if (buf.size() < static_cast<int>(sizeof(quint32))) return;

        QDataStream lenStream(buf);
        lenStream.setVersion(QDataStream::Qt_5_12);
        quint32 headerLen = 0;
        lenStream >> headerLen;

        // Wait until the full header has arrived
        if (buf.size() < static_cast<int>(sizeof(quint32) + headerLen)) return;

        // Extract and parse the header
        QByteArray headerData = buf.mid(sizeof(quint32), headerLen);
        buf.remove(0, sizeof(quint32) + headerLen);   // consume header bytes

        QDataStream headerStream(headerData);
        headerStream.setVersion(QDataStream::Qt_5_12);
        QString type, sender, fileName;
        qint64 totalSize = 0;
        headerStream >> type >> sender >> fileName >> totalSize;

        if (type != "FILE_HEADER" || totalSize <= 0) {
            qDebug() << "FileServer: invalid header, type=" << type;
            socket->disconnectFromHost();
            return;
        }

        // FIX: store sender name so we can route to the right conversation later
        senderNames[socket]   = sender;
        expectedSizes[socket] = totalSize;

        QString saveDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                        + "/MarknStamp_Share";
        QDir().mkpath(saveDir);
        QString savePath = saveDir + "/" + fileName;

        QFile *file = new QFile(savePath);
        if (!file->open(QIODevice::WriteOnly)) {
            emit errorOccurred("Cannot create file: " + fileName);
            delete file;
            socket->disconnectFromHost();
            return;
        }
        pendingFiles[socket]  = file;
        receivedSizes[socket] = 0;

        // FIX: emit with sender name AND sender IP so MainWindow can route correctly
        emit fileTransferStarted(sender, senderIps[socket], fileName, totalSize);
    }

    // ---- Phase 2: write buffered file bytes ----
    QFile *file = pendingFiles[socket];
    if (!file || buf.isEmpty()) return;

    file->write(buf);
    receivedSizes[socket] += buf.size();
    buf.clear();

    emit receiveProgress(receivedSizes[socket], expectedSizes[socket]);

    if (receivedSizes[socket] >= expectedSizes[socket]) {
        QString finishedName = QFileInfo(file->fileName()).fileName();
        file->close();
        file->deleteLater();
        pendingFiles.remove(socket);
        expectedSizes.remove(socket);
        receivedSizes.remove(socket);

        // FIX: emit completion with sender info still available
        emit fileReceived(senderNames[socket], senderIps[socket], finishedName);
        senderNames.remove(socket);
        senderIps.remove(socket);
        socket->disconnectFromHost();
    }
}

void FileServer::onDisconnected()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) return;

    if (pendingFiles.contains(socket)) {
        QFile *file = pendingFiles.take(socket);
        if (file) { file->close(); file->deleteLater(); }
    }
    socketBuffers.remove(socket);
    expectedSizes.remove(socket);
    receivedSizes.remove(socket);
    senderNames.remove(socket);
    senderIps.remove(socket);
    socket->deleteLater();
}
