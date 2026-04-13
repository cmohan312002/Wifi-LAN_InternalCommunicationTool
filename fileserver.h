#pragma once

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QFile>
#include <QMap>

class FileServer : public QObject
{
    Q_OBJECT

public:
    explicit FileServer(QObject *parent = nullptr);

    bool startServer(quint16 startPort = 17117, int maxAttempts = 5);
    void stopServer();
    quint16 port() const { return m_port; }

signals:
    void serverStarted(quint16 port);
    void serverStartFailed(const QString &reason);

    // FIX: both signals now carry sender name + sender IP for correct routing
    // Emitted when the header arrives and transfer begins
    void fileTransferStarted(const QString &senderName, const QString &senderIp,
                             const QString &fileName, qint64 totalSize);
    // Emitted when the file is fully written to disk
    void fileReceived(const QString &senderName, const QString &senderIp,
                      const QString &fileName);

    void receiveProgress(qint64 received, qint64 total);
    void errorOccurred(const QString &error);

private slots:
    void onNewConnection();
    void onReadyRead();
    void onDisconnected();

private:
    void processFileData(QTcpSocket *socket);

    QTcpServer               *server;
    quint16                   m_port;

    // Per-socket state
    QMap<QTcpSocket*, QByteArray> socketBuffers;   // accumulation buffer
    QMap<QTcpSocket*, QFile*>     pendingFiles;
    QMap<QTcpSocket*, qint64>     expectedSizes;
    QMap<QTcpSocket*, qint64>     receivedSizes;
    QMap<QTcpSocket*, QString>    senderNames;      // FIX: track sender username
    QMap<QTcpSocket*, QString>    senderIps;        // FIX: track sender IP
};
