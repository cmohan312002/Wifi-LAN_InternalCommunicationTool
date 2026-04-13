#include "NetworkManager.h"
#include <QNetworkDatagram>
#include <QDataStream>
#include <QNetworkInterface>
#include <QDebug>
#include <QDateTime>

const QString NetworkManager::MULTICAST_GROUP = QStringLiteral("239.255.43.21");

NetworkManager::NetworkManager(QObject *parent)
    : QObject(parent)
    , udpSocket(new QUdpSocket(this))
    , tcpServer(new QTcpServer(this))
    , announceTimer(new QTimer(this))
{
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
        udpSocket->setMulticastInterface(activeInterface);
        if (!udpSocket->joinMulticastGroup(QHostAddress(MULTICAST_GROUP), activeInterface))
            qDebug() << "Failed to join multicast group:" << udpSocket->errorString();
    } else {
        udpSocket->joinMulticastGroup(QHostAddress(MULTICAST_GROUP));
    }

    connect(udpSocket, &QUdpSocket::readyRead, this, &NetworkManager::onUdpReadyRead);
    connect(tcpServer, &QTcpServer::newConnection, this, &NetworkManager::onNewTcpConnection);
    tcpServer->listen(QHostAddress::Any, TCP_PORT);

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
    QNetworkInterface bestEthernet, bestWifi, fallback;

    for (const QNetworkInterface &iface : interfaces) {
        if (!iface.flags().testFlag(QNetworkInterface::IsUp) ||
            !iface.flags().testFlag(QNetworkInterface::CanMulticast) ||
            iface.flags().testFlag(QNetworkInterface::IsLoopBack))
            continue;

        QString name = iface.name().toLower();
        QString hrName = iface.humanReadableName().toLower();

        if (name.contains("vmnet") || name.contains("vmware") ||
            name.contains("virtualbox") || name.contains("vbox") ||
            name.contains("hyper-v") || name.contains("vpn") ||
            name.contains("tunnel") || name.contains("ppp") ||
            hrName.contains("virtual") || hrName.contains("vmware") ||
            hrName.contains("virtualbox") || hrName.contains("hyper-v"))
            continue;

        if (name.startsWith("eth") || name.startsWith("en") ||
            hrName.contains("ethernet") || hrName.contains("realtek") ||
            hrName.contains("intel") || hrName.contains("broadcom")) {
            bestEthernet = iface;
            break;
        }

        if (name.startsWith("wlan") || name.startsWith("wl") ||
            hrName.contains("wi-fi") || hrName.contains("wireless") ||
            hrName.contains("802.11"))
            bestWifi = iface;

        if (!fallback.isValid())
            fallback = iface;
    }

    if (bestEthernet.isValid()) return bestEthernet;
    if (bestWifi.isValid())     return bestWifi;
    if (fallback.isValid())     return fallback;
    return QNetworkInterface();
}

bool NetworkManager::shouldConnectTo(const QString &ipAddress) const
{
    QNetworkInterface iface = getActiveMulticastInterface();
    if (!iface.isValid()) return true;

    for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
        if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol)
            return entry.ip().toString() < ipAddress;
    }
    return true;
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

