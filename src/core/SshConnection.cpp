#include "core/SshConnection.h"

#include <QCryptographicHash>
#include <QFileInfo>

#include <libssh2_sftp.h>

#include <cstring>
#include <cstdlib>
#include <mutex>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#else
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <sys/select.h>
#  include <sys/socket.h>
#  include <unistd.h>
#endif

namespace nyan {
namespace {

#ifdef Q_OS_WIN
constexpr auto kInvalidSocket = INVALID_SOCKET;

void closeNativeSocket(SOCKET socket)
{
    ::closesocket(socket);
}

QString wsaErrorText(int code)
{
    switch (code) {
    case WSAECONNREFUSED:
        return QStringLiteral("连接被拒绝（目标端口未开放）");
    case WSAETIMEDOUT:
        return QStringLiteral("连接超时");
    case WSAHOST_NOT_FOUND:
    case WSATRY_AGAIN:
    case WSANO_RECOVERY:
        return QStringLiteral("无法解析主机名");
    case WSAENETUNREACH:
        return QStringLiteral("网络不可达");
    case WSAEHOSTUNREACH:
        return QStringLiteral("主机不可达");
    case WSAEACCES:
        return QStringLiteral("连接被系统策略阻止");
    default:
        return QStringLiteral("网络错误（WSA %1）").arg(code);
    }
}
#else
constexpr auto kInvalidSocket = -1;

void closeNativeSocket(int socket)
{
    ::close(socket);
}
#endif

QByteArray toSshString(const QString &value)
{
    return value.toUtf8();
}

struct KeyboardInteractiveContext {
    LIBSSH2_SESSION *session = nullptr;
    const SshConnection::KeyboardInteractiveCallback *callback = nullptr;
    QString storedPassword;
    QString failure;
};

void keyboardInteractiveResponseCallback(const char *name, int nameLength,
                                         const char *instruction, int instructionLength,
                                         int promptCount,
                                         const LIBSSH2_USERAUTH_KBDINT_PROMPT *prompts,
                                         LIBSSH2_USERAUTH_KBDINT_RESPONSE *responses,
                                         void **abstract)
{
    auto *context = abstract ? static_cast<KeyboardInteractiveContext *>(*abstract) : nullptr;
    if (!context || !context->callback || promptCount <= 0 || !prompts || !responses)
        return;

    QStringList promptTexts;
    QStringList prefills;
    QByteArray echoMasks;
    promptTexts.reserve(promptCount);
    prefills.reserve(promptCount);
    bool passwordPrefilled = false;
    for (int index = 0; index < promptCount; ++index) {
        const auto &prompt = prompts[index];
        promptTexts.append(QString::fromUtf8(reinterpret_cast<const char *>(prompt.text),
                                             static_cast<int>(prompt.length)));
        echoMasks.append(prompt.echo ? char(1) : char(0));
        QString prefill;
        if (!prompt.echo && !passwordPrefilled && !context->storedPassword.isEmpty()) {
            prefill = context->storedPassword;
            passwordPrefilled = true;
        }
        prefills.append(prefill);
    }

    QStringList answers;
    QString error;
    const QString promptName = QString::fromUtf8(name, nameLength);
    const QString promptInstruction = QString::fromUtf8(instruction, instructionLength);
    if (!(*context->callback)(promptName, promptInstruction, promptTexts, echoMasks, prefills,
                              &answers, &error)) {
        context->failure = error.isEmpty() ? QStringLiteral("已取消键盘交互认证") : error;
        return;
    }

    for (int index = 0; index < promptCount; ++index) {
        const QByteArray answer = answers.value(index).toUtf8();
        // libssh2_session_init() uses the default allocator, and libssh2 frees
        // keyboard-interactive responses with that allocator after sending.
        auto *memory = static_cast<char *>(std::malloc(static_cast<size_t>(answer.size()) + 1));
        if (!memory) {
            responses[index].text = nullptr;
            responses[index].length = 0;
            continue;
        }
        if (!answer.isEmpty())
            std::memcpy(memory, answer.constData(), static_cast<size_t>(answer.size()));
        memory[answer.size()] = '\0';
        responses[index].text = memory;
        responses[index].length = static_cast<unsigned int>(answer.size());
    }
}

} // namespace

SshConnection::SshConnection() = default;

SshConnection::~SshConnection()
{
    disconnect();
}

void SshConnection::globalInit()
{
    static std::once_flag once;
    std::call_once(once, [] {
#ifdef Q_OS_WIN
        WSADATA data{};
        WSAStartup(MAKEWORD(2, 2), &data);
#endif
        libssh2_init(0);
    });
}

QString SshConnection::computeFingerprint(const QByteArray &keyBlob)
{
    const QByteArray digest = QCryptographicHash::hash(keyBlob, QCryptographicHash::Sha256);
    return QStringLiteral("SHA256:") + QString::fromLatin1(digest.toBase64(QByteArray::Base64Encoding
                                                                         | QByteArray::OmitTrailingEquals));
}

QString SshConnection::hostKeyTypeName(int type)
{
    switch (type) {
    case LIBSSH2_HOSTKEY_TYPE_RSA:
        return QStringLiteral("ssh-rsa");
    case LIBSSH2_HOSTKEY_TYPE_DSS:
        return QStringLiteral("ssh-dss");
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_256:
        return QStringLiteral("ecdsa-sha2-nistp256");
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_384:
        return QStringLiteral("ecdsa-sha2-nistp384");
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_521:
        return QStringLiteral("ecdsa-sha2-nistp521");
    case LIBSSH2_HOSTKEY_TYPE_ED25519:
        return QStringLiteral("ssh-ed25519");
    default:
        return QStringLiteral("未知密钥");
    }
}

QString SshConnection::lastErrorText(LIBSSH2_SESSION *session, const QString &context)
{
    if (!session)
        return context;
    char *message = nullptr;
    int length = 0;
    const int code = libssh2_session_last_error(session, &message, &length, 0);
    const QString detail = message && length > 0 ? QString::fromUtf8(message, length) : QStringLiteral("未知错误");
    return QStringLiteral("%1：%2（libssh2 %3）").arg(context, detail, QString::number(code));
}

bool SshConnection::createSocket(const QString &host, quint16 port, qintptr *socketHandle, QString *error)
{
    const QByteArray hostUtf8 = host.toUtf8();
    const QByteArray portText = QByteArray::number(port);

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo *addresses = nullptr;
    const int resolved = ::getaddrinfo(hostUtf8.constData(), portText.constData(), &hints, &addresses);
    if (resolved != 0 || addresses == nullptr) {
        if (error)
            *error = QStringLiteral("无法解析主机 %1").arg(host);
        return false;
    }

    QString lastError = QStringLiteral("无法连接到 %1:%2").arg(host).arg(port);
    for (addrinfo *address = addresses; address; address = address->ai_next) {
#ifdef Q_OS_WIN
        SOCKET native = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (native == kInvalidSocket)
            continue;

        u_long nonBlocking = 1;
        ::ioctlsocket(native, FIONBIO, &nonBlocking);

        const int rc = ::connect(native, address->ai_addr, static_cast<int>(address->ai_addrlen));
        if (rc == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK) {
            const int code = WSAGetLastError();
            lastError = wsaErrorText(code);
            closeNativeSocket(native);
            continue;
        }

        fd_set writeSet;
        fd_set errorSet;
        FD_ZERO(&writeSet);
        FD_ZERO(&errorSet);
        FD_SET(native, &writeSet);
        FD_SET(native, &errorSet);
        timeval timeout{};
        timeout.tv_sec = 15;
        timeout.tv_usec = 0;
        const int selected = ::select(0, nullptr, &writeSet, &errorSet, &timeout);
        if (selected <= 0) {
            lastError = selected == 0 ? QStringLiteral("连接超时") : wsaErrorText(WSAGetLastError());
            closeNativeSocket(native);
            continue;
        }

        int socketError = 0;
        int optionLength = sizeof(socketError);
        ::getsockopt(native, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&socketError), &optionLength);
        if (socketError != 0) {
            lastError = wsaErrorText(socketError);
            closeNativeSocket(native);
            continue;
        }

        nonBlocking = 0;
        ::ioctlsocket(native, FIONBIO, &nonBlocking);
        int noDelay = 1;
        ::setsockopt(native, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&noDelay), sizeof(noDelay));

