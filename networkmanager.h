#pragma once
#include <QObject>
#include <QUdpSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QMap>
#include <QDateTime>
#include <QNetworkInterface>
#include <QStringList>

class NetworkManager : public QObject
{
    Q_OBJECT
public:
    explicit NetworkManager(QObject *parent = nullptr);
    ~NetworkManager();

    void setUsername(const QString &username);
    void startDiscovery();
    void stopDiscovery();

    // Send text/code message to all connected peers
    void sendToAll(const QString &message, const QString &type = "MSG");

    // Send raw bytes (file) to one specific peer IP
    void sendRawToPeer(const QString &ip, const QByteArray &data);

    // Returns IPs of peers that are currently in ConnectedState
    QStringList connectedPeerIps() const;

    QMap<QString, QString> onlineUsers() const { return knownUsers; }

    static const quint16 UDP_PORT = 45678;
    static const quint16 TCP_PORT = 45679;
    static const QString MULTICAST_GROUP;

signals:
    void userJoined(const QString &username, const QString &ip);
    void userLeft(const QString &ip);
    void peerConnected(const QString &ip);
    void peerDisconnected(const QString &ip);
    void messageReceived(const QString &senderName, const QString &content,
                         const QString &type);
    // Delivers raw FILE_HEADER frame bytes — MainWindow forwards to FileServer
    void fileDataReceived(const QString &senderName, const QString &senderIp,
                          const QByteArray &frameData);

private slots:
    void onUdpReadyRead();
    void onAnnounceTimer();
    void onNewTcpConnection();
    void onTcpReadyRead();
    void onTcpDisconnected();
    void cleanupStaleUsers();

private:
    void sendMulticast(const QString &type);
    void connectToPeer(const QString &ip);
    void processTcpData(QTcpSocket *socket);
    QNetworkInterface bestInterface() const;
    QString myIp() const;

    QUdpSocket  *udpSocket;
    QTcpServer  *tcpServer;
    QTimer      *announceTimer;
    QTimer      *cleanupTimer;

    QString myUsername;

    QMap<QString, QTcpSocket*> peers;      // ip → socket
    QMap<QTcpSocket*, QByteArray> readBufs;// socket → reassembly buffer

    QMap<QString, QString>   knownUsers;   // ip → username
    QMap<QString, QDateTime> lastSeen;     // ip → last UDP time

    static const int STALE_SECS = 15;
};