void NetworkManager::onAnnounceTimer() { sendMulticast("HELLO"); }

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
    if (ip == "127.0.0.1" || username == myUsername) return;

    lastSeen[ip] = QDateTime::currentDateTime();

    if (type == "HELLO" || type == "Hi") {
        addKnownUser(username, ip);
        connectToPeer(ip);
        emit userDiscovered(username, ip);
    } else if (type == "BYE") {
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
    if (tcpSockets.contains(ipAddress)) return;
    if (!shouldConnectTo(ipAddress)) {
        qDebug() << "Waiting for peer to connect to us:" << ipAddress;
        return;
    }

    QTcpSocket *socket = new QTcpSocket(this);
    tcpSockets[ipAddress] = socket;
    // Each socket gets its own read buffer
    readBuffers[socket] = QByteArray();

    connect(socket, &QTcpSocket::readyRead,    this, &NetworkManager::onTcpReadyRead);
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
        readBuffers[socket] = QByteArray();
        connect(socket, &QTcpSocket::readyRead,    this, &NetworkManager::onTcpReadyRead);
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

// ---------------------------------------------------------------
//  FIXED: length-prefixed framing so partial TCP packets never
//  cause a corrupt read. Each message is written as:
//      [quint32 totalLength][payload bytes]
//  The payload itself is a QDataStream-serialised QByteArray.
// ---------------------------------------------------------------
void NetworkManager::processTcpData(QTcpSocket *socket)
{
    readBuffers[socket] += socket->readAll();
    QByteArray &buf = readBuffers[socket];

    // The sender's IP — needed for routing private messages
    QString senderIp = socket->peerAddress().toString();

    while (true) {
        // Need at least 4 bytes to read the frame length
        if (buf.size() < static_cast<int>(sizeof(quint32))) break;

        QDataStream lenStream(buf);
        lenStream.setVersion(QDataStream::Qt_5_12);
        quint32 frameLen = 0;
        lenStream >> frameLen;

        // Wait until the full frame has arrived
        if (buf.size() < static_cast<int>(sizeof(quint32) + frameLen)) break;

        // Extract the frame payload
        QByteArray frameData = buf.mid(sizeof(quint32), frameLen);
        buf.remove(0, sizeof(quint32) + frameLen);

        QDataStream in(frameData);
        in.setVersion(QDataStream::Qt_5_12);

        QString type, senderName, target, content;
        in >> type >> senderName >> target >> content;

        if (type == "MSG" || type == "CODE") {
            // FIX: for private messages the meaningful identifier is the
            // sender's IP (the socket we received it on), not `target`.
            // We pass senderIp so MainWindow can look it up in conversations.
            QString routingId = (target == "TEAM") ? "TEAM" : senderIp;
            emit messageReceived(senderName, routingId, content, type);

        } else if (type == "FILE_HEADER") {
            QString fileName;
            qint64 fileSize;
            in >> fileName >> fileSize;
            emit fileTransferRequest(senderName, fileName, fileSize);
        }
    }
}

void NetworkManager::onTcpDisconnected()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) return;

    QString ip = socket->peerAddress().toString();
    tcpSockets.remove(ip);
    readBuffers.remove(socket);
    emit connectionStatusChanged(ip, false);
    socket->deleteLater();
}

// ---------------------------------------------------------------
//  Helper: write a length-prefixed frame so the receiver's
//  processTcpData can re-assemble packets correctly.
// ---------------------------------------------------------------
static void writeFrame(QTcpSocket *socket, const QByteArray &payload)
{
    QByteArray frame;
    QDataStream out(&frame, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_12);
    out << static_cast<quint32>(payload.size());
    frame += payload;
    socket->write(frame);
}

void NetworkManager::sendMessageToAll(const QString &message, const QString &type)
{
    QByteArray payload;
    QDataStream stream(&payload, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_5_12);
    stream << type << myUsername << QString("TEAM") << message;

    for (QTcpSocket *s : tcpSockets.values()) {
        if (s->state() == QAbstractSocket::ConnectedState)
            writeFrame(s, payload);
    }
}

void NetworkManager::sendPrivateMessage(const QString &ipAddress,
                                        const QString &message,
                                        const QString &type)
{
    QByteArray payload;
    QDataStream stream(&payload, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_5_12);
    // target = "PRIVATE" so receiver knows it's not a team message;
    // routing is done by the TCP socket (sender IP), not this field.
    stream << type << myUsername << QString("PRIVATE") << message;
    sendRawToUser(ipAddress, payload);
}

void NetworkManager::sendDataToUser(const QString &ipAddress, const QByteArray &data)
{
    // Legacy path — wrap in a frame so framing is consistent
    sendRawToUser(ipAddress, data);
}

void NetworkManager::sendRawToUser(const QString &ipAddress, const QByteArray &payload)
{
    if (!tcpSockets.contains(ipAddress)) {
        qDebug() << "No TCP socket for" << ipAddress;
        return;
    }
    QTcpSocket *s = tcpSockets[ipAddress];
    if (s->state() == QAbstractSocket::ConnectedState)
        writeFrame(s, payload);
}

void NetworkManager::cleanupStaleUsers()
{
    QDateTime now = QDateTime::currentDateTime();
    for (auto it = lastSeen.begin(); it != lastSeen.end(); ++it) {
        if (it.value().secsTo(now) > USER_TIMEOUT_SECS) {
            QString ip = it.key();
            emit userRemoved(ip);
            lastSeen[ip] = QDateTime::fromSecsSinceEpoch(0);
        }
    }
}

QStringList NetworkManager::getOnlineUsers() const
{
    QStringList list;
    QDateTime now = QDateTime::currentDateTime();
    for (auto it = knownUsers.begin(); it != knownUsers.end(); ++it) {
        QString ip = it.key();
        if (lastSeen.contains(ip) && lastSeen[ip].secsTo(now) < USER_TIMEOUT_SECS)
            list << QString("%1 (%2)").arg(it.value(), ip);
    }
    return list;
}
