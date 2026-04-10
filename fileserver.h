#ifndef FILESERVER_H
#define FILESERVER_H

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
    bool startServer(quint16 startPort = 17116, int maxAttempts = 5);
    void stopServer();
    quint16 serverPort() const { return m_port; }

signals:
    void fileReceived(const QString &fileName);
    void receiveProgress(qint64 bytesReceived, qint64 totalBytes);
    void errorOccurred(const QString &error);
    void serverStarted(quint16 port);
    void serverStartFailed(const QString &reason);

private slots:
    void onNewConnection();
    void onReadyRead();
    void onDisconnected();

private:
    void processFileData(QTcpSocket *socket);

    QTcpServer *server;
    QMap<QTcpSocket*, QFile*> pendingFiles;
    QMap<QTcpSocket*, qint64> expectedSizes;
    QMap<QTcpSocket*, qint64> receivedSizes;
    quint16 m_port;
};

#endif // FILESERVER_H
