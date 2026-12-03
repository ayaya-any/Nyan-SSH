#include "core/SocketWakeup.h"

#include <cstring>
#include <QThread>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#else
#  include <arpa/inet.h>
#  include <fcntl.h>
#  include <netinet/in.h>
#  include <sys/select.h>
#  include <sys/socket.h>
#  include <unistd.h>
#endif

namespace nyan {
namespace {

#ifdef Q_OS_WIN
using NativeSocket = SOCKET;
constexpr NativeSocket kInvalidSocket = INVALID_SOCKET;

void ensureWinsock()
{
    static const bool initialized = [] {
        WSADATA data{};
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    Q_UNUSED(initialized);
}

void closeSocket(NativeSocket socket)
{
    if (socket != kInvalidSocket)
        ::closesocket(socket);
}
#else
using NativeSocket = int;
constexpr NativeSocket kInvalidSocket = -1;

void ensureWinsock()
{
}

void closeSocket(NativeSocket socket)
{
    if (socket >= 0)
        ::close(socket);
}
#endif

bool setNonBlocking(NativeSocket socket)
{
#ifdef Q_OS_WIN
    u_long nonBlocking = 1;
    return ::ioctlsocket(socket, FIONBIO, &nonBlocking) == 0;
#else
    const int flags = ::fcntl(socket, F_GETFL, 0);
    return flags >= 0 && ::fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

} // namespace

SocketWakeup::SocketWakeup()
{
    ensureWinsock();
    const NativeSocket socket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket == kInvalidSocket)
        return;

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (::bind(socket, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) {
        nyan::closeSocket(socket);
        return;
    }
    socklen_t length = sizeof(address);
    if (::getsockname(socket, reinterpret_cast<sockaddr *>(&address), &length) != 0
        || !setNonBlocking(socket)) {
        nyan::closeSocket(socket);
        return;
    }

#ifdef Q_OS_WIN
    m_socket = static_cast<qintptr>(socket);
#else
    m_socket = socket;
#endif
    m_port = ntohs(address.sin_port);
}

SocketWakeup::~SocketWakeup()
{
    closeSocket();
}

void SocketWakeup::closeSocket()
{
#ifdef Q_OS_WIN
    nyan::closeSocket(static_cast<NativeSocket>(m_socket));
#else
    nyan::closeSocket(static_cast<NativeSocket>(m_socket));
#endif
    m_socket = -1;
    m_port = 0;
}

void SocketWakeup::wake()
{
    if (m_socket < 0 || m_port == 0)
        return;

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(m_port);
    const char byte = 1;
#ifdef Q_OS_WIN
    ::sendto(static_cast<NativeSocket>(m_socket), &byte, 1, 0,
             reinterpret_cast<const sockaddr *>(&address), sizeof(address));
#else
    ::sendto(static_cast<NativeSocket>(m_socket), &byte, 1, 0,
             reinterpret_cast<const sockaddr *>(&address), sizeof(address));
#endif
}

void SocketWakeup::drain()
{
    if (m_socket < 0)
        return;
    char buffer[64];
    for (;;) {
        const auto received = ::recv(static_cast<NativeSocket>(m_socket), buffer, sizeof(buffer), 0);
        if (received <= 0)
            break;
    }
}

SocketWakeup::WaitResult SocketWakeup::wait(qintptr socketDescriptor, int timeoutMs,
                                           bool waitWritable)
{
    if (m_socket < 0) {
        QThread::msleep(qBound(1, timeoutMs, 8));
        return WaitResult::Timeout;
    }

    fd_set readSet;
    fd_set writeSet;
    fd_set errorSet;
    FD_ZERO(&readSet);
    FD_ZERO(&writeSet);
    FD_ZERO(&errorSet);

    const NativeSocket wakeSocket = static_cast<NativeSocket>(m_socket);
    FD_SET(wakeSocket, &readSet);

    NativeSocket sshSocket = kInvalidSocket;
    if (socketDescriptor >= 0) {
        sshSocket = static_cast<NativeSocket>(socketDescriptor);
        FD_SET(sshSocket, &readSet);
        FD_SET(sshSocket, &errorSet);
        if (waitWritable)
            FD_SET(sshSocket, &writeSet);
    }

    timeval timeout{};
    timeout.tv_sec = qMax(0, timeoutMs) / 1000;
    timeout.tv_usec = (qMax(0, timeoutMs) % 1000) * 1000;

#ifdef Q_OS_WIN
    const int ready = ::select(0, &readSet, &writeSet, &errorSet, &timeout);
#else
    const int maxDescriptor = qMax(static_cast<int>(wakeSocket), static_cast<int>(sshSocket)) + 1;
    const int ready = ::select(maxDescriptor, &readSet, &writeSet, &errorSet, &timeout);
#endif
    if (ready <= 0)
        return WaitResult::Timeout;

    if (sshSocket != kInvalidSocket
        && (FD_ISSET(sshSocket, &readSet) || FD_ISSET(sshSocket, &writeSet)
            || FD_ISSET(sshSocket, &errorSet))) {
        if (FD_ISSET(wakeSocket, &readSet))
            drain();
        return WaitResult::SocketReady;
    }

    if (FD_ISSET(wakeSocket, &readSet)) {
        drain();
        return WaitResult::Wake;
    }
    return WaitResult::Timeout;
}

} // namespace nyan
