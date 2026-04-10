#include "FileClient.h"
#include <QDataStream>
#include <QFileInfo>
#include <QDir>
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
    // For simplicity, we send folder as is (not zipped)
    // In production, you might want to zip first
    startFileTransfer(host, folderPath);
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

    totalBytes = currentFile->size();
    bytesWritten = 0;
    currentFilePath = path;

    socket = new QTcpSocket(this);
    connect(socket, &QTcpSocket::connected, this, &FileClient::onConnected);
    connect(socket, &QTcpSocket::bytesWritten, this, &FileClient::onBytesWritten);
    connect(socket, &QTcpSocket::disconnected, this, &FileClient::onDisconnected);

    socket->connectToHost(host, 17117);
}

void FileClient::onConnected()
{
    QByteArray header;
    QDataStream stream(&header, QIODevice::WriteOnly);
    stream << QString("FILE_HEADER") << myUsername << QFileInfo(currentFilePath).fileName() << totalBytes;
    socket->write(header);
    socket->flush();

    sendNextChunk();
}

void FileClient::sendNextChunk()
{
    if (!currentFile || bytesWritten >= totalBytes) {
        socket->disconnectFromHost();
        return;
    }

    QByteArray chunk = currentFile->read(65536);
    if (chunk.isEmpty()) {
        socket->disconnectFromHost();
        return;
    }

    socket->write(chunk);
    bytesWritten += chunk.size();
    emit transferProgress(bytesWritten, totalBytes);

    if (bytesWritten < totalBytes) {
        QTimer::singleShot(0, this, &FileClient::sendNextChunk);
    } else {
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
    // Progress already emitted in sendNextChunk
}

void FileClient::onDisconnected()
{
    if (currentFile) {
        currentFile->close();
        currentFile->deleteLater();
        currentFile = nullptr;
    }
    socket->deleteLater();
    socket = nullptr;
}
