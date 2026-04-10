#include "FileServer.h"
#include <QDataStream>
#include <QDir>
#include <QStandardPaths>
#include <QDebug>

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
        } else {
            qDebug() << "Failed to bind to port" << port << ":" << server->errorString();
        }
    }

    QString errorMsg = QString("Could not start file server on ports %1-%2: %3")
                       .arg(startPort).arg(startPort + maxAttempts - 1)
                       .arg(server->errorString());
    emit serverStartFailed(errorMsg);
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
        connect(socket, &QTcpSocket::readyRead, this, &FileServer::onReadyRead);
        connect(socket, &QTcpSocket::disconnected, this, &FileServer::onDisconnected);

        pendingFiles[socket] = nullptr;
        expectedSizes[socket] = 0;
        receivedSizes[socket] = 0;
    }
}

void FileServer::onReadyRead()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) return;
    processFileData(socket);
}

void FileServer::processFileData(QTcpSocket *socket)
{
    QDataStream in(socket);
    in.setVersion(QDataStream::Qt_5_12);

    if (expectedSizes[socket] == 0) {
        if (socket->bytesAvailable() < (qint64)(sizeof(qint64) + 256)) return;

        QString type, sender, fileName;
        qint64 totalSize;
        in >> type >> sender >> fileName >> totalSize;
        if (type != "FILE_HEADER") return;

        expectedSizes[socket] = totalSize;

        QString saveDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                        + "/MarknStamp_Share";
        QDir().mkpath(saveDir);
        QString savePath = saveDir + "/" + fileName;

        QFile *file = new QFile(savePath);
        if (!file->open(QIODevice::WriteOnly)) {
            emit errorOccurred("Cannot create file: " + fileName);
            socket->disconnectFromHost();
            return;
        }

        pendingFiles[socket] = file;
        receivedSizes[socket] = 0;
        emit fileReceived(fileName);
    }

    QFile *file = pendingFiles[socket];
    if (!file) return;

    QByteArray data = socket->readAll();
    file->write(data);
    receivedSizes[socket] += data.size();

    emit receiveProgress(receivedSizes[socket], expectedSizes[socket]);

    if (receivedSizes[socket] >= expectedSizes[socket]) {
        file->close();
        file->deleteLater();
        pendingFiles.remove(socket);
        expectedSizes.remove(socket);
        receivedSizes.remove(socket);
        emit fileReceived("Completed: " + QFileInfo(file->fileName()).fileName());
        socket->disconnectFromHost();
    }
}

void FileServer::onDisconnected()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) return;

    if (pendingFiles.contains(socket)) {
        QFile *file = pendingFiles.take(socket);
        if (file) {
            file->close();
            file->deleteLater();
        }
    }

    expectedSizes.remove(socket);
    receivedSizes.remove(socket);
    socket->deleteLater();
}
