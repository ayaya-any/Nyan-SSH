#include "ui/SessionTab.h"

#include "core/AppPaths.h"
#include "core/HostKeyStore.h"
#include "core/SessionStore.h"
#include "core/SshWorker.h"
#include "term/TerminalWidget.h"
#include "ui/AuthDialogs.h"
#include "ui/Dialogs.h"
#include "ui/FilePanel.h"
#include "ui/Icons.h"
#include "ui/LatencyProbe.h"
#include "ui/MaterialWidgets.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QRegularExpression>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

namespace nyan::ui {
namespace {

QString cleanTitle(const QString &raw)
{
    QString title = raw.trimmed();
    title.remove(QChar(0x1B));
    if (title.size() > 120)
        title = title.left(120);
    return title;
}

} // namespace

SessionTab::SessionTab(const SessionProfile &profile, SessionStore *sessions, HostKeyStore *hostKeys,
                       AppSettings *settings, QWidget *parent)
    : QWidget(parent)
    , m_profile(profile)
    , m_sessions(sessions)
    , m_hostKeys(hostKeys)
    , m_settings(settings)
{
    m_effectivePassword = m_profile.password();
    m_effectivePassphrase = m_profile.passphrase();
    buildUi();
    if (m_settings)
        applySettings(m_settings);
    m_latencyProbe = new LatencyProbe(this);
    m_latencyProbe->setEndpoint(m_profile.host, static_cast<quint16>(m_profile.port));
    connect(m_latencyProbe, &LatencyProbe::latencyChanged, this, &SessionTab::updateLatency);
    connect(&Theme::instance(), &Theme::changed, this, [this] { updateLatency(m_latencyMs); });

    m_logFlushTimer = new QTimer(this);
    m_logFlushTimer->setInterval(1000);
    connect(m_logFlushTimer, &QTimer::timeout, this, [this] {
        if (!m_logging)
            return;
        QString error;
        if (!m_logWriter.flush(&error)) {
            stopSessionLog();
            emit notify(QStringLiteral("会话日志刷新失败，已停止记录：%1").arg(error),
                        QString());
        }
    });

    m_reconnectTimer = new QTimer(this);
    m_reconnectTimer->setSingleShot(true);
    connect(m_reconnectTimer, &QTimer::timeout, this, [this] {
        if (m_destroying || m_userDisconnect || !m_settings || !m_settings->autoReconnect)
            return;
        ++m_reconnectAttempt;
        startWorker();
    });

    updateLatency(-1);
    updateTitle();
    updateToolbar();
}

SessionTab::~SessionTab()
{
    m_destroying = true;
    cancelReconnect();
    stopSessionLog();
    if (m_latencyProbe) {
        m_latencyProbe->stop();
        m_latencyProbe = nullptr;
    }
    if (m_filePanel) {
        m_filePanel->shutdown();
        delete m_filePanel;
        m_filePanel = nullptr;
    }
    cleanupWorker();
}

void SessionTab::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Toolbar ---------------------------------------------------------------
    auto *toolbar = new QWidget;
    toolbar->setFixedHeight(42);
    auto *toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(14, 0, 10, 0);
    toolbarLayout->setSpacing(8);

    m_statusDot = new QLabel;
    m_statusDot->setFixedSize(8, 8);
    toolbarLayout->addWidget(m_statusDot);

    m_stateLabel = new QLabel(QStringLiteral("准备连接"));
    m_stateLabel->setFont(Theme::instance().uiFont(9, QFont::DemiBold));
    toolbarLayout->addWidget(m_stateLabel);

    m_targetLabel = new QLabel(m_profile.subtitle());
    m_targetLabel->setFont(Theme::instance().uiFont(8.5));
    m_targetLabel->setProperty("role", QStringLiteral("muted"));
    m_targetLabel->setToolTip(QStringLiteral("%1\n用户：%2\n端口：%3")
                                  .arg(m_profile.host, m_profile.username)
                                  .arg(m_profile.port));
    toolbarLayout->addWidget(m_targetLabel);

    m_latencyChip = new QWidget;
    m_latencyChip->setObjectName(QStringLiteral("latencyChip"));
    m_latencyChip->setAttribute(Qt::WA_StyledBackground, true);
    m_latencyChip->setFixedHeight(22);
    m_latencyChip->setVisible(false);
    auto *latencyLayout = new QHBoxLayout(m_latencyChip);
    latencyLayout->setContentsMargins(8, 0, 8, 0);
    latencyLayout->setSpacing(5);
    m_latencyIcon = new QLabel;
    m_latencyIcon->setFixedSize(14, 14);
    latencyLayout->addWidget(m_latencyIcon, 0, Qt::AlignVCenter);
    m_latencyText = new QLabel(QStringLiteral("—"));
    m_latencyText->setFont(Theme::instance().uiFont(8.3, QFont::DemiBold));
    latencyLayout->addWidget(m_latencyText, 0, Qt::AlignVCenter);
    m_latencyChip->setToolTip(QStringLiteral("到 SSH 主机的网络往返延迟（TCP 探测）"));
    toolbarLayout->addWidget(m_latencyChip, 0, Qt::AlignVCenter);

    toolbarLayout->addStretch();

