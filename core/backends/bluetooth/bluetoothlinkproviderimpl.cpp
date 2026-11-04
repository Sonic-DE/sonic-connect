/**
 * SPDX-FileCopyrightText: 2016 Saikrishna Arcot <saiarcot895@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "bluetoothlinkproviderimpl.h"

#include <QBluetoothServiceInfo>

#include "bluetoothdevicelink.h"
#include "bluetoothlinkprovider.h"
#include "connectionmultiplexer.h"
#include "dbushelper.h"
#include "kdeconnectconfig.h"
#include "multiplexchannel.h"
#include <Sonic/Logging/Log>

BluetoothLinkProviderImpl::BluetoothLinkProviderImpl(bool isDisabled, BluetoothLinkProvider *parent)
    : QObject(parent)
    , mServiceUuid(QBluetoothUuid(QStringLiteral("185f3df4-3268-4e3f-9fca-d4d5059915bd")))
    , mServiceDiscoveryAgent(new QBluetoothServiceDiscoveryAgent(this))
    , mDisabled(isDisabled)
    , mParent(parent)
{
    sonicDebug() << "BluetoothLinkProviderImpl::ctor executed";

    mServiceDiscoveryAgent->setUuidFilter(mServiceUuid);
    connect(mServiceDiscoveryAgent, &QBluetoothServiceDiscoveryAgent::serviceDiscovered, this, &BluetoothLinkProviderImpl::serviceDiscovered);

    sonicDebug() << "BluetoothLinkProviderImpl::ctor finished";
}

void BluetoothLinkProviderImpl::onStart()
{
    if (!mDisabled) {
        sonicDebug() << "BluetoothLinkProviderImpl::onStart executed";
        tryToInitialise();
    }
}

void BluetoothLinkProviderImpl::onStartDiscovery()
{
    if (!mDisabled && mServiceDiscoveryAgent != nullptr) {
        sonicDebug() << "BluetoothLinkProviderImpl::onStartDiscovery executed";
        mServiceDiscoveryAgent->start();
    }
}

void BluetoothLinkProviderImpl::tryToInitialise()
{
    QBluetoothLocalDevice localDevice;
    if (!localDevice.isValid()) {
        sonicWarning() << "No local bluetooth adapter found";
        return;
    }
    if (!mBluetoothServer) {
        sonicDebug() << "BluetoothLinkProviderImpl::tryToInitialise re-setting up mBluetoothServer";

        mBluetoothServer = new QBluetoothServer(QBluetoothServiceInfo::RfcommProtocol, this);
        sonicDebug() << "BluetoothLinkProviderImpl::tryToInitialise new mBluetoothServer completed";

        mBluetoothServer->setSecurityFlags(QBluetooth::Security::Encryption | QBluetooth::Security::Secure);
        connect(mBluetoothServer, &QBluetoothServer::newConnection, this, &BluetoothLinkProviderImpl::serverNewConnection);

        sonicDebug() << "BluetoothLinkProviderImpl::tryToInitialise About to start server listen";
        mKdeconnectService = mBluetoothServer->listen(mServiceUuid, QStringLiteral("KDE Connect"));
    }
}

void BluetoothLinkProviderImpl::onStop()
{
    if (!mDisabled) {
        sonicDebug() << "BluetoothLinkProviderImpl::onStop executed";
        if (!mBluetoothServer) {
            return;
        }

        mKdeconnectService.unregisterService();
        mBluetoothServer->close();
        mBluetoothServer->deleteLater();
    }
}

void BluetoothLinkProviderImpl::enable()
{
    if (mDisabled) {
        mDisabled = false;
        tryToInitialise();
    }
}

void BluetoothLinkProviderImpl::disable()
{
    if (!mDisabled) {
        onStop();
        mDisabled = true;
        mBluetoothServer = nullptr;

        mServiceDiscoveryAgent->stop();
    }
}

void BluetoothLinkProviderImpl::onNetworkChange()
{
    if (!mDisabled) {
        sonicDebug() << "BluetoothLinkProviderImpl::onNetworkChange executed";
        tryToInitialise();
    }
}

void BluetoothLinkProviderImpl::connectError()
{
    sonicDebug() << "BluetoothLinkProviderImpl::connectError executed";
    QBluetoothSocket *socket = qobject_cast<QBluetoothSocket *>(sender());
    if (!socket)
        return;

    sonicWarning() << "Couldn't connect to bluetooth socket:" << socket->errorString();

    disconnect(socket, &QBluetoothSocket::connected, this, nullptr);
    disconnect(socket, &QBluetoothSocket::readyRead, this, nullptr);
    disconnect(socket, QOverload<QBluetoothSocket::SocketError>::of(&QBluetoothSocket::errorOccurred), this, nullptr);

    // Not in mSockets yet: an entry for this peer belongs to a connection it made to us
    socket->deleteLater();
}

void BluetoothLinkProviderImpl::addLink(BluetoothDeviceLink *deviceLink, const QString &deviceId)
{
    sonicDebug() << "BluetoothLinkProviderImpl::addLink executed";
    // Delete the old link first, so Device never holds both
    delete mLinks.value(deviceId);
    mLinks[deviceId] = deviceLink;

    Q_EMIT connectionReceived(deviceLink);
}

void BluetoothLinkProviderImpl::serviceDiscovered(const QBluetoothServiceInfo &old_info)
{
    sonicDebug() << "BluetoothLinkProviderImpl::serviceDiscovered executed ";

    sonicDebug() << "BluetoothLinkProviderImpl::serviceDiscovered info: " << old_info.device().address() << old_info.serviceName()
                 << old_info.serviceDescription() << old_info.socketProtocol() << old_info.isValid() << old_info.isComplete() << old_info.isRegistered()
                 << old_info.serviceClassUuids();

    QBluetoothServiceInfo info(old_info);
    info.setServiceUuid(mServiceUuid);
    if (mSockets.contains(info.device().address())) {
        sonicDebug() << "BluetoothLinkProviderImpl::serviceDiscovered sockets contains address, returning";
        return;
    }

    sonicDebug() << "BluetoothLinkProviderImpl::serviceDiscovered before creating socket";
    QBluetoothSocket *socket = new QBluetoothSocket(QBluetoothServiceInfo::RfcommProtocol);
    socket->setPreferredSecurityFlags(QBluetooth::Security::Encryption | QBluetooth::Security::Secure);

    // Delay before sending data
    QPointer<QBluetoothSocket> deleteableSocket = socket;
    connect(socket, &QBluetoothSocket::connected, this, [this, deleteableSocket]() {
        QTimer::singleShot(500, this, [this, deleteableSocket]() {
            sonicDebug() << "BluetoothLinkProviderImpl::serviceDiscovered after delay, executing clientConnected";
            clientConnected(deleteableSocket);
        });
    });

    sonicDebug() << "BluetoothLinkProviderImpl::serviceDiscovered about to call connect";
    connect(socket, QOverload<QBluetoothSocket::SocketError>::of(&QBluetoothSocket::errorOccurred), this, &BluetoothLinkProviderImpl::connectError);

    sonicDebug() << "BluetoothLinkProviderImpl::serviceDiscovered about to call connectToService";

    socket->connectToService(info);

    sonicDebug() << "BluetoothLinkProviderImpl Connecting to" << info.device().address();

    if (socket->error() != QBluetoothSocket::SocketError::NoSocketError) {
        sonicWarning() << "BluetoothLinkProviderImpl Socket connection error:" << socket->errorString();
    }
}

// I'm the new device and I'm connected to the existing device. Time to get data.
void BluetoothLinkProviderImpl::clientConnected(QPointer<QBluetoothSocket> socket)
{
    sonicDebug() << "BluetoothLinkProviderImpl::clientConnected executed";
    if (!socket)
        return;

    auto peer = socket->peerAddress();

    sonicDebug() << "Connected to" << peer;

    if (mSockets.contains(socket->peerAddress())) {
        sonicWarning() << "Duplicate connection to" << peer;
        socket->close();
        socket->deleteLater();
        return;
    }

    ConnectionMultiplexer *multiplexer = new ConnectionMultiplexer(socket, this);
    socket->setParent(multiplexer);

    mSockets.insert(peer, multiplexer);
    disconnect(socket, nullptr, this, nullptr);

    auto channel = QSharedPointer<MultiplexChannel>{multiplexer->getDefaultChannel().release()};
    connect(channel.data(), &MultiplexChannel::readyRead, this, [this, peer, channel]() {
        clientIdentityReceived(peer, channel);
    });
    connect(channel.data(), &MultiplexChannel::aboutToClose, this, [this, peer, channel]() {
        socketDisconnected(peer, channel.data());
    });

    if (channel->bytesAvailable())
        clientIdentityReceived(peer, channel);
    if (!channel->isOpen())
        socketDisconnected(peer, channel.data());
}

// I'm the new device and the existing device sent me data.
void BluetoothLinkProviderImpl::clientIdentityReceived(const QBluetoothAddress &peer, QSharedPointer<MultiplexChannel> socket)
{
    sonicDebug() << "BluetoothLinkProviderImpl::clientIdentityReceived executed";
    socket->startTransaction();

    QByteArray identityArray = socket->readLine();
    if (identityArray.isEmpty()) {
        socket->rollbackTransaction();
        return;
    }
    socket->commitTransaction();

    disconnect(socket.data(), &MultiplexChannel::readyRead, this, nullptr);

    NetworkPacket receivedPacket;
    bool success = NetworkPacket::unserialize(identityArray, &receivedPacket);

    if (!success || !DeviceInfo::isValidIdentityPacket(&receivedPacket)) {
        sonicWarning() << "BluetoothLinkProviderImpl: Invalid identity packet received";
        // Already gone if the peer disconnected while we were reading its identity
        if (ConnectionMultiplexer *multiplexer = mSockets.take(peer)) {
            multiplexer->deleteLater();
        }
        socket->close();
        return;
    }

    sonicDebug() << "BluetoothLinkProviderImpl Received identity packet from" << peer;

    QString certificateBody = receivedPacket.get<QString>(QStringLiteral("certificate"));
    if (certificateBody.startsWith(QStringLiteral("-----BEGIN CERTIFICATE-----")) == false) {
        sonicDebug() << "BluetoothLinkProviderImpl clientIdentityReceived Fixing PEM encoding";
        certificateBody = certificateBody.prepend(QStringLiteral("-----BEGIN CERTIFICATE-----\n")).append(QStringLiteral("\n-----END CERTIFICATE-----\n"));
    }
    QSslCertificate receivedCertificate(certificateBody.toLatin1());
    DeviceInfo deviceInfo = DeviceInfo::FromIdentityPacketAndCert(receivedPacket, receivedCertificate);
    if (!isCertificateValid(deviceInfo)) {
        // Already gone if the peer disconnected while we were reading its identity
        if (ConnectionMultiplexer *multiplexer = mSockets.take(peer)) {
            multiplexer->deleteLater();
        }
        socket->close();
        return;
    }
    ConnectionMultiplexer *multiplexer = mSockets.value(peer);
    if (!multiplexer) {
        sonicDebug() << "BluetoothLinkProviderImpl:" << peer << "disconnected while we were reading its identity";
        socket->close();
        return;
    }
    BluetoothDeviceLink *deviceLink = new BluetoothDeviceLink(deviceInfo, mParent, multiplexer, socket);

    DeviceInfo myDeviceInfo = KdeConnectConfig::instance().deviceInfo();
    NetworkPacket myIdentity = myDeviceInfo.toIdentityPacket();
    myIdentity.set(QStringLiteral("certificate"), QString::fromLatin1(myDeviceInfo.certificate.toPem()));
    success = deviceLink->sendPacket(myIdentity);

    if (success) {
        sonicDebug() << "BluetoothLinkProviderImpl Handshaking done (I'm the new device)";

        // We kill any possible link from this same device
        addLink(deviceLink, deviceInfo.id);

    } else {
        // Connection might be lost. Delete it, but not while its own signals are still being handled.
        deviceLink->deleteLater();
    }

    // We don't delete the socket because now it's owned by the BluetoothDeviceLink
}

// I'm the existing device, a new device is kindly introducing itself.
void BluetoothLinkProviderImpl::serverNewConnection()
{
    sonicDebug() << "BluetoothLinkProviderImpl::serverNewConnection executed";
    auto *server = qobject_cast<QBluetoothServer *>(sender());
    if (!server || server != mBluetoothServer) {
        sonicDebug() << "Ignoring connection from a stale server";
        return;
    }

    while (server->hasPendingConnections()) {
        QBluetoothSocket *socket = server->nextPendingConnection();
        handleIncomingSocket(socket);
    }
}

void BluetoothLinkProviderImpl::handleIncomingSocket(QBluetoothSocket *socket)
{
    sonicDebug() << socket->peerAddress() << "Received connection";

    QBluetoothAddress peer = socket->peerAddress();

    if (mSockets.contains(peer)) {
        sonicDebug() << "Duplicate connection from" << peer;
        socket->close();
        socket->deleteLater();
        return;
    }

    ConnectionMultiplexer *multiplexer = new ConnectionMultiplexer(socket, this);
    socket->setParent(multiplexer);

    sonicDebug() << socket->peerAddress() << "Multiplexer Instantiated";

    mSockets.insert(peer, multiplexer);
    disconnect(socket, nullptr, this, nullptr);

    auto channel = QSharedPointer<MultiplexChannel>{multiplexer->getDefaultChannel().release()};
    connect(channel.data(), &MultiplexChannel::readyRead, this, [this, peer, channel]() {
        serverDataReceived(peer, channel);
    });
    connect(channel.data(), &MultiplexChannel::aboutToClose, this, [this, peer, channel]() {
        socketDisconnected(peer, channel.data());
    });

    if (!channel->isOpen()) {
        socketDisconnected(peer, channel.data());
        return;
    }

    sonicDebug() << socket->peerAddress() << "Building and sending identity Packet ";

    DeviceInfo myDeviceInfo = KdeConnectConfig::instance().deviceInfo();
    NetworkPacket myIdentity = myDeviceInfo.toIdentityPacket();
    myIdentity.set(QStringLiteral("certificate"), QString::fromLatin1(myDeviceInfo.certificate.toPem()));
    auto identityPacket = myIdentity.serialize();

    channel->write(identityPacket);

    sonicDebug() << "Sent identity packet on default channel to" << socket->peerAddress();
}

// I'm the existing device and this is the answer to my identity packet (data received)
void BluetoothLinkProviderImpl::serverDataReceived(const QBluetoothAddress &peer, QSharedPointer<MultiplexChannel> socket)
{
    sonicDebug() << "BluetoothLinkProviderImpl::serverDataReceived executed";
    QByteArray identityArray;
    if (!socket) {
        sonicDebug() << "BluetoothLinkProviderImpl::serverDataReceived but socket no longer exists";
        return;
    }

    socket->startTransaction();
    if (socket->isReadable() == false || socket->canReadLine() == false) {
        sonicWarning() << "BluetoothLinkProviderImpl::serverDataReceived socket is not readable, bailing out";
        socket->rollbackTransaction();
        return;
    }
    identityArray = socket->readLine();

    if (identityArray.isEmpty()) {
        sonicWarning() << "BluetoothLinkProviderImpl::serverDataReceived identity array is empty, bailing out";
        socket->rollbackTransaction();
        return;
    }
    socket->commitTransaction();

    disconnect(socket.data(), &MultiplexChannel::readyRead, this, nullptr);

    NetworkPacket receivedPacket;
    bool success = NetworkPacket::unserialize(identityArray, &receivedPacket);

    if (!success || !DeviceInfo::isValidIdentityPacket(&receivedPacket)) {
        sonicWarning() << "BluetoothLinkProviderImpl: Invalid identity packet received";
        // Already gone if the peer disconnected while we were reading its identity
        if (ConnectionMultiplexer *multiplexer = mSockets.take(peer)) {
            multiplexer->deleteLater();
        }
        socket->close();
        return;
    }

    sonicDebug() << "Received identity packet from" << peer;

    QString certificateBody = receivedPacket.get<QString>(QStringLiteral("certificate"));
    if (certificateBody.startsWith(QStringLiteral("-----BEGIN CERTIFICATE-----")) == false) {
        sonicDebug() << "BluetoothLinkProviderImpl serverDataReceived remoteDeviceInfo fixing PEM encoding";
        certificateBody = certificateBody.prepend(QStringLiteral("-----BEGIN CERTIFICATE-----\n")).append(QStringLiteral("\n-----END CERTIFICATE-----\n"));
    }
    QSslCertificate receivedCertificate(certificateBody.toLatin1());
    DeviceInfo deviceInfo = DeviceInfo::FromIdentityPacketAndCert(receivedPacket, receivedCertificate);
    if (!isCertificateValid(deviceInfo)) {
        // Already gone if the peer disconnected while we were reading its identity
        if (ConnectionMultiplexer *multiplexer = mSockets.take(peer)) {
            multiplexer->deleteLater();
        }
        socket->close();
        return;
    }
    ConnectionMultiplexer *multiplexer = mSockets.value(peer);
    if (!multiplexer) {
        sonicDebug() << "BluetoothLinkProviderImpl:" << peer << "disconnected while we were reading its identity";
        socket->close();
        return;
    }
    BluetoothDeviceLink *deviceLink = new BluetoothDeviceLink(deviceInfo, mParent, multiplexer, socket);

    addLink(deviceLink, deviceInfo.id);
}

bool BluetoothLinkProviderImpl::isCertificateValid(const DeviceInfo &deviceInfo)
{
    QString certDeviceId = deviceInfo.certificate.subjectDisplayName();
    DBusHelper::filterNonExportableCharacters(certDeviceId);
    if (certDeviceId != deviceInfo.id) {
        sonicWarning() << "BluetoothLinkProviderImpl: DeviceID in cert doesn't match deviceID in identity packet." << deviceInfo.id << "vs" << certDeviceId;
        return false;
    }

    if (KdeConnectConfig::instance().trustedDevices().contains(deviceInfo.id)
        && deviceInfo.certificate != KdeConnectConfig::instance().getTrustedDeviceCertificate(deviceInfo.id)) {
        sonicWarning() << "BluetoothLinkProviderImpl: Certificate doesn't match the one stored for trusted device" << deviceInfo.id;
        return false;
    }

    return true;
}

void BluetoothLinkProviderImpl::onLinkDestroyed(const QString &deviceId, DeviceLink *oldPtr)
{
    sonicDebug() << "BluetoothLinkProviderImpl deviceLinkDestroyed" << deviceId;
    // A link that failed its handshake was never added, so another one can be stored for this device
    if (mLinks.value(deviceId) == oldPtr) {
        mLinks.remove(deviceId);
    }
}

void BluetoothLinkProviderImpl::socketDisconnected(const QBluetoothAddress &peer, MultiplexChannel *socket)
{
    sonicDebug() << "BluetoothLinkProviderImpl socketDisconnected";
    disconnect(socket, nullptr, this, nullptr);
    sonicDebug() << "socketDisconnected :: After calling disconnect";

    // Once there is a BluetoothDeviceLink, it owns the multiplexer and deletes it
    ConnectionMultiplexer *multiplexer = mSockets.take(peer);
    if (multiplexer && multiplexer->parent() == this) {
        multiplexer->deleteLater();
    }
    sonicDebug() << "socketDisconnected :: After calling remove";
}

BluetoothLinkProviderImpl::~BluetoothLinkProviderImpl()
{
}

#include "moc_bluetoothlinkproviderimpl.cpp"
