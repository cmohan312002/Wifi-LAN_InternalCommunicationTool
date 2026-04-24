#include "NetworkManager.h"
#include <QNetworkDatagram>
#include <QDataStream>
#include <QNetworkInterface>
#include <QNetworkAddressEntry>
#include <QDebug>
#include <QDateTime>

const QString NetworkManager::MULTICAST_GROUP = QStringLiteral("239.255.43.21");

// ---------------------------------------------------------------------------
//  Normalize "::ffff:192.168.1.5" -> "192.168.1.5"
// ---------------------------------------------------------------------------
static QString norm(const QString &ip)
{
    if (ip.startsWith("::ffff:", Qt::CaseInsensitive)) return ip.mid(7);
    return ip;
}

// ---------------------------------------------------------------------------
//  Write length-prefixed frame: [quint32 payloadLen][payload bytes]
// ---------------------------------------------------------------------------
static void writeFrame(QTcpSocket *s, const QByteArray &payload)
{
    QByteArray frame;
    QDataStream out(&frame, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_12);
    out << static_cast<quint32>(payload.size());
    frame += payload;
    s->write(frame);
}

// ===========================================================================
NetworkManager::NetworkManager(QObject *parent)
    : QObject(parent)
    , udpSocket(new QUdpSocket(this))
    , tcpServer(new QTcpServer(this))
    , announceTimer(new QTimer(this))
    , cleanupTimer(new QTimer(this))
{
    // ---- UDP multicast ----
    if (!udpSocket->bind(QHostAddress::AnyIPv4, UDP_PORT,
                         QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint))
        qWarning() << "UDP bind failed:" << udpSocket->errorString();

    QNetworkInterface iface = bestInterface();
    if (iface.isValid()) {
        udpSocket->setMulticastInterface(iface);
        udpSocket->setSocketOption(QAbstractSocket::MulticastTtlOption, 4);
        if (!udpSocket->joinMulticastGroup(QHostAddress(MULTICAST_GROUP), iface))
            qWarning() << "Multicast join failed:" << udpSocket->errorString();
    } else {
        udpSocket->joinMulticastGroup(QHostAddress(MULTICAST_GROUP));
    }
    connect(udpSocket, &QUdpSocket::readyRead, this, &NetworkManager::onUdpReadyRead);

    // ---- TCP server ----
    if (!tcpServer->listen(QHostAddress::Any, TCP_PORT))
        qWarning() << "TCP listen failed:" << tcpServer->errorString();
    connect(tcpServer, &QTcpServer::newConnection,
            this, &NetworkManager::onNewTcpConnection);

    announceTimer->setInterval(5000);
    connect(announceTimer, &QTimer::timeout, this, &NetworkManager::onAnnounceTimer);

    cleanupTimer->setInterval(5000);
    connect(cleanupTimer, &QTimer::timeout, this, &NetworkManager::cleanupStaleUsers);
    cleanupTimer->start();
}

NetworkManager::~NetworkManager()
{
    announceTimer->stop();
    cleanupTimer->stop();
    sendMulticast("BYE");
    udpSocket->leaveMulticastGroup(QHostAddress(MULTICAST_GROUP));
    for (QTcpSocket *s : peers.values()) {
        s->disconnect();
        s->disconnectFromHost();
    }
}

