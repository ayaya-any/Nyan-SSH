#pragma once

#include <QtGlobal>

namespace nyan {

/// A loopback UDP descriptor used to interrupt a blocking socket wait from
/// another thread.  The descriptor is intentionally independent of the Qt
/// event loop so worker threads can use select() directly.
class SocketWakeup {
public:
    enum class WaitResult {
        Timeout,
        Wake,
        SocketReady,
    };

    SocketWakeup();
    ~SocketWakeup();

    SocketWakeup(const SocketWakeup &) = delete;
    SocketWakeup &operator=(const SocketWakeup &) = delete;

    qintptr readDescriptor() const { return m_socket; }
    bool isValid() const { return m_socket >= 0; }
    void wake();
    void drain();
    WaitResult wait(qintptr socketDescriptor, int timeoutMs, bool waitWritable = false);

private:
    void closeSocket();

    qintptr m_socket = -1;
    quint16 m_port = 0;
};

} // namespace nyan