        *socketHandle = static_cast<qintptr>(native);
        ::freeaddrinfo(addresses);
        return true;
#else
        const int native = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (native == kInvalidSocket)
            continue;
        if (::connect(native, address->ai_addr, address->ai_addrlen) == 0) {
            int noDelay = 1;
            ::setsockopt(native, IPPROTO_TCP, TCP_NODELAY, &noDelay, sizeof(noDelay));
            *socketHandle = native;
            ::freeaddrinfo(addresses);
            return true;
        }
        lastError = QString::fromLocal8Bit(std::strerror(errno));
        closeNativeSocket(native);
#endif
    }

    ::freeaddrinfo(addresses);
    if (error)
        *error = lastError;
    return false;
}

void SshConnection::cleanupSocket()
{
    if (m_socket >= 0) {
        closeNativeSocket(static_cast<decltype(kInvalidSocket)>(m_socketNative));
        m_socket = -1;
        m_socketNative = static_cast<libssh2_socket_t>(~0ull);
    }
}

bool SshConnection::connect(const SshConfig &config, const QString &expectedFingerprint,
                            const HostKeyCallback &hostKeyCallback,
                            const KeyboardInteractiveCallback &keyboardInteractiveCallback, QString *error)
{
    globalInit();
    disconnect();

    m_config = config;
    m_keyboardInteractiveCallback = keyboardInteractiveCallback;
    m_lastErrorCode = 0;
    if (config.host.trimmed().isEmpty() || config.username.trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("主机与用户名不能为空");
        return false;
    }

    qintptr socket = -1;
    if (!createSocket(config.host, config.port, &socket, error))
        return false;
    m_socket = socket;
    m_socketNative = static_cast<libssh2_socket_t>(socket);

    m_session = libssh2_session_init();
    if (!m_session) {
        if (error)
            *error = QStringLiteral("无法初始化 SSH 会话");
        disconnect();
        return false;
    }
    libssh2_session_set_timeout(m_session, 20000);
    libssh2_session_set_blocking(m_session, 1);

    int rc = libssh2_session_handshake(m_session, m_socketNative);
    if (rc != 0) {
        m_lastErrorCode = rc;
        if (error)
            *error = lastErrorText(m_session, QStringLiteral("SSH 握手失败"));
        disconnect();
        return false;
    }

    size_t keyLength = 0;
    int keyType = 0;
    const char *key = libssh2_session_hostkey(m_session, &keyLength, &keyType);
    if (!key || keyLength == 0) {
        if (error)
            *error = QStringLiteral("服务器未提供主机密钥");
        disconnect();
        return false;
    }

    const QByteArray keyBlob(key, static_cast<int>(keyLength));
    m_hostKey.keyType = hostKeyTypeName(keyType);
    m_hostKey.fingerprint = computeFingerprint(keyBlob);

    if (expectedFingerprint.isEmpty()) {
        if (!hostKeyCallback || !hostKeyCallback(m_hostKey.keyType, m_hostKey.fingerprint, QString())) {
            if (error)
                *error = QStringLiteral("已取消连接：主机密钥未被信任");
            disconnect();
            return false;
        }
    } else if (expectedFingerprint != m_hostKey.fingerprint) {
        if (!hostKeyCallback
            || !hostKeyCallback(m_hostKey.keyType, m_hostKey.fingerprint, expectedFingerprint)) {
            if (error)
                *error = QStringLiteral("主机密钥已改变，连接已被阻止");
            disconnect();
            return false;
        }
    }

    if (!authenticate(config, error)) {
        disconnect();
        return false;
    }

    libssh2_keepalive_config(m_session, 1, qBound(0, config.keepAliveSeconds, 3600));
    return true;
}