    m_securityButton = new MIconButton(QStringLiteral("shield"), QStringLiteral("主机密钥"), toolbar);
    m_securityButton->setButtonSize(30);
    m_securityButton->setActive(true);
    m_securityButton->hide();
    connect(m_securityButton, &QAbstractButton::clicked, this, [this] {
        if (!m_connectedFingerprint.isEmpty()) {
            Dialogs::message(this, QStringLiteral("主机密钥已验证"),
                             QStringLiteral("类型：%1\n指纹：%2\n\n该指纹已与本地记录匹配，本次会话免受中间人攻击。")
                                 .arg(m_connectedKeyType, m_connectedFingerprint),
                             QStringLiteral("关闭"));
        }
    });
    toolbarLayout->addWidget(m_securityButton);

    auto *separator = new QFrame;
    separator->setFixedSize(1, 18);
    separator->setStyleSheet(
        QStringLiteral("background:%1;").arg(Theme::instance().palette().border.name()));
    toolbarLayout->addWidget(separator);

    m_sftpButton = new MIconButton(QStringLiteral("folder-open"), QStringLiteral("文件面板 (Ctrl+Shift+F)"),
                                   toolbar);
    m_sftpButton->setButtonSize(30);
    connect(m_sftpButton, &QAbstractButton::clicked, this, &SessionTab::toggleFilePanel);
    toolbarLayout->addWidget(m_sftpButton);

    m_popoutButton = new MIconButton(QStringLiteral("external"), QStringLiteral("弹出为独立窗口"), toolbar);
    m_popoutButton->setButtonSize(30);
    connect(m_popoutButton, &QAbstractButton::clicked, this, [this] {
        if (m_detached)
            emit dockRequested();
        else
            emit popOutRequested();
    });
    toolbarLayout->addWidget(m_popoutButton);

    m_logButton = new MIconButton(QStringLiteral("file-text"), QStringLiteral("记录会话日志"), toolbar);
    m_logButton->setButtonSize(30);
    connect(m_logButton, &QAbstractButton::clicked, this, &SessionTab::toggleSessionLog);
    toolbarLayout->addWidget(m_logButton);

    m_reconnectButton = new MIconButton(QStringLiteral("refresh"), QStringLiteral("重新连接"), toolbar);
    m_reconnectButton->setButtonSize(30);
    connect(m_reconnectButton, &QAbstractButton::clicked, this, [this] {
        if (m_state == SshState::Connecting || m_state == SshState::Authenticating)
            return;
        if (m_state == SshState::Connected)
            startWorker();
        else
            start();
    });
    toolbarLayout->addWidget(m_reconnectButton);

    m_disconnectButton = new MIconButton(QStringLiteral("power"), QStringLiteral("断开连接"), toolbar);
    m_disconnectButton->setButtonSize(30);
    connect(m_disconnectButton, &QAbstractButton::clicked, this, &SessionTab::disconnectSession);
    toolbarLayout->addWidget(m_disconnectButton);
    root->addWidget(toolbar);

    auto *hairline = new QFrame;
    hairline->setObjectName(QStringLiteral("hairline"));
    hairline->setFixedHeight(1);
    root->addWidget(hairline);

    // Terminal search bar ---------------------------------------------------
    m_searchBar = new QWidget;
    m_searchBar->setObjectName(QStringLiteral("terminalSearchBar"));
    auto *searchLayout = new QHBoxLayout(m_searchBar);
    searchLayout->setContentsMargins(14, 5, 14, 5);
    searchLayout->setSpacing(6);
    m_searchField = new MTextField(QStringLiteral("查找"), QStringLiteral("search"));
    m_searchField->setPlaceholder(QStringLiteral("输入要查找的文本，Enter 查找下一个"));
    m_searchField->setMinimumWidth(260);
    searchLayout->addWidget(m_searchField, 1);
    m_searchStatus = new QLabel(QStringLiteral("0 / 0"));
    m_searchStatus->setFont(Theme::instance().uiFont(8.5, QFont::DemiBold));
    m_searchStatus->setProperty("role", QStringLiteral("muted"));
    m_searchStatus->setMinimumWidth(64);
    m_searchStatus->setAlignment(Qt::AlignCenter);
    searchLayout->addWidget(m_searchStatus);
    m_searchPrevious = new MIconButton(QStringLiteral("chevron-up"), QStringLiteral("上一个匹配"),
                                       m_searchBar);
    m_searchPrevious->setButtonSize(28);
    m_searchPrevious->setEnabled(false);
    searchLayout->addWidget(m_searchPrevious);
    m_searchNext = new MIconButton(QStringLiteral("chevron-down"), QStringLiteral("下一个匹配"),
                                   m_searchBar);
    m_searchNext->setButtonSize(28);
    m_searchNext->setEnabled(false);
    searchLayout->addWidget(m_searchNext);
    m_searchClose = new MIconButton(QStringLiteral("close"), QStringLiteral("关闭查找"), m_searchBar);
    m_searchClose->setButtonSize(28);
    searchLayout->addWidget(m_searchClose);
    m_searchBar->hide();
    root->addWidget(m_searchBar);

    // Stack -----------------------------------------------------------------
    m_stack = new QStackedWidget;

