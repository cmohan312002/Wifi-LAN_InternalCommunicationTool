#ifndef FILECLIENT_H
#define FILECLIENT_H

#include <QObject>
#include <QTcpSocket>
#include <QFile>
#include <QTimer>
#include <QMap>   // ✅ IMPORTANT

class FileClient : public QObject
{
    Q_OBJECT
public:
    explicit FileClient(QObject *parent = nullptr);
    void setUsername(const QString &username);
    void sendFile(const QString &host, const QString &filePath);
    void sendFolder(const QString &host, const QString &folderPath);

signals:
    void transferProgress(qint64 bytesSent, qint64 totalBytes);
    void transferComplete();
    void errorOccurred(const QString &error);

private slots:
    void onConnected(QTcpSocket *socket);
    void onBytesWritten(QTcpSocket *socket, qint64 bytes);
    void onDisconnected(QTcpSocket *socket);
    void sendNextChunk(QTcpSocket *socket);

private:
    struct Transfer {
        QTcpSocket *socket;
        QFile *file;
        qint64 totalBytes;
        qint64 bytesWritten;
        QString filePath;
    };

    QMap<QTcpSocket*, Transfer*> transfers;

    void startFileTransfer(const QString &host, const QString &path);

    QString myUsername;
};

#endif // FILECLIENT_H
