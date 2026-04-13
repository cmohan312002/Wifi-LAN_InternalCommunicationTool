#ifndef NETWORKMANAGER_H
#define NETWORKMANAGER_H

#include <QObject>
#include <QUdpSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QMap>
#include <QTimer>
#include <QNetworkInterface>

class NetworkManager : public QObject
{
    Q_OBJECT
public:
    explicit NetworkManager(QObject *parent = nullptr);
    ~NetworkManager();

    void setUsername(const QString &username);
    void startDiscovery();
    void stopDiscovery();
    void sendMessageToAll(const QString &message, const QString &type = "MSG");
    void sendPrivateMessage(const QString &ipAddress, const QString &message, const QString &type = "MSG");
    void sendDataToUser(const QString &ipAddress, const QByteArray &data);
    QStringList getOnlineUsers() const;

signals:
    void userDiscovered(const QString &username, const QString &ipAddress);
    void userRemoved(const QString &ipAddress);
    void messageReceived(const QString &sender, const QString &target, const QString &message, const QString &type);
    void fileTransferRequest(const QString &sender, const QString &fileName, qint64 size);
    void connectionStatusChanged(const QString &ip, bool connected);

private slots:
    void onUdpReadyRead();
    void onNewTcpConnection();
    void onTcpReadyRead();
    void onTcpDisconnected();
    void onAnnounceTimer();

private:
    QMap<QString, QDateTime> lastSeen;   // IP -> last seen time
    QTimer *cleanupTimer;
    void cleanupStaleUsers();
    static constexpr int USER_TIMEOUT_SECS = 15;


    QHash<QTcpSocket*, QByteArray> readBuffers;  // per-socket accumulation buffer
    void sendRawToUser(const QString &ipAddress, const QByteArray &payload);

    void processMulticastDatagram(const QByteArray &data, const QHostAddress &sender);
    void processTcpData(QTcpSocket *socket);
    void sendMulticast(const QString &type);
    void connectToPeer(const QString &ipAddress);
    void addKnownUser(const QString &username, const QString &ipAddress);
    QNetworkInterface getActiveMulticastInterface() const;
    bool shouldConnectTo(const QString &ipAddress) const;

    QUdpSocket *udpSocket;
    QTcpServer *tcpServer;
    QMap<QString, QTcpSocket*> tcpSockets;      // IP -> Socket
    QMap<QString, QString> knownUsers;           // IP -> Username
    QTimer *announceTimer;
    QString myUsername;

    static const QString MULTICAST_GROUP;
    static constexpr quint16 MULTICAST_PORT = 43801;
    static constexpr quint16 TCP_PORT = 17116;
};

#endif // NETWORKMANAGER_H