    m_connectingPage = new QWidget;
    auto *connectingLayout = new QVBoxLayout(m_connectingPage);
    connectingLayout->setContentsMargins(32, 32, 32, 32);
    connectingLayout->addStretch();
    m_connectingSpinner = new MSpinner;
    connectingLayout->addWidget(m_connectingSpinner, 0, Qt::AlignHCenter);
    m_connectingLabel = new QLabel(QStringLiteral("正在建立安全连接"));
    m_connectingLabel->setFont(Theme::instance().displayFont(15, QFont::DemiBold));
    m_connectingLabel->setAlignment(Qt::AlignCenter);
    connectingLayout->addWidget(m_connectingLabel);
    m_connectingDetail = new QLabel(m_profile.subtitle());
    m_connectingDetail->setProperty("role", QStringLiteral("muted"));
    m_connectingDetail->setFont(Theme::instance().uiFont(9.5));
    m_connectingDetail->setAlignment(Qt::AlignCenter);
    m_connectingDetail->setWordWrap(true);
    connectingLayout->addWidget(m_connectingDetail);
    connectingLayout->addStretch();
    m_stack->addWidget(m_connectingPage);

    m_terminalPage = new QWidget;
    auto *terminalLayout = new QVBoxLayout(m_terminalPage);
    terminalLayout->setContentsMargins(10, 8, 10, 10);
    terminalLayout->setSpacing(0);
    m_terminal = new term::TerminalWidget;
    terminalLayout->addWidget(m_terminal, 1);
    m_stack->addWidget(m_terminalPage);

    m_errorPage = new QWidget;
    auto *errorLayout = new QVBoxLayout(m_errorPage);
    errorLayout->setContentsMargins(32, 32, 32, 32);
    errorLayout->addStretch();
    auto *errorIcon = new QLabel;
    errorIcon->setPixmap(Icons::pixmap(QStringLiteral("alert"), Theme::instance().palette().danger, 44, 2.0));
    errorIcon->setAlignment(Qt::AlignCenter);
    errorLayout->addWidget(errorIcon);
    m_errorTitle = new QLabel(QStringLiteral("连接失败"));
    m_errorTitle->setFont(Theme::instance().displayFont(16, QFont::DemiBold));
    m_errorTitle->setAlignment(Qt::AlignCenter);
    errorLayout->addWidget(m_errorTitle);
    m_errorDetail = new QLabel;
    m_errorDetail->setProperty("role", QStringLiteral("muted"));
    m_errorDetail->setFont(Theme::instance().uiFont(9.5));
    m_errorDetail->setAlignment(Qt::AlignCenter);
    m_errorDetail->setWordWrap(true);
    m_errorDetail->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_errorDetail->setMaximumWidth(560);
    errorLayout->addWidget(m_errorDetail, 0, Qt::AlignHCenter);
    auto *retryButton = new MButton(QStringLiteral("重试"), MButton::Variant::Filled);
    retryButton->setIconName(QStringLiteral("refresh"));
    connect(retryButton, &QAbstractButton::clicked, this, &SessionTab::start);
    errorLayout->addWidget(retryButton, 0, Qt::AlignHCenter);
    errorLayout->addStretch();
    m_stack->addWidget(m_errorPage);

    m_splitter = new QSplitter(Qt::Horizontal);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(1);
    m_splitter->addWidget(m_stack);
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 0);
    root->addWidget(m_splitter, 1);

    connect(m_terminal, &term::TerminalWidget::inputData, this, [this](const QByteArray &data) {
        if (m_worker)
            m_worker->enqueueWrite(data);
    });
    connect(m_terminal, &term::TerminalWidget::sizeChanged, this, [this](int cols, int rows) {
        if (m_worker)
            m_worker->requestResize(cols, rows);
    });
    connect(m_terminal, &term::TerminalWidget::responseData, this, [this](const QByteArray &data) {
        if (m_worker)
            m_worker->enqueueWrite(data);
    });
    connect(m_terminal, &term::TerminalWidget::titleChanged, this, [this](const QString &title) {
        m_oscTitle = cleanTitle(title);
        updateTitle();
    });
    connect(m_terminal, &term::TerminalWidget::bell, this, [this] {
        if (!window()->isActiveWindow())
            QApplication::alert(window(), 1500);
    });
    connect(m_terminal, &term::TerminalWidget::fontSizeChangeRequested, this, [this](int size) {
        m_terminal->setFontSize(size);
        emit termFontSizeChanged(size);
    });
    connect(m_terminal, &term::TerminalWidget::searchRequested, this,
            [this] { setSearchVisible(true); });
    connect(m_terminal, &term::TerminalWidget::searchResultsChanged, this,
            &SessionTab::updateSearchStatus);
    connect(m_searchField, &MTextField::textChanged, this, [this](const QString &text) {
        m_terminal->setSearchQuery(text, false);
    });
    connect(m_searchField, &MTextField::returnPressed, this,
            [this] { m_terminal->findNextSearchResult(false); });
    connect(m_searchPrevious, &QAbstractButton::clicked, this,
            [this] { m_terminal->findNextSearchResult(true); });
    connect(m_searchNext, &QAbstractButton::clicked, this,
            [this] { m_terminal->findNextSearchResult(false); });
    connect(m_searchClose, &QAbstractButton::clicked, this, [this] { setSearchVisible(false); });
    auto *findShortcut = new QShortcut(QKeySequence::Find, this);
    findShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(findShortcut, &QShortcut::activated, this, [this] { setSearchVisible(true); });
    auto *escapeSearchShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), m_searchBar);
    escapeSearchShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escapeSearchShortcut, &QShortcut::activated, this, [this] { setSearchVisible(false); });
    connect(&Theme::instance(), &Theme::changed, this, [this] {
        setState(m_state, m_stateDetail);
        update();
    });

    setPage(Page::Connecting);
    setConnectingText(QStringLiteral("准备连接 %1").arg(m_profile.subtitle()));
    setState(SshState::Idle, QStringLiteral("准备连接"));
}

