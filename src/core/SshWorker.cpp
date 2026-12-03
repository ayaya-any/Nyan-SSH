#include "core/SshWorker.h"

#include <QElapsedTimer>
#include <QThread>

#include <libssh2.h>

namespace nyan {

SshWorker::SshWorker(QObject *parent)
    : QObject(parent)
{
}

SshWorker::~SshWorker() = default;

void SshWorker::start(const SshConfig &config, const QString &expectedFingerprint)
{
    if (m_started)
        return;
    m_started = true;
    m_stop = false;

    setState(SshState::Connecting, QStringLiteral("正在连接 %1:%2").arg(config.host).arg(config.port));

    const auto hostKeyCallback = [this](const QString &keyType, const QString &fingerprint,
                                        const QString &expected) {
        return askHostKey(keyType, fingerprint, expected);
    };
    const auto keyboardCallback =
        [this](const QString &name, const QString &instruction, const QStringList &prompts,
               const QByteArray &echoMasks, const QStringList &prefills, QStringList *answers,
               QString *error) {
            return askKeyboardInteractive(name, instruction, prompts, echoMasks, prefills, answers,
                                          error);
        };

    setState(SshState::Authenticating, QStringLiteral("正在验证服务器身份"));
    QString error;
    if (!m_connection.connect(config, expectedFingerprint, hostKeyCallback, keyboardCallback,
                              &error)) {
        const bool authIssue = !m_connection.allowedAuthMethods().isEmpty()
                               || error.contains(QStringLiteral("认证"));
        setState(SshState::Failed, error);
        if (authIssue)
            emit authenticationFailed(m_connection.allowedAuthMethods(), error);
        else
            emit errorOccurred(error);
        emit finished();
        return;
    }

    emit connected(m_connection.hostKeyInfo().keyType, m_connection.hostKeyInfo().fingerprint);

    setState(SshState::Connected, QStringLiteral("正在打开终端"));
    if (!m_connection.openShell(&error)) {
        setState(SshState::Failed, error);
        emit errorOccurred(error);
        m_connection.disconnect();
        emit finished();
        return;
    }

    setState(SshState::Connected, QStringLiteral("已连接"));
    m_connection.setBlocking(false);

    QElapsedTimer keepAliveTimer;
    keepAliveTimer.start();
    int secondsToNextKeepAlive = config.keepAliveSeconds;
    QByteArray pending;
    int pendingOffset = 0;
    QString disconnectReason = QStringLiteral("连接已关闭");
    QByteArray received;
    received.reserve(512 * 1024);

    while (!m_stop.load(std::memory_order_relaxed)) {
        bool didWork = false;
        LIBSSH2_CHANNEL *channel = m_connection.channel();
        if (!channel) {
            disconnectReason = QStringLiteral("SSH 通道已关闭");
            break;
        }

        if (pending.isEmpty()) {
            pending = takePendingWrite();
            pendingOffset = 0;
        }

        if (!pending.isEmpty()) {
            const ssize_t written = libssh2_channel_write_ex(
                channel, 0, pending.constData() + pendingOffset,
                static_cast<size_t>(pending.size() - pendingOffset));
            if (written > 0) {
                didWork = true;
                pendingOffset += static_cast<int>(written);
                if (pendingOffset >= pending.size()) {
                    pending.clear();
                    pendingOffset = 0;
                }
            } else if (written < 0 && written != LIBSSH2_ERROR_EAGAIN) {
                disconnectReason = SshConnection::lastErrorText(m_connection.session(),
                                                                QStringLiteral("写入终端失败"));
                emit errorOccurred(disconnectReason);
                break;
            }
        }

        char buffer[32768];
        ssize_t read = 0;
        received.clear();
        while ((read = libssh2_channel_read_ex(channel, 0, buffer, sizeof(buffer))) > 0) {
            received.append(buffer, static_cast<int>(read));
            if (received.size() >= 512 * 1024)
                break;
        }
        if (!received.isEmpty()) {
            didWork = true;
            emit dataReceived(received);
        }

        if (read < 0 && read != LIBSSH2_ERROR_EAGAIN) {
            disconnectReason = SshConnection::lastErrorText(m_connection.session(),
                                                            QStringLiteral("读取终端数据失败"));
            emit errorOccurred(disconnectReason);
            break;
        }

        const int eof = libssh2_channel_eof(channel);
        if (eof == 1) {
            disconnectReason = QStringLiteral("远程主机关闭了连接");
            break;
        }
        if (eof < 0 && eof != LIBSSH2_ERROR_EAGAIN) {
            disconnectReason = SshConnection::lastErrorText(m_connection.session(),
                                                            QStringLiteral("检测终端状态失败"));
            emit errorOccurred(disconnectReason);
            break;
        }

        const int cols = m_pendingCols.exchange(0);
        const int rows = m_pendingRows.exchange(0);
        if (cols > 0 && rows > 0 && m_connection.channel()) {
            didWork = true;
            libssh2_channel_request_pty_size_ex(m_connection.channel(), cols, rows, 0, 0);
        }

        if (config.keepAliveSeconds > 0
            && keepAliveTimer.elapsed() >= qMax(1, secondsToNextKeepAlive) * 1000) {
            int nextKeepAlive = config.keepAliveSeconds;
            const int keepAliveResult =
                libssh2_keepalive_send(m_connection.session(), &nextKeepAlive);
            if (keepAliveResult < 0 && keepAliveResult != LIBSSH2_ERROR_EAGAIN) {
                disconnectReason = QStringLiteral("保活探测失败，连接可能已失效");
                emit errorOccurred(disconnectReason);
                break;
            }
            secondsToNextKeepAlive = nextKeepAlive > 0 ? nextKeepAlive : config.keepAliveSeconds;
            keepAliveTimer.restart();
        }

        if (didWork) {
            QThread::yieldCurrentThread();
        } else if (!m_stop.load(std::memory_order_relaxed)) {
            m_wakeup.wait(m_connection.socketDescriptor(), 250, !pending.isEmpty());
        }
    }

    if (pending.isEmpty()) {
        pending = takePendingWrite();
        pendingOffset = 0;
    }
    if (!pending.isEmpty() && m_connection.channel() && !m_stop.load()) {
        libssh2_channel_write_ex(m_connection.channel(), 0,
                                 pending.constData() + pendingOffset,
                                 static_cast<size_t>(pending.size() - pendingOffset));
    }

    if (m_stop.load(std::memory_order_relaxed))
        disconnectReason = QStringLiteral("会话已断开");

    setState(SshState::Disconnecting, QStringLiteral("正在关闭会话"));
    m_connection.disconnect();
    setState(SshState::Disconnected, disconnectReason);
    emit finished();
}

bool SshWorker::askHostKey(const QString &keyType, const QString &fingerprint, const QString &expected)
{
    {
        QMutexLocker locker(&m_promptMutex);
        m_promptAnswer.reset();
    }

    emit hostKeyPrompt(keyType, fingerprint, expected);

    QMutexLocker locker(&m_promptMutex);
    int ticks = 0;
    while (!m_promptAnswer.has_value() && !m_stop.load(std::memory_order_relaxed)) {
        m_promptCondition.wait(&m_promptMutex, 200);
        if (++ticks > 300) // 60 seconds
            break;
    }

    const bool accepted = m_promptAnswer.value_or(false);
    m_promptAnswer.reset();
    return accepted;
}

bool SshWorker::askKeyboardInteractive(const QString &name, const QString &instruction,
                                       const QStringList &prompts, const QByteArray &echoMasks,
                                       const QStringList &prefills, QStringList *answers, QString *error)
{
    {
        QMutexLocker locker(&m_promptMutex);
        m_keyboardPromptAnswered = false;
        m_keyboardPromptAccepted = false;
        m_keyboardPromptAnswers.clear();
    }

    emit keyboardInteractivePrompt(name, instruction, prompts, echoMasks, prefills);

    QMutexLocker locker(&m_promptMutex);
    int ticks = 0;
    while (!m_keyboardPromptAnswered && !m_stop.load(std::memory_order_relaxed)) {
        m_promptCondition.wait(&m_promptMutex, 200);
        if (++ticks > 600) // two minutes for slow OTP entry
            break;
    }

    const bool answered = m_keyboardPromptAnswered;
    const bool accepted = m_keyboardPromptAccepted;
    const QStringList responses = m_keyboardPromptAnswers;
    m_keyboardPromptAnswered = false;
    m_keyboardPromptAccepted = false;
    m_keyboardPromptAnswers.clear();

    if (!answered) {
        if (error)
            *error = QStringLiteral("键盘交互认证等待超时或连接已取消");
        return false;
    }
    if (!accepted) {
        if (error)
            *error = QStringLiteral("已取消键盘交互认证");
        return false;
    }
    if (answers)
        *answers = responses;
    return true;
}

QByteArray SshWorker::takePendingWrite()
{
    QMutexLocker locker(&m_writeMutex);
    QByteArray data;
    data.swap(m_pendingWrite);
    return data;
}

void SshWorker::enqueueWrite(const QByteArray &data)
{
    if (data.isEmpty())
        return;
    {
        QMutexLocker locker(&m_writeMutex);
        m_pendingWrite.append(data);
    }
    wakeWorker();
}

void SshWorker::requestResize(int cols, int rows)
{
    if (cols > 0)
        m_pendingCols.store(cols);
    if (rows > 0)
        m_pendingRows.store(rows);
    wakeWorker();
}

void SshWorker::respondHostKey(bool accept)
{
    QMutexLocker locker(&m_promptMutex);
    m_promptAnswer = accept;
    m_promptCondition.wakeAll();
}

void SshWorker::respondKeyboardInteractive(bool accepted, const QStringList &answers)
{
    QMutexLocker locker(&m_promptMutex);
    m_keyboardPromptAnswers = answers;
    m_keyboardPromptAccepted = accepted;
    m_keyboardPromptAnswered = true;
    m_promptCondition.wakeAll();
}

void SshWorker::requestStop()
{
    m_stop.store(true, std::memory_order_relaxed);
    {
        QMutexLocker locker(&m_promptMutex);
        m_promptCondition.wakeAll();
    }
    wakeWorker();
}

void SshWorker::wakeWorker()
{
    m_wakeup.wake();
}

void SshWorker::setState(SshState state, const QString &detail)
{
    emit stateChanged(state, detail);
}

} // namespace nyan
