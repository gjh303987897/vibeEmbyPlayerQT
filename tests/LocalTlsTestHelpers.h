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

inline void configureBackend()
{
#ifdef Q_OS_MACOS
    // The test servers load a PEM key directly, outside the user's Keychain.
    if (QSslSocket::availableBackends().contains(QStringLiteral("openssl")))
        QSslSocket::setActiveBackend(QStringLiteral("openssl"));
#endif
}

}