void SessionTab::applySettings(AppSettings *settings)
{
    m_settings = settings;
    if (!m_settings)
        return;
    if (m_terminal) {
        m_terminal->setFontFamily(m_settings->terminalFontFamily);
        m_terminal->setFontSize(m_settings->terminalFontSize);
        m_terminal->setScrollbackLimit(m_settings->scrollbackLines);
        m_terminal->setCopyOnSelect(m_settings->copyOnSelect);
    }
    if (m_filePanel)
        m_filePanel->setSettings(m_settings);
}

void SessionTab::setDetached(bool detached)
{
    if (m_detached == detached)
        return;
    m_detached = detached;
    if (m_popoutButton) {
        m_popoutButton->setIconName(detached ? QStringLiteral("dock") : QStringLiteral("external"));
        m_popoutButton->setToolTip(detached ? QStringLiteral("返回主窗口")
                                            : QStringLiteral("弹出为独立窗口"));
    }
}

void SessionTab::start()
{
    if (m_destroying)
        return;
    if (m_state == SshState::Connecting || m_state == SshState::Authenticating
        || m_state == SshState::Connected) {
        return;
    }

    cancelReconnect();
    m_reconnectAttempt = 0;
    m_userDisconnect = false;
    m_authFailure = false;
    m_cancelledInteractive = false;

    if (m_profile.auth == AuthType::Password && m_effectivePassword.isEmpty()) {
        if (!promptForSecret(false, QString(), QStringList())) {
            showErrorPage(QStringLiteral("需要密码"),
                          QStringLiteral("连接已取消：未提供登录密码。"));
            return;
        }
    }
    startWorker();
}

SshConfig SessionTab::buildConfig() const
{
    SshConfig config;
    config.host = m_profile.host;
    config.port = m_profile.port;
    config.username = m_profile.username;
    config.auth = m_profile.auth;
    config.password = m_effectivePassword;
    config.privateKeyPath = m_profile.privateKeyPath;
    config.passphrase = m_effectivePassphrase;
    config.terminalType = QStringLiteral("xterm-256color");
    config.keepAliveSeconds = m_profile.keepAliveSeconds >= 0
                                  ? m_profile.keepAliveSeconds
                                  : (m_settings ? m_settings->keepAliveSeconds : 60);
    if (m_terminal) {
        config.cols = m_terminal->screen().columns();
        config.rows = m_terminal->screen().rows();
    }
    return config;
}

