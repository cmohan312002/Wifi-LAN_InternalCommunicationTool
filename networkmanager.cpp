#include "NetworkManager.h"
#include <QNetworkDatagram>
#include <QDataStream>
#include <QNetworkInterface>
#include <QDebug>
#include<QDateTime>

const QString NetworkManager::MULTICAST_GROUP = QStringLiteral("239.255.43.21");

NetworkManager::NetworkManager(QObject *parent)
    : QObject(parent)
    , udpSocket(new QUdpSocket(this))
    , tcpServer(new QTcpServer(this))
    , announceTimer(new QTimer(this))
{
    // Set up UDP multicast
    bool bound = udpSocket->bind(QHostAddress::AnyIPv4, MULTICAST_PORT,
                                 QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint);
    if (!bound) {
        qDebug() << "FATAL: Failed to bind UDP socket:" << udpSocket->errorString();
        return;
    }
    cleanupTimer = new QTimer(this);
    cleanupTimer->setInterval(5000);
    connect(cleanupTimer, &QTimer::timeout, this, &NetworkManager::cleanupStaleUsers);
    cleanupTimer->start();
    QNetworkInterface activeInterface = getActiveMulticastInterface();
    if (activeInterface.isValid()) {
        qDebug() << "Using network interface:" << activeInterface.humanReadableName();
        udpSocket->setMulticastInterface(activeInterface);
        if (udpSocket->joinMulticastGroup(QHostAddress(MULTICAST_GROUP), activeInterface)) {
            qDebug() << "Successfully joined multicast group on interface:" << activeInterface.humanReadableName();
        } else {
            qDebug() << "Failed to join multicast group:" << udpSocket->errorString();
        }
    } else {
        qDebug() << "No valid multicast interface found. Falling back to default (may not work).";
        udpSocket->joinMulticastGroup(QHostAddress(MULTICAST_GROUP));
    }

    connect(udpSocket, &QUdpSocket::readyRead, this, &NetworkManager::onUdpReadyRead);

    // TCP server for incoming connections
    connect(tcpServer, &QTcpServer::newConnection, this, &NetworkManager::onNewTcpConnection);
    tcpServer->listen(QHostAddress::Any, TCP_PORT);

    // Announce every 5 seconds
    announceTimer->setInterval(5000);
    connect(announceTimer, &QTimer::timeout, this, &NetworkManager::onAnnounceTimer);
}

NetworkManager::~NetworkManager()
{
    udpSocket->leaveMulticastGroup(QHostAddress(MULTICAST_GROUP));
    for (QTcpSocket *s : tcpSockets.values())
        s->disconnectFromHost();
}

QNetworkInterface NetworkManager::getActiveMulticastInterface() const
{
    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    QNetworkInterface bestEthernet;
    QNetworkInterface bestWifi;
    QNetworkInterface fallback;

    for (const QNetworkInterface &iface : interfaces) {
        if (!iface.flags().testFlag(QNetworkInterface::IsUp) ||
            !iface.flags().testFlag(QNetworkInterface::CanMulticast) ||
            iface.flags().testFlag(QNetworkInterface::IsLoopBack)) {
            continue;
        }

        QString name = iface.name().toLower();
        QString hrName = iface.humanReadableName().toLower();

        // Exclude virtual adapters
        if (name.contains("vmnet") || name.contains("vmware") ||
            name.contains("virtualbox") || name.contains("vbox") ||
            name.contains("hyper-v") || name.contains("vpn") ||
            name.contains("tunnel") || name.contains("ppp") ||
            hrName.contains("virtual") || hrName.contains("vmware") ||
            hrName.contains("virtualbox") || hrName.contains("hyper-v")) {
            continue;
        }

        if (name.startsWith("eth") || name.startsWith("en") ||
            hrName.contains("ethernet") || hrName.contains("realtek") ||
            hrName.contains("intel") || hrName.contains("broadcom")) {
            bestEthernet = iface;
            break;
        }

        if (name.startsWith("wlan") || name.startsWith("wl") ||
            hrName.contains("wi-fi") || hrName.contains("wireless") ||
            hrName.contains("802.11")) {
            bestWifi = iface;
        }

        if (!fallback.isValid()) {
            fallback = iface;
        }
    }

    if (bestEthernet.isValid()) {
        qDebug() << "Selected Ethernet interface:" << bestEthernet.humanReadableName();
        return bestEthernet;
    }
    if (bestWifi.isValid()) {
        qDebug() << "Selected Wi-Fi interface:" << bestWifi.humanReadableName();
        return bestWifi;
    }
    if (fallback.isValid()) {
        qDebug() << "Selected fallback interface:" << fallback.humanReadableName();
        return fallback;
    }

    return QNetworkInterface();
}

bool NetworkManager::shouldConnectTo(const QString &ipAddress) const
{
    QNetworkInterface iface = getActiveMulticastInterface();
    if (!iface.isValid()) return true;
    QHostAddress ourAddr;
    for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
        if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol) {
            ourAddr = entry.ip();
            break;
        }
    }
    if (ourAddr.isNull()) return true;
    QString ourIp = ourAddr.toString();
    return ourIp < ipAddress;
}

void NetworkManager::setUsername(const QString &username)
{
    myUsername = username;
    if (!myUsername.isEmpty())
        startDiscovery();
}

void NetworkManager::startDiscovery()
{
    sendMulticast("HELLO");
    announceTimer->start();
}

void NetworkManager::stopDiscovery()
{
    announceTimer->stop();
    sendMulticast("BYE");
}

void NetworkManager::sendMulticast(const QString &type)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << type << myUsername;
    udpSocket->writeDatagram(data, QHostAddress(MULTICAST_GROUP), MULTICAST_PORT);
}