// ---------------------------------------------------------------------------
//  Pick the best real physical interface (skip loopback/virtual/VPN)
// ---------------------------------------------------------------------------
QNetworkInterface NetworkManager::bestInterface() const
{
    QNetworkInterface bestEth, bestWifi, fallback;
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        auto flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp)         ||
            !flags.testFlag(QNetworkInterface::CanMulticast)  ||
            flags.testFlag(QNetworkInterface::IsLoopBack))
            continue;

        QString n = iface.name().toLower();
        QString h = iface.humanReadableName().toLower();
        if (n.contains("vmnet") || n.contains("vbox")    || n.contains("vmware") ||
            n.contains("hyper") || n.contains("vpn")     || n.contains("tunnel") ||
            h.contains("virtual") || h.contains("vmware") || h.contains("hyper"))
            continue;

        bool hasV4 = false;
        for (const auto &e : iface.addressEntries())
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol)
                { hasV4 = true; break; }
        if (!hasV4) continue;

        if ((n.startsWith("eth") || n.startsWith("en") ||
             h.contains("ethernet") || h.contains("realtek") ||
             h.contains("intel")    || h.contains("broadcom")) && !bestEth.isValid())
            bestEth = iface;
        else if ((n.startsWith("wlan") || n.startsWith("wl") ||
                  h.contains("wi-fi") || h.contains("wireless")) && !bestWifi.isValid())
            bestWifi = iface;
        else if (!fallback.isValid())
            fallback = iface;
    }
    if (bestEth.isValid())  return bestEth;
    if (bestWifi.isValid()) return bestWifi;
    return fallback;
}

QString NetworkManager::myIp() const
{
    for (const auto &e : bestInterface().addressEntries())
        if (e.ip().protocol() == QAbstractSocket::IPv4Protocol)
            return e.ip().toString();
    return QString();
}