void SessionTab::startWorker()
{
    if (m_destroying)
        return;
    cancelReconnect();
    m_authFailure = false;
    m_cancelledInteractive = false;
    if (m_filePanel && m_filePanel->isVisible())
        closeFilePanelSession();
    cleanupWorker();
    m_workerThread = new QThread;
    m_worker = new SshWorker;

    const QString storedFingerprint = m_hostKeys ? m_hostKeys->fingerprintFor(m_profile.host, m_profile.port)
                                                 : QString();
    const QString expectedFingerprint = !m_sessionFingerprint.isEmpty() ? m_sessionFingerprint
                                                                       : storedFingerprint;

    connect(m_worker, &SshWorker::stateChanged, this,
            [this](SshState state, const QString &detail) {
                if (m_destroying)
                    return;
                if (state == SshState::Connecting || state == SshState::Authenticating) {
                    setPage(Page::Connecting);
                    const QString message =
                        m_reconnectAttempt > 0
                            ? QStringLiteral("%1（自动重连 %2/%3）")
                                  .arg(detail)
                                  .arg(m_reconnectAttempt)
                                  .arg(m_settings ? m_settings->maxReconnectAttempts : 0)
                            : detail;
                    setConnectingText(message);
                    setState(state, message);
                } else if (state == SshState::Connected) {
                    m_everConnected = true;
                    m_reconnectAttempt = 0;
                    m_authFailure = false;
                    setPage(Page::Terminal);
                    m_terminal->setFocus(Qt::OtherFocusReason);
                    setState(state, detail);
                    if (m_settings && m_settings->autoSessionLog && !m_logging)
                        startSessionLog(true);
                    if (m_settings && m_settings->autoOpenFilePanel)
                        setFilePanelVisible(true);
                } else if (state == SshState::Failed) {
                    setState(state, detail);
                    if (!m_everConnected) {
                        showErrorPage(QStringLiteral("连接失败"), detail);
                    }
                    if (!m_authFailure)
                        scheduleReconnect(detail);
                } else if (state == SshState::Disconnecting) {
                    setState(state, detail);
                } else if (state == SshState::Disconnected) {
                    setState(state, detail);
                    closeFilePanelSession();
                    if (m_userDisconnect || m_destroying) {
                        stopSessionLog();
                    } else if (m_authFailure) {
                        stopSessionLog();
                        if (!m_everConnected)
                            showErrorPage(QStringLiteral("认证失败"), detail);
                    } else if (!scheduleReconnect(detail)) {
                        stopSessionLog();
                    }
                    if (m_everConnected && !m_authFailure) {
                        m_terminal->setFocus(Qt::OtherFocusReason);
                        emit notify(QStringLiteral("连接已断开：%1").arg(detail), QString());
                    } else if (!m_authFailure && !m_reconnectTimer->isActive()) {
                        showErrorPage(QStringLiteral("连接已断开"), detail);
                    }
                }
            });

    connect(m_worker, &SshWorker::hostKeyPrompt, this,
            [this](const QString &keyType, const QString &fingerprint, const QString &expectedKey) {
                handleHostKeyPrompt(keyType, fingerprint, expectedKey);
            });
    connect(m_worker, &SshWorker::keyboardInteractivePrompt, this,
            [this](const QString &name, const QString &instruction, const QStringList &prompts,
                   const QByteArray &echoMasks, const QStringList &prefills) {
                handleKeyboardInteractivePrompt(name, instruction, prompts, echoMasks, prefills);
            });
    connect(m_worker, &SshWorker::connected, this,
            [this](const QString &keyType, const QString &fingerprint) {
                m_connectedKeyType = keyType;
                m_connectedFingerprint = fingerprint;
                m_sessionFingerprint = fingerprint;
                m_securityButton->setVisible(true);
                m_securityButton->setToolTip(
                    QStringLiteral("%1\n%2").arg(keyType, fingerprint));
            });
    connect(m_worker, &SshWorker::dataReceived, this, [this](const QByteArray &data) {
        if (m_destroying)
            return;
        if (m_stack->currentWidget() != m_terminalPage)
            setPage(Page::Terminal);
        appendSessionLog(data);
        m_terminal->feed(data);
    });
    connect(m_worker, &SshWorker::authenticationFailed, this,
            [this](const QStringList &methods, const QString &message) {
                handleAuthenticationFailed(methods, message);
            });
    connect(m_worker, &SshWorker::errorOccurred, this, [this](const QString &message) {
        if (m_destroying)
            return;
        if (!m_everConnected)
            showErrorPage(QStringLiteral("连接失败"), message);
        else
            emit notify(message, QString());
    });
    connect(m_worker, &SshWorker::finished, m_workerThread, &QThread::quit);

    m_worker->moveToThread(m_workerThread);
    m_workerThread->start();

    if (m_sessions && m_sessions->find(m_profile.id)) {
        m_profile.lastUsedAt = QDateTime::currentDateTimeUtc();
        m_sessions->upsert(m_profile);
        m_sessions->save();
        emit sessionProfileChanged(m_profile);
    }

    setPage(Page::Connecting);
    setConnectingText(QStringLiteral("正在连接 %1:%2").arg(m_profile.host).arg(m_profile.port));
    setState(SshState::Connecting, QStringLiteral("正在连接 %1:%2").arg(m_profile.host).arg(m_profile.port));
    m_securityButton->setVisible(false);
    m_connectedFingerprint.clear();
    m_connectedKeyType.clear();
    if (!m_everConnected)
        m_terminal->resetScreen();
    m_oscTitle.clear();
    updateTitle();

    const SshConfig config = buildConfig();
    QMetaObject::invokeMethod(
        m_worker,
        [worker = m_worker, config, expectedFingerprint] { worker->start(config, expectedFingerprint); },
        Qt::QueuedConnection);
}

void SessionTab::cleanupWorker()
{
    SshWorker *worker = m_worker;
    QThread *thread = m_workerThread;
    m_worker = nullptr;
    m_workerThread = nullptr;

    if (worker) {
        worker->requestStop();
        worker->respondHostKey(false);
        worker->respondKeyboardInteractive(false, {});
    }

    if (thread) {
        thread->quit();
        if (!thread->wait(12000)) {
            // Never destroy a running QThread.  Detach the objects and let the
            // worker finish naturally; they self-delete afterwards.
            if (worker)
                worker->setParent(nullptr);
            thread->setParent(nullptr);
            if (worker) {
                QObject::connect(thread, &QThread::finished, worker,
                                 [worker] { worker->deleteLater(); });
            }
            QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
            return;
        }
    }

    delete worker;
    delete thread;
}

void SessionTab::setPage(Page page)
{
    if (!m_stack)
        return;
    switch (page) {
    case Page::Connecting:
        m_stack->setCurrentWidget(m_connectingPage);
        m_connectingSpinner->start();
        break;
    case Page::Terminal:
        m_stack->setCurrentWidget(m_terminalPage);
        m_connectingSpinner->stop();
        break;
    case Page::Error:
        m_stack->setCurrentWidget(m_errorPage);
        m_connectingSpinner->stop();
        break;
    }
}

void SessionTab::setConnectingText(const QString &message)
{
    if (m_connectingDetail)
        m_connectingDetail->setText(message);
}

void SessionTab::showErrorPage(const QString &title, const QString &detail)
{
    if (m_destroying)
        return;
    m_errorTitle->setText(title);
    m_errorDetail->setText(detail);
    setPage(Page::Error);
}

void SessionTab::disconnectSession()
{
    if (!m_worker)
        return;
    m_userDisconnect = true;
    cancelReconnect();
    stopSessionLog();
    m_worker->requestStop();
    setState(SshState::Disconnecting, QStringLiteral("正在断开连接"));
}

