#include "FileClient.h"
#include <QDataStream>
#include <QFileInfo>
#include <QDir>
#include <QTimer>
#include <QDebug>
FileClient::FileClient(QObject *parent)
    : QObject(parent)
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
    if (!info.exists()) return;

    QTcpSocket *socket = new QTcpSocket(this);
    QFile *file = new QFile(path);

    if (!file->open(QIODevice::ReadOnly)) return;

    Transfer *t = new Transfer{
        socket,
        file,
        file->size(),
        0,
        path
    };

    transfers[socket] = t;

    connect(socket, &QTcpSocket::connected, this, [this, socket]() {
        onConnected(socket);
    });

    connect(socket, &QTcpSocket::bytesWritten, this, [this, socket](qint64 b) {
        onBytesWritten(socket, b);
    });

    connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
        onDisconnected(socket);
    });

    socket->connectToHost(host, 17117);
}
void FileClient::onConnected(QTcpSocket *socket)
{
    if (!transfers.contains(socket)) return;
    Transfer *t = transfers[socket];

    QByteArray headerPayload;
    QDataStream hs(&headerPayload, QIODevice::WriteOnly);
    hs.setVersion(QDataStream::Qt_5_12);

    hs << QString("FILE_HEADER")
       << myUsername
       << QFileInfo(t->filePath).fileName()
       << t->totalBytes;

    QByteArray frame;
    QDataStream fs(&frame, QIODevice::WriteOnly);
    fs.setVersion(QDataStream::Qt_5_12);

    fs << static_cast<quint32>(headerPayload.size());
    frame += headerPayload;

    socket->write(frame);
    socket->flush();

    sendNextChunk(socket);
}
void FileClient::sendNextChunk(QTcpSocket *socket)
{
    Transfer *t = transfers[socket];

    if (t->bytesWritten >= t->totalBytes) {
        t->file->close();
        emit transferComplete();
        socket->disconnectFromHost();
        return;
    }

    QByteArray chunk = t->file->read(65536);
    socket->write(chunk);

    t->bytesWritten += chunk.size();
    emit transferProgress(t->bytesWritten, t->totalBytes);

    QTimer::singleShot(0, this, [this, socket]() {
        sendNextChunk(socket);
    });
}
void FileClient::onBytesWritten(QTcpSocket *socket, qint64 bytes)
{
    Q_UNUSED(socket)
    Q_UNUSED(bytes)
}
void FileClient::onDisconnected(QTcpSocket *socket)
{
    Transfer *t = transfers.take(socket);

    if (t) {
        t->file->close();
        delete t->file;
        delete t;
    }

    socket->deleteLater();
}