bool SshConnection::authenticate(const SshConfig &config, QString *error)
{
    m_allowedAuthMethods.clear();
    QString primaryError;

    bool authenticated = false;
    if (config.auth == AuthType::Agent) {
        authenticated = authenticateAgent(config, config.username, &primaryError);
    } else if (config.auth == AuthType::KeyboardInteractive) {
        authenticated = authenticateKeyboardInteractive(config, config.username, &primaryError);
    } else if (config.auth == AuthType::PublicKey) {
        authenticated = authenticatePublicKey(config, config.username, &primaryError);
    } else {
        authenticated = authenticatePassword(config.username, config.password, &primaryError);
    }
    if (authenticated)
        return true;

    refreshAllowedAuthMethods(config.username);

    // Password-only servers and keyboard-interactive servers are common on
    // the same host (for example a password followed by an OTP prompt).  If
    // the direct password attempt failed, transparently continue with the
    // interactive method when the server advertises it.
    if (config.auth == AuthType::Password
        && m_allowedAuthMethods.contains(QStringLiteral("keyboard-interactive"))) {
        QString interactiveError;
        if (authenticateKeyboardInteractive(config, config.username, &interactiveError)) {
            m_lastErrorCode = 0;
            m_allowedAuthMethods.clear();
            return true;
        }
        if (!interactiveError.isEmpty())
            primaryError = interactiveError;
    }

    if (error) {
        if (primaryError.isEmpty())
            primaryError = QStringLiteral("认证失败，请检查用户名与凭据");
        if (!m_allowedAuthMethods.isEmpty()) {
            primaryError += QStringLiteral("；服务器允许：%1")
                                .arg(m_allowedAuthMethods.join(QStringLiteral(", ")));
        }
        *error = primaryError;
    }
    return false;
}