void SessionTab::focusTerminal()
{
    if (m_stack && m_stack->currentWidget() == m_terminalPage && m_terminal)
        m_terminal->setFocus(Qt::OtherFocusReason);
}

QString SessionTab::displayTitle() const
{
    if (!m_oscTitle.isEmpty())
        return m_oscTitle;
    return m_profile.displayName();
}

void SessionTab::updateTitle()
{
    emit titleChanged(displayTitle());
}

void SessionTab::updateStatusDot(const QColor &color)
{
    if (!m_statusDot)
        return;
    m_statusDot->setStyleSheet(
        QStringLiteral("background:%1;border-radius:4px;").arg(color.name()));
}

void SessionTab::setState(SshState state, const QString &detail)
{
    m_state = state;
    m_stateDetail = detail;
    if (m_latencyProbe) {
        if (state == SshState::Connected) {
            m_latencyProbe->start();
        } else {
            m_latencyProbe->stop();
            if (m_latencyMs >= 0)
                updateLatency(-1);
        }
    }
    if (m_stateLabel)
        m_stateLabel->setText(sshStateLabel(state));
    if (m_stateLabel)
        m_stateLabel->setToolTip(detail);

    const Palette &palette = Theme::instance().palette();
    QColor dot = palette.textFaint;
    switch (state) {
    case SshState::Connected:
        dot = palette.success;
        break;
    case SshState::Connecting:
    case SshState::Authenticating:
    case SshState::Disconnecting:
        dot = palette.warning;
        break;
    case SshState::Failed:
        dot = palette.danger;
        break;
    default:
        dot = palette.textFaint;
        break;
    }
    updateStatusDot(dot);
    updateToolbar();
    emit stateChanged(state, detail);
}

void SessionTab::updateToolbar()
{
    if (!m_sftpButton)
        return;
    const bool connected = m_state == SshState::Connected;
    const bool busy = m_state == SshState::Connecting || m_state == SshState::Authenticating
                      || m_state == SshState::Disconnecting;
    m_sftpButton->setEnabled(connected);
    if (m_logButton) {
        m_logButton->setEnabled(connected || m_logging);
        m_logButton->setActive(m_logging);
    }
    m_reconnectButton->setEnabled(!busy);
    m_disconnectButton->setEnabled(connected || busy);
    m_sftpButton->setActive(isFilePanelVisible());
    if (m_latencyChip)
        m_latencyChip->setVisible(connected);
}

void SessionTab::updateLatency(int milliseconds)
{
    m_latencyMs = milliseconds;
    if (!m_latencyChip || !m_latencyIcon || !m_latencyText)
        return;

    const Palette &palette = Theme::instance().palette();
    QColor color = palette.textMuted;
    QString text = QStringLiteral("—");
    QString tooltip = QStringLiteral("到 SSH 主机的网络往返延迟（TCP 探测）");
    if (milliseconds >= 0) {
        text = milliseconds == 0 ? QStringLiteral("<1 ms")
                                 : QStringLiteral("%1 ms").arg(milliseconds);
        color = milliseconds < 80 ? palette.success
                                  : (milliseconds < 200 ? palette.warning : palette.danger);
        tooltip = QStringLiteral("到 SSH 主机的网络往返延迟：%1 ms\n"
                                 "（通过 TCP 连接探测，每 5 秒更新）")
                      .arg(milliseconds);
    } else {
        tooltip += QStringLiteral("\n当前探测失败");
    }

    m_latencyText->setText(text);
    m_latencyText->setStyleSheet(QStringLiteral("color:%1;").arg(color.name()));
    m_latencyIcon->setPixmap(Icons::pixmap(QStringLiteral("speed"), color, 14,
                                           devicePixelRatioF()));
    m_latencyChip->setToolTip(tooltip);
}

void SessionTab::handleHostKeyPrompt(const QString &keyType, const QString &fingerprint,
                                    const QString &expectedFingerprint)
{
    if (m_destroying || !m_worker)
        return;

    HostKeyDialog dialog(this, m_profile.host, m_profile.port, keyType, fingerprint, expectedFingerprint);
    if (dialog.exec() != QDialog::Accepted) {
        m_worker->respondHostKey(false);
        return;
    }

    m_sessionFingerprint = fingerprint;
    if (dialog.rememberKey() && m_hostKeys) {
        m_hostKeys->trust(m_profile.host, m_profile.port, keyType, fingerprint);
        QString error;
        if (!m_hostKeys->save(&error))
            emit notify(error, QString());
    }
    if (m_worker)
        m_worker->respondHostKey(true);
}

void SessionTab::handleKeyboardInteractivePrompt(const QString &name, const QString &instruction,
                                                 const QStringList &prompts,
                                                 const QByteArray &echoMasks,
                                                 const QStringList &prefills)
{
    SshWorker *worker = m_worker;
    if (m_destroying || !worker) {
        if (worker)
            worker->respondKeyboardInteractive(false, {});
        return;
    }

    m_cancelledInteractive = false;
    KeyboardInteractiveDialog dialog(this, m_profile.subtitle(), name, instruction, prompts,
                                     echoMasks, prefills);
    if (dialog.exec() == QDialog::Accepted) {
        if (m_worker == worker)
            worker->respondKeyboardInteractive(true, dialog.answers());
    } else {
        m_cancelledInteractive = true;
        if (m_worker == worker)
            worker->respondKeyboardInteractive(false, {});
    }
}

