#pragma once

#include <QHostInfo>
#include <QSslSocket>
#include <QTcpServer>

namespace LocalTlsTest {

inline bool listen(QTcpServer& server)
{
    // The certificate has a DNS SAN for localhost. Match the resolver's loopback family.
    const auto addresses = QHostInfo::fromName(QStringLiteral("localhost")).addresses();
    for (const auto& address : addresses) {
        if (address.isLoopback() && server.listen(address)) return true;
    }
    return false;
}

inline bool configureBackend()
{
#ifdef Q_OS_MACOS
    // The test servers load PEM keys directly, outside the user's Keychain.
    return QSslSocket::setActiveBackend(QStringLiteral("openssl")) && QSslSocket::supportsSsl();
#else
    return true;
#endif
}

}
