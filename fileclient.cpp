#include "FileClient.h"
#include <QDataStream>
#include <QFileInfo>
#include <QDir>
#include <QTimer>
#include <QDebug>

FileClient::FileClient(QObject *parent)
    : QObject(parent)
    , socket(nullptr)
    , currentFile(nullptr)
    , totalBytes(0)
    , bytesWritten(0)
{
}

void FileClient::setUsername(const QString &username)
{
    myUsername = username;
}

void FileClient::sendFile(const QString &host, const QString &filePath)
{
    startFileTransfer(host, filePath);
}

void FileClient::sendFolder(const QString &host, const QString &folderPath)
{
    Q_UNUSED(folderPath)
    emit errorOccurred("Folder sending not implemented. Please zip first.");
}

void FileClient::startFileTransfer(const QString &host, const QString &path)
{
    QFileInfo info(path);
    if (!info.exists()) {
        emit errorOccurred("File does not exist: " + path);
        return;
    }
    if (info.isDir()) {
        emit errorOccurred("Folder sending not implemented. Please zip first.");
        return;
    }

    currentFile = new QFile(path);
    if (!currentFile->open(QIODevice::ReadOnly)) {
        emit errorOccurred("Cannot open file: " + path);
        delete currentFile;
        currentFile = nullptr;
        return;
    }

    totalBytes       = currentFile->size();
    bytesWritten     = 0;
    currentFilePath  = path;

    socket = new QTcpSocket(this);
    connect(socket, &QTcpSocket::connected,    this, &FileClient::onConnected);
    connect(socket, &QTcpSocket::bytesWritten, this, &FileClient::onBytesWritten);
    connect(socket, &QTcpSocket::disconnected, this, &FileClient::onDisconnected);

    socket->connectToHost(host, 17117);
}

void FileClient::onConnected()
{
    // FIX: build header payload first, then prefix it with its own length.
    // FileServer reads [quint32 headerLen][header bytes] then raw file data.
    QByteArray headerPayload;
    {
        QDataStream hs(&headerPayload, QIODevice::WriteOnly);
        hs.setVersion(QDataStream::Qt_5_12);
        hs << QString("FILE_HEADER")
           << myUsername
           << QFileInfo(currentFilePath).fileName()
           << totalBytes;
    }

    QByteArray frame;
    {
        QDataStream fs(&frame, QIODevice::WriteOnly);
        fs.setVersion(QDataStream::Qt_5_12);
        fs << static_cast<quint32>(headerPayload.size());
    }
    frame += headerPayload;

    socket->write(frame);
    socket->flush();

    // Send file data immediately after — server buffers everything
    sendNextChunk();
}

void FileClient::sendNextChunk()
{
    if (!currentFile || !socket) return;

    if (bytesWritten >= totalBytes) {
        currentFile->close();
        currentFile->deleteLater();
        currentFile = nullptr;
        emit transferComplete();
        socket->disconnectFromHost();
        return;
    }

    QByteArray chunk = currentFile->read(65536);   // 64 KB chunks
    if (chunk.isEmpty()) {
        currentFile->close();
        currentFile->deleteLater();
        currentFile = nullptr;
        emit transferComplete();
        socket->disconnectFromHost();
        return;
    }

    socket->write(chunk);
    bytesWritten += chunk.size();
    emit transferProgress(bytesWritten, totalBytes);

    if (bytesWritten < totalBytes)
        QTimer::singleShot(0, this, &FileClient::sendNextChunk);
    else {
        currentFile->close();
        currentFile->deleteLater();
        currentFile = nullptr;
        emit transferComplete();
        socket->disconnectFromHost();
    }
}

void FileClient::onBytesWritten(qint64 bytes)
{
    Q_UNUSED(bytes)
}

void FileClient::onDisconnected()
{
    if (currentFile) {
        currentFile->close();
        currentFile->deleteLater();
        currentFile = nullptr;
    }
    if (socket) {
        socket->deleteLater();
        socket = nullptr;
    }
}