void SessionTab::handleAuthenticationFailed(const QStringList &methods, const QString &message)
{
    if (m_destroying)
        return;
    if (m_promptingSecret)
        return;

    m_authFailure = true;
    cancelReconnect();

    if (m_cancelledInteractive) {
        m_cancelledInteractive = false;
        showErrorPage(QStringLiteral("认证已取消"), message);
        setState(SshState::Failed, message);
        return;
    }

    if (m_profile.auth == AuthType::KeyboardInteractive) {
        showErrorPage(QStringLiteral("认证失败"), message);
        setState(SshState::Failed, message);
        return;
    }

    if (m_profile.auth == AuthType::Agent) {
        showErrorPage(QStringLiteral("SSH Agent 认证失败"), message);
        setState(SshState::Failed, message);
        return;
    }

    if (!m_everConnected) {
        showErrorPage(QStringLiteral("认证失败"), message);
    }

    m_promptingSecret = true;
    const bool ok = promptForSecret(true, message, methods);
    m_promptingSecret = false;
    if (ok) {
        startWorker();
    } else {
        showErrorPage(QStringLiteral("认证失败"), message);
        setState(SshState::Failed, message);
    }
}

bool SessionTab::promptForSecret(bool retry, const QString &error, const QStringList &methods)
{
    Q_UNUSED(methods);
    const bool keyMode = m_profile.auth == AuthType::PublicKey;
    PasswordDialog dialog(this,
                          keyMode ? PasswordDialog::Mode::Passphrase : PasswordDialog::Mode::Password,
                          m_profile.subtitle(),
                          error.isEmpty() ? QString() : error,
                          m_profile.rememberPassword);
    if (dialog.exec() != QDialog::Accepted)
        return false;

    const QString secret = dialog.secret();
    if (secret.isEmpty())
        return false;
    rememberSecret(secret, dialog.remember());
    return true;
}

void SessionTab::rememberSecret(const QString &secret, bool remember)
{
    if (m_profile.auth == AuthType::PublicKey) {
        m_effectivePassphrase = secret;
        m_profile.setPassphrase(secret, remember);
    } else {
        m_effectivePassword = secret;
        m_profile.setPassword(secret, remember);
    }
    m_profile.rememberPassword = remember;
    emit sessionProfileChanged(m_profile);
}

void SessionTab::toggleFilePanel()
{
    setFilePanelVisible(!isFilePanelVisible());
}

bool SessionTab::isFilePanelVisible() const
{
    return m_filePanel && !m_filePanel->isHidden();
}

void SessionTab::setFilePanelVisible(bool visible)
{
    if (visible) {
        if (m_state != SshState::Connected) {
            emit notify(QStringLiteral("请先建立 SSH 连接"), QString());
            return;
        }
        if (!m_filePanel) {
            m_filePanel = new FilePanel;
            m_filePanel->setSettings(m_settings);
            connect(m_filePanel, &FilePanel::notify, this, &SessionTab::notify);
            connect(m_filePanel, &FilePanel::closeRequested, this, [this] {
                setFilePanelVisible(false);
            });
            m_splitter->addWidget(m_filePanel);
            m_splitter->setStretchFactor(1, 0);
            const int width = qMax(1040, this->width());
            m_splitter->setSizes({width - 470, 470});
        }
        m_filePanel->show();
        m_sftpButton->setActive(true);
        openFilePanel();
    } else {
        if (m_filePanel)
            m_filePanel->hide();
        if (m_sftpButton)
            m_sftpButton->setActive(false);
    }
}

void SessionTab::openFilePanel()
{
    if (!m_filePanel || m_state != SshState::Connected)
        return;
    if (m_connectedFingerprint.isEmpty()) {
        emit notify(QStringLiteral("主机密钥尚未确认，无法建立 SFTP 会话"), QString());
        return;
    }
    m_filePanel->openSession(buildConfig(), m_connectedFingerprint, m_filePanel->currentPath());
}

void SessionTab::closeFilePanelSession()
{
    if (!m_filePanel)
        return;
    m_filePanel->closeSession();
    m_filePanel->hide();
    m_sftpButton->setActive(false);
    updateToolbar();
}

bool SessionTab::scheduleReconnect(const QString &reason)
{
    if (m_destroying || m_userDisconnect || m_authFailure || !m_settings
        || !m_settings->autoReconnect || m_settings->maxReconnectAttempts <= 0) {
        return false;
    }
    if (m_reconnectTimer->isActive())
        return true;
    if (m_reconnectAttempt >= m_settings->maxReconnectAttempts) {
        const QString message =
            QStringLiteral("自动重连已停止：已尝试 %1 次。%2")
                .arg(m_reconnectAttempt)
                .arg(reason);
        if (m_everConnected)
            emit notify(message, QString());
        else
            showErrorPage(QStringLiteral("连接失败"), message);
        return false;
    }

    static constexpr int delays[] = {2, 4, 8, 16, 30};
    const int delaySeconds = delays[qMin(m_reconnectAttempt, 4)];
    const QString message = QStringLiteral("连接已断开，%1 秒后自动重连（%2/%3）：%4")
                                .arg(delaySeconds)
                                .arg(m_reconnectAttempt + 1)
                                .arg(m_settings->maxReconnectAttempts)
                                .arg(reason);
    setState(SshState::Failed, message);
    if (!m_everConnected)
        showErrorPage(QStringLiteral("连接中断，等待重试"), message);
    m_reconnectTimer->start(delaySeconds * 1000);
    return true;
}