bool SshConnection::authenticatePassword(const QString &username, const QString &password, QString *error)
{
    const QByteArray user = toSshString(username);
    const QByteArray secret = toSshString(password);
    const int rc = libssh2_userauth_password_ex(
        m_session, user.constData(), static_cast<unsigned int>(user.size()), secret.constData(),
        static_cast<unsigned int>(secret.size()), nullptr);
    m_lastErrorCode = rc;
    if (rc == 0)
        return true;
    if (error) {
        if (rc == LIBSSH2_ERROR_AUTHENTICATION_FAILED)
            *error = QStringLiteral("密码认证失败，请检查用户名与密码");
        else
            *error = lastErrorText(m_session, QStringLiteral("密码认证失败"));
    }
    return false;
}

bool SshConnection::authenticatePublicKey(const SshConfig &config, const QString &username, QString *error)
{
    const QString path = config.privateKeyPath;
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        if (error)
            *error = QStringLiteral("私钥文件不存在：%1").arg(path);
        m_lastErrorCode = LIBSSH2_ERROR_FILE;
        return false;
    }

    const QByteArray user = toSshString(username);
    const QByteArray keyPath = path.toUtf8();
    const QByteArray passphrase = config.passphrase.toUtf8();
    const int rc = libssh2_userauth_publickey_fromfile_ex(
        m_session, user.constData(), static_cast<unsigned int>(user.size()), nullptr,
        keyPath.constData(), passphrase.isEmpty() ? nullptr : passphrase.constData());
    m_lastErrorCode = rc;
    if (rc == 0)
        return true;

    if (error) {
        if (rc == LIBSSH2_ERROR_PUBLICKEY_UNVERIFIED)
            *error = QStringLiteral("私钥认证失败，服务器拒绝了该密钥");
        else if (rc == LIBSSH2_ERROR_FILE)
            *error = QStringLiteral("无法读取私钥文件（请检查格式、权限或口令）");
        else
            *error = lastErrorText(m_session, QStringLiteral("私钥认证失败"));
    }
    return false;
}

bool SshConnection::authenticateKeyboardInteractive(const SshConfig &config, const QString &username,
                                                    QString *error)
{
    if (!m_keyboardInteractiveCallback) {
        if (error)
            *error = QStringLiteral("服务器要求键盘交互认证，但当前连接无法显示交互提示");
        m_lastErrorCode = LIBSSH2_ERROR_AUTHENTICATION_FAILED;
        return false;
    }

    KeyboardInteractiveContext context;
    context.session = m_session;
    context.callback = &m_keyboardInteractiveCallback;
    context.storedPassword = config.password;

    void **abstractSlot = libssh2_session_abstract(m_session);
    void *previousAbstract = abstractSlot ? *abstractSlot : nullptr;
    if (abstractSlot)
        *abstractSlot = &context;

    const QByteArray user = toSshString(username);
    const int rc = libssh2_userauth_keyboard_interactive_ex(
        m_session, user.constData(), static_cast<unsigned int>(user.size()),
        keyboardInteractiveResponseCallback);

    if (abstractSlot)
        *abstractSlot = previousAbstract;

    if (!context.failure.isEmpty()) {
        if (error)
            *error = context.failure;
        m_lastErrorCode = LIBSSH2_ERROR_AUTHENTICATION_FAILED;
        return false;
    }
    m_lastErrorCode = rc;
    if (rc == 0)
        return true;

    if (error) {
        if (rc == LIBSSH2_ERROR_AUTHENTICATION_FAILED)
            *error = QStringLiteral("键盘交互认证失败，请检查动态口令或二次验证信息");
        else
            *error = lastErrorText(m_session, QStringLiteral("键盘交互认证失败"));
    }
    return false;
}