// ===========================================================================
//  Public API
// ===========================================================================
void NetworkManager::setUsername(const QString &username)
{
    myUsername = username;
    if (!myUsername.isEmpty()) startDiscovery();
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

void NetworkManager::sendToAll(const QString &message, const QString &type)
{
    if (peers.isEmpty()) {
        qDebug() << "sendToAll: no peers in map";
        return;
    }
    QByteArray payload;
    QDataStream out(&payload, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_12);
    out << type << myUsername << message;

    for (auto it = peers.begin(); it != peers.end(); ++it) {
        QTcpSocket *s = it.value();
        qDebug() << "sendToAll ->" << it.key() << "state:" << s->state();
        if (s->state() == QAbstractSocket::ConnectedState)
            writeFrame(s, payload);
        else
            qDebug() << "  peer not connected yet, state=" << s->state();
    }
}

void NetworkManager::sendRawToPeer(const QString &ip, const QByteArray &data)
{
    if (!peers.contains(ip)) {
        qWarning() << "sendRawToPeer: no socket for" << ip;
        return;
    }
    QTcpSocket *s = peers[ip];
    if (s->state() == QAbstractSocket::ConnectedState)
        writeFrame(s, data);
    else
        qWarning() << "sendRawToPeer: socket not connected, state=" << s->state();
}

QStringList NetworkManager::connectedPeerIps() const
{
    QStringList list;
    for (auto it = peers.begin(); it != peers.end(); ++it)
        if (it.value()->state() == QAbstractSocket::ConnectedState)
            list << it.key();
    return list;
}

// ===========================================================================
//  UDP
// ===========================================================================
void NetworkManager::sendMulticast(const QString &type)
{
    QByteArray data;
    QDataStream out(&data, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_12);
    out << type << myUsername;
    udpSocket->writeDatagram(data, QHostAddress(MULTICAST_GROUP), UDP_PORT);
}

void NetworkManager::onAnnounceTimer() { sendMulticast("HELLO"); }

void NetworkManager::onUdpReadyRead()
{
    const QString self = myIp();

    while (udpSocket->hasPendingDatagrams()) {
        QNetworkDatagram dg = udpSocket->receiveDatagram();
        QString senderIp = norm(dg.senderAddress().toString());

        if (senderIp == self || senderIp == "127.0.0.1") continue;

        QDataStream in(dg.data());
        in.setVersion(QDataStream::Qt_5_12);
        QString type, username;
        in >> type >> username;

        if (username.isEmpty() || username == myUsername) continue;

        lastSeen[senderIp] = QDateTime::currentDateTime();

        if (type == "HELLO") {
            bool isNew = !knownUsers.contains(senderIp);
            knownUsers[senderIp] = username;

            if (isNew) {
                qDebug() << "New peer discovered:" << username << "@" << senderIp;
                emit userJoined(username, senderIp);

                // ---------------------------------------------------------------------------
                //  TCP initiation rule:
                //    The peer with the LOWER IP address string always initiates the TCP
                //    connection.  The other peer only accepts via onNewTcpConnection.
                //
                //  Why this works:
                //    Both peers discover each other via UDP at roughly the same time.
                //    Without this rule, both call connectToPeer() simultaneously, creating
                //    two outgoing sockets.  When each incoming connection arrives, the peers
                //    map already has an entry for that IP, so both incoming connections get
                //    discarded — leaving two half-open outgoing sockets and no real channel.
                //
                //    With the rule, exactly one side calls connectToPeer() and the other
                //    only ever accepts.  One socket, fully connected, data flows.
                // ---------------------------------------------------------------------------
                if (self < senderIp) {
                    qDebug() << "We are lower IP - initiating TCP to" << senderIp;
                    connectToPeer(senderIp);
                } else {
                    qDebug() << "Peer is lower IP - sending HELLO so they connect to us";
                    // Make sure they know about us so they call connectToPeer(our IP)
                    sendMulticast("HELLO");
                }
            } else {
                // Known peer - check if TCP socket got lost and reconnect if we're lower
                if (!peers.contains(senderIp) && self < senderIp)
                    connectToPeer(senderIp);
            }

        } else if (type == "BYE") {
            if (knownUsers.contains(senderIp)) {
                knownUsers.remove(senderIp);
                lastSeen.remove(senderIp);
                if (peers.contains(senderIp))
                    peers[senderIp]->disconnectFromHost();
                emit userLeft(senderIp);
            }
        }
    }
}

// ---------------------------------------------------------------------------
//  Outgoing TCP — called only by the lower-IP peer
// ---------------------------------------------------------------------------
void NetworkManager::connectToPeer(const QString &ip)
{
    if (peers.contains(ip)) {
        qDebug() << "connectToPeer: already have socket for" << ip;
        return;
    }

    qDebug() << "Creating outgoing TCP socket to" << ip;
    QTcpSocket *s = new QTcpSocket(this);
    peers[ip]   = s;
    readBufs[s] = QByteArray();

    connect(s, &QTcpSocket::connected, this, [this, ip]() {
        qDebug() << "TCP connected (outgoing) to" << ip;
        emit peerConnected(ip);
    });
    connect(s, &QTcpSocket::readyRead,    this, &NetworkManager::onTcpReadyRead);
    connect(s, &QTcpSocket::disconnected, this, &NetworkManager::onTcpDisconnected);
    connect(s, qOverload<QAbstractSocket::SocketError>(&QAbstractSocket::error), this,
            [ip](QAbstractSocket::SocketError err) {
        qWarning() << "TCP socket error to" << ip << ":" << err;
    });

    s->connectToHost(ip, TCP_PORT);
}

// ---------------------------------------------------------------------------
//  Incoming TCP — accepted by the higher-IP peer
// ---------------------------------------------------------------------------
void NetworkManager::onNewTcpConnection()
{
    while (tcpServer->hasPendingConnections()) {
        QTcpSocket *incoming = tcpServer->nextPendingConnection();
        QString ip = norm(incoming->peerAddress().toString());
        qDebug() << "Incoming TCP from" << ip;

        if (peers.contains(ip)) {
            QTcpSocket *existing = peers[ip];
            if (existing->state() == QAbstractSocket::ConnectedState) {
                qDebug() << "Already connected to" << ip << "- closing duplicate incoming";
                incoming->disconnectFromHost();
                incoming->deleteLater();
                continue;
            }
            // Existing outgoing socket failed to connect - replace with accepted one
            qDebug() << "Replacing failed outgoing socket with accepted socket for" << ip;
            existing->disconnect();
            existing->deleteLater();
            readBufs.remove(existing);
            peers.remove(ip);
        }

        peers[ip]          = incoming;
        readBufs[incoming] = QByteArray();

        connect(incoming, &QTcpSocket::readyRead,    this, &NetworkManager::onTcpReadyRead);
        connect(incoming, &QTcpSocket::disconnected, this, &NetworkManager::onTcpDisconnected);
        connect(incoming,qOverload<QAbstractSocket::SocketError>(&QAbstractSocket::error), this,
                [ip](QAbstractSocket::SocketError err) {
            qWarning() << "TCP error on accepted socket from" << ip << ":" << err;
        });

        emit peerConnected(ip);
        qDebug() << "TCP peer accepted:" << ip << "| total peers:" << peers.size();
    }
}

// ===========================================================================
//  TCP receive
// ===========================================================================
void NetworkManager::onTcpReadyRead()
{
    QTcpSocket *s = qobject_cast<QTcpSocket*>(sender());
    if (s) processTcpData(s);
}

void NetworkManager::processTcpData(QTcpSocket *socket)
{
    if (!readBufs.contains(socket)) readBufs[socket] = QByteArray();
    readBufs[socket] += socket->readAll();
    QByteArray &buf = readBufs[socket];

    while (true) {
        if (buf.size() < static_cast<int>(sizeof(quint32))) break;

        quint32 frameLen = 0;
        {
            QDataStream ls(buf);
            ls.setVersion(QDataStream::Qt_5_12);
            ls >> frameLen;
        }
        if (frameLen > 512u * 1024u * 1024u) {
            qWarning() << "processTcpData: bogus frame length" << frameLen << "- clearing buffer";
            buf.clear();
            break;
        }
        if (buf.size() < static_cast<int>(sizeof(quint32) + frameLen)) break;

        QByteArray frame = buf.mid(sizeof(quint32), static_cast<int>(frameLen));
        buf.remove(0, static_cast<int>(sizeof(quint32) + frameLen));

        QDataStream in(frame);
        in.setVersion(QDataStream::Qt_5_12);
        QString type, senderName;
        in >> type >> senderName;

        qDebug() << "TCP frame: type=" << type << "from=" << senderName;

        if (type == "MSG" || type == "CODE") {
            QString content;
            in >> content;
            emit messageReceived(senderName, content, type);
        } else if (type == "FILE_HEADER") {
            QString senderIp = norm(socket->peerAddress().toString());
            emit fileDataReceived(senderName, senderIp, frame);
        }
    }
}

// ===========================================================================
//  TCP disconnect
// ===========================================================================
void NetworkManager::onTcpDisconnected()
{
    QTcpSocket *s = qobject_cast<QTcpSocket*>(sender());
    if (!s) return;

    QString ip;
    for (auto it = peers.begin(); it != peers.end(); ++it) {
        if (it.value() == s) {
            ip = it.key();
            peers.erase(it);
            break;
        }
    }
    readBufs.remove(s);
    s->deleteLater();

    if (!ip.isEmpty()) {
        qDebug() << "TCP disconnected:" << ip;
        emit peerDisconnected(ip);
    }
}

// ===========================================================================
//  Stale-user cleanup
// ===========================================================================
void NetworkManager::cleanupStaleUsers()
{
    QDateTime now = QDateTime::currentDateTime();
    QStringList toRemove;
    for (auto it = lastSeen.begin(); it != lastSeen.end(); ++it)
        if (it.value().secsTo(now) > STALE_SECS)
            toRemove << it.key();

    for (const QString &ip : toRemove) {
        qDebug() << "Stale timeout:" << knownUsers.value(ip) << "@" << ip;
        knownUsers.remove(ip);
        lastSeen.remove(ip);
        if (peers.contains(ip))
            peers[ip]->disconnectFromHost(); // triggers onTcpDisconnected
        emit userLeft(ip);
    }
}