void NetworkManager::onAnnounceTimer()
{
    sendMulticast("HELLO");
}

void NetworkManager::onUdpReadyRead()
{
    while (udpSocket->hasPendingDatagrams()) {
        QNetworkDatagram datagram = udpSocket->receiveDatagram();
        processMulticastDatagram(datagram.data(), datagram.senderAddress());
    }
}

void NetworkManager::processMulticastDatagram(const QByteArray &data, const QHostAddress &sender)
{
    QDataStream stream(data);
    QString type, username;
    stream >> type >> username;

    QString ip = sender.toString();
    if (ip == "127.0.0.1" || username == myUsername)
        return;

    // Update last seen time
    lastSeen[ip] = QDateTime::currentDateTime();

    if (type == "HELLO" || type == "Hi") {
        // If user was previously offline, this will bring them back online
        addKnownUser(username, ip);
        connectToPeer(ip);
        emit userDiscovered(username, ip);  // Ensure UI updates to online
    } else if (type == "BYE") {
        // User explicitly leaving – keep in list but mark offline
        emit userRemoved(ip);
        lastSeen[ip] = QDateTime::fromSecsSinceEpoch(0);
    }
}

void NetworkManager::addKnownUser(const QString &username, const QString &ipAddress)
{
    if (!knownUsers.contains(ipAddress) || knownUsers[ipAddress] != username) {
        knownUsers[ipAddress] = username;
        emit userDiscovered(username, ipAddress);
    }
}

void NetworkManager::connectToPeer(const QString &ipAddress)
{
    if (tcpSockets.contains(ipAddress))
        return;

    if (!shouldConnectTo(ipAddress)) {
        qDebug() << "Waiting for peer to connect to us:" << ipAddress;
        return;
    }

    QTcpSocket *socket = new QTcpSocket(this);
    tcpSockets[ipAddress] = socket;

    connect(socket, &QTcpSocket::readyRead, this, &NetworkManager::onTcpReadyRead);
    connect(socket, &QTcpSocket::disconnected, this, &NetworkManager::onTcpDisconnected);
    connect(socket, &QTcpSocket::connected, this, [this, ipAddress]() {
        emit connectionStatusChanged(ipAddress, true);
    });

    socket->connectToHost(ipAddress, TCP_PORT);
}

void NetworkManager::onNewTcpConnection()
{
    while (tcpServer->hasPendingConnections()) {
        QTcpSocket *socket = tcpServer->nextPendingConnection();
        QString ip = socket->peerAddress().toString();

        if (tcpSockets.contains(ip)) {
            qDebug() << "Duplicate connection from" << ip << "- closing incoming.";
            socket->disconnectFromHost();
            socket->deleteLater();
            continue;
        }

        tcpSockets[ip] = socket;
        connect(socket, &QTcpSocket::readyRead, this, &NetworkManager::onTcpReadyRead);
        connect(socket, &QTcpSocket::disconnected, this, &NetworkManager::onTcpDisconnected);
        emit connectionStatusChanged(ip, true);
    }
}

void NetworkManager::onTcpReadyRead()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) return;
    processTcpData(socket);
}

void NetworkManager::processTcpData(QTcpSocket *socket)
{
    QDataStream in(socket);
    in.setVersion(QDataStream::Qt_5_12);

    while (socket->bytesAvailable() > 0) {
        QString type, sender, target, content;
        in >> type >> sender >> target >> content;

        if (type == "MSG" || type == "CODE") {
            emit messageReceived(sender, target, content, type);
        } else if (type == "FILE_HEADER") {
            QString fileName;
            qint64 fileSize;
            in >> fileName >> fileSize;
            emit fileTransferRequest(sender, fileName, fileSize);
        }
    }
}

void NetworkManager::onTcpDisconnected()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) return;
    QString ip = socket->peerAddress().toString();
    tcpSockets.remove(ip);
    emit connectionStatusChanged(ip, false);
    socket->deleteLater();
}

void NetworkManager::sendMessageToAll(const QString &message, const QString &type)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << type << myUsername << QString("TEAM") << message;
    for (QTcpSocket *s : tcpSockets.values()) {
        if (s->state() == QAbstractSocket::ConnectedState)
            s->write(data);
    }
}

void NetworkManager::sendPrivateMessage(const QString &ipAddress, const QString &message, const QString &type)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << type << myUsername << ipAddress << message;
    sendDataToUser(ipAddress, data);
}

void NetworkManager::sendDataToUser(const QString &ipAddress, const QByteArray &data)
{
    if (tcpSockets.contains(ipAddress)) {
        QTcpSocket *s = tcpSockets[ipAddress];
        if (s->state() == QAbstractSocket::ConnectedState)
            s->write(data);
    }
}
void NetworkManager::cleanupStaleUsers()
{
    QDateTime now = QDateTime::currentDateTime();
    for (auto it = lastSeen.begin(); it != lastSeen.end(); ++it) {
        if (it.value().secsTo(now) > USER_TIMEOUT_SECS) {
            QString ip = it.key();
            // Mark as offline by emitting userRemoved (UI will update indicator)
            emit userRemoved(ip);
            // Update lastSeen to a very old time so it stays stale
            lastSeen[ip] = QDateTime::fromSecsSinceEpoch(0);
            qDebug() << "User offline (timeout):" << ip;
        }
    }
}
QStringList NetworkManager::getOnlineUsers() const
{
    QStringList list;
    QDateTime now = QDateTime::currentDateTime();
    for (auto it = knownUsers.begin(); it != knownUsers.end(); ++it) {
        QString ip = it.key();
        if (lastSeen.contains(ip) && lastSeen[ip].secsTo(now) < USER_TIMEOUT_SECS) {
            list << QString("%1 (%2)").arg(it.value(), ip);
        }
    }
    return list;
}