bool SshConnection::authenticateAgent(const SshConfig &config, const QString &username, QString *error)
{
    LIBSSH2_AGENT *agent = libssh2_agent_init(m_session);
    if (!agent) {
        if (error)
            *error = QStringLiteral("无法初始化 SSH Agent");
        m_lastErrorCode = LIBSSH2_ERROR_ALLOC;
        return false;
    }

    const QByteArray identityPath = config.agentIdentityPath.toUtf8();
    if (!identityPath.isEmpty())
        libssh2_agent_set_identity_path(agent, identityPath.constData());

    int rc = libssh2_agent_connect(agent);
    if (rc != 0) {
        if (error)
            *error = QStringLiteral("无法连接 SSH Agent（请确认 Windows OpenSSH Agent 或 SSH_AUTH_SOCK 可用）");
        m_lastErrorCode = rc;
        libssh2_agent_free(agent);
        return false;
    }

    rc = libssh2_agent_list_identities(agent);
    if (rc != 0) {
        if (error)
            *error = lastErrorText(m_session, QStringLiteral("无法读取 SSH Agent 密钥列表"));
        m_lastErrorCode = rc;
        libssh2_agent_disconnect(agent);
        libssh2_agent_free(agent);
        return false;
    }

    const QByteArray user = toSshString(username);
    struct libssh2_agent_publickey *identity = nullptr;
    struct libssh2_agent_publickey *previous = nullptr;
    bool attempted = false;
    rc = 0;
    while (libssh2_agent_get_identity(agent, &identity, previous) == 0) {
        attempted = true;
        rc = libssh2_agent_userauth(agent, user.constData(), identity);
        if (rc == 0) {
            m_lastErrorCode = 0;
            libssh2_agent_disconnect(agent);
            libssh2_agent_free(agent);
            return true;
        }
        previous = identity;
    }

    if (error) {
        *error = attempted ? QStringLiteral("SSH Agent 中的密钥均被服务器拒绝")
                           : QStringLiteral("SSH Agent 中没有可用密钥，请先运行 ssh-add 加载密钥");
    }
    m_lastErrorCode = rc;
    libssh2_agent_disconnect(agent);
    libssh2_agent_free(agent);
    return false;
}

void SshConnection::refreshAllowedAuthMethods(const QString &username)
{
    m_allowedAuthMethods.clear();
    if (!m_session)
        return;
    const QByteArray user = toSshString(username);
    char *methods = libssh2_userauth_list(m_session, user.constData(),
                                          static_cast<unsigned int>(user.size()));
    if (!methods)
        return;
    const QStringList parts = QString::fromLatin1(methods).split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString method = part.trimmed();
        if (!method.isEmpty())
            m_allowedAuthMethods.append(method);
    }
}

bool SshConnection::openShell(QString *error)
{
    if (!m_session) {
        if (error)
            *error = QStringLiteral("SSH 会话尚未建立");
        return false;
    }
    if (m_channel)
        return true;

    m_channel = libssh2_channel_open_session(m_session);
    if (!m_channel) {
        if (error)
            *error = lastErrorText(m_session, QStringLiteral("无法打开 SSH 通道"));
        return false;
    }

    const QByteArray term = m_config.terminalType.toUtf8();
    const int cols = qBound(2, m_config.cols, 1000);
    const int rows = qBound(2, m_config.rows, 500);
    int rc = libssh2_channel_request_pty_ex(m_channel, term.constData(), static_cast<unsigned int>(term.size()),
                                            nullptr, 0, cols, rows, 0, 0);
    if (rc != 0) {
        if (error)
            *error = lastErrorText(m_session, QStringLiteral("无法申请伪终端"));
        libssh2_channel_free(m_channel);
        m_channel = nullptr;
        return false;
    }

    rc = libssh2_channel_shell(m_channel);
    if (rc != 0) {
        if (error)
            *error = lastErrorText(m_session, QStringLiteral("无法启动远程 Shell"));
        libssh2_channel_free(m_channel);
        m_channel = nullptr;
        return false;
    }

    libssh2_channel_set_blocking(m_channel, 0);
    return true;
}

LIBSSH2_SFTP *SshConnection::openSftp(QString *error)
{
    if (!m_session) {
        if (error)
            *error = QStringLiteral("SSH 会话尚未建立");
        return nullptr;
    }
    LIBSSH2_SFTP *sftp = libssh2_sftp_init(m_session);
    if (!sftp && error)
        *error = lastErrorText(m_session, QStringLiteral("无法启动 SFTP 子系统"));
    return sftp;
}

void SshConnection::setBlocking(bool blocking)
{
    if (m_session)
        libssh2_session_set_blocking(m_session, blocking ? 1 : 0);
}


void SshConnection::disconnect()
{
    if (m_channel) {
        libssh2_channel_free(m_channel);
        m_channel = nullptr;
    }
    if (m_session) {
        libssh2_session_disconnect_ex(m_session, SSH_DISCONNECT_BY_APPLICATION, "bye", "");
        libssh2_session_free(m_session);
        m_session = nullptr;
    }
    cleanupSocket();
}

} // namespace nyan
