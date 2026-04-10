#ifndef FILECLIENT_H
#define FILECLIENT_H

#include <QObject>
#include <QTcpSocket>
#include <QFile>
#include <QTimer>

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
    void onConnected();
    void onBytesWritten(qint64 bytes);
    void onDisconnected();
    void sendNextChunk();

private:
    void startFileTransfer(const QString &host, const QString &path);

    QTcpSocket *socket;
    QFile *currentFile;
    qint64 totalBytes;
    qint64 bytesWritten;
    QString currentFilePath;
    QString myUsername;
};

#endif // FILECLIENT_H