void SessionTab::cancelReconnect()
{
    if (m_reconnectTimer)
        m_reconnectTimer->stop();
}

void SessionTab::resetReconnect()
{
    cancelReconnect();
    m_reconnectAttempt = 0;
    m_userDisconnect = false;
    m_authFailure = false;
    m_cancelledInteractive = false;
}

void SessionTab::startSessionLog(bool automatic)
{
    if (m_logging || m_destroying)
        return;

    QDir directory(AppPaths::logsDir());
    if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
        emit notify(QStringLiteral("无法创建会话日志目录：%1")
                        .arg(QDir::toNativeSeparators(directory.absolutePath())),
                    QString());
        return;
    }

    auto sanitize = [](QString text) {
        text.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]+")), QStringLiteral("_"));
        while (text.startsWith(QLatin1Char('_')))
            text.remove(0, 1);
        while (text.endsWith(QLatin1Char('_')))
            text.chop(1);
        return text.isEmpty() ? QStringLiteral("session") : text.left(80);
    };

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString id = m_profile.id.left(8);
    const QString fileName = QStringLiteral("%1-%2-%3-%4.log")
                                 .arg(stamp, sanitize(m_profile.host), sanitize(m_profile.username), id);
    QString error;
    if (!m_logWriter.open(directory.filePath(fileName), &error)) {
        emit notify(error, QString());
        return;
    }

    const QString header = QStringLiteral(
                               "# Nyan SSH session log\n"
                               "# Target: %1\n"
                               "# Started: %2\n"
                               "# Note: raw terminal output, including ANSI escape sequences.\n\n")
                               .arg(m_profile.subtitle(),
                                    QDateTime::currentDateTime().toString(Qt::ISODate));
    if (!m_logWriter.append(header.toUtf8(), &error) || !m_logWriter.flush(&error)) {
        m_logWriter.close();
        emit notify(error, QString());
        return;
    }
    m_logging = true;
    m_logFlushTimer->start();
    if (m_logButton) {
        m_logButton->setIconName(QStringLiteral("stop"));
        m_logButton->setToolTip(QStringLiteral("正在记录会话日志，点击停止"));
        m_logButton->setActive(true);
    }
    if (!automatic)
        emit notify(QStringLiteral("开始记录会话日志：%1")
                        .arg(QDir::toNativeSeparators(m_logWriter.path())),
                    QString());
}

void SessionTab::stopSessionLog()
{
    if (!m_logging)
        return;
    if (m_logFlushTimer)
        m_logFlushTimer->stop();
    QString error;
    m_logWriter.append(QStringLiteral("\n\n# Session closed: %1\n")
                           .arg(QDateTime::currentDateTime().toString(Qt::ISODate))
                           .toUtf8(),
                       &error);
    m_logWriter.close(&error);
    m_logging = false;
    if (!error.isEmpty())
        emit notify(QStringLiteral("关闭会话日志时出错：%1").arg(error), QString());
    if (m_logButton) {
        m_logButton->setIconName(QStringLiteral("file-text"));
        m_logButton->setToolTip(QStringLiteral("记录会话日志"));
        m_logButton->setActive(false);
    }
}

void SessionTab::toggleSessionLog()
{
    if (m_logging) {
        stopSessionLog();
        emit notify(QStringLiteral("会话日志已停止"), QString());
        return;
    }
    if (m_state != SshState::Connected) {
        emit notify(QStringLiteral("请先建立 SSH 连接"), QString());
        return;
    }
    startSessionLog(false);
}

void SessionTab::appendSessionLog(const QByteArray &data)
{
    if (!m_logging || data.isEmpty())
        return;
    QString error;
    if (!m_logWriter.append(data, &error)) {
        stopSessionLog();
        emit notify(QStringLiteral("会话日志写入失败，已停止记录：%1").arg(error), QString());
    }
}

void SessionTab::setSearchVisible(bool visible)
{
    if (!m_searchBar || !m_searchField || !m_terminal)
        return;
    if (visible) {
        m_searchBar->show();
        m_searchField->lineEdit()->setFocus(Qt::ShortcutFocusReason);
        if (!m_searchField->text().isEmpty())
            m_searchField->lineEdit()->selectAll();
    } else {
        m_searchBar->hide();
        m_searchField->setText(QString());
        m_terminal->clearSearch();
        m_terminal->setFocus(Qt::OtherFocusReason);
    }
}

void SessionTab::updateSearchStatus(int currentIndex, int total)
{
    if (!m_searchStatus)
        return;
    if (total <= 0)
        m_searchStatus->setText(QStringLiteral("0 / 0"));
    else
        m_searchStatus->setText(QStringLiteral("%1 / %2").arg(currentIndex + 1).arg(total));
    if (m_searchPrevious)
        m_searchPrevious->setEnabled(total > 0);
    if (m_searchNext)
        m_searchNext->setEnabled(total > 0);
}

} // namespace nyan::ui
