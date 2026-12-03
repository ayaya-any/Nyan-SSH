#include "ui/ImportSshConfigDialog.h"

#include "ui/Theme.h"

#include <QAbstractItemView>
#include <QBrush>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVariant>

#include <utility>

namespace nyan::ui {
namespace {

constexpr int kNameColumn = 1;
constexpr int kTableRowHeight = 38;
constexpr int kMaxProfileNameLength = 64;

QString hostAlias(const SshConfigHost &host)
{
    for (const QString &pattern : host.patterns) {
        if (pattern.isEmpty() || pattern.startsWith(QLatin1Char('!'))
            || pattern.contains(QLatin1Char('*')) || pattern.contains(QLatin1Char('?'))) {
            continue;
        }
        return pattern;
    }
    return host.hostName;
}

bool keyFileExists(const SshConfigHost &host)
{
    return !host.identityFile.isEmpty() && QFileInfo::exists(host.identityFile);
}

QString defaultSshUser()
{
#ifdef Q_OS_WIN
    return QString::fromLocal8Bit(qgetenv("USERNAME")).trimmed();
#else
    return QString::fromLocal8Bit(qgetenv("USER")).trimmed();
#endif
}

QString effectiveUser(const SshConfigHost &host)
{
    return host.user.isEmpty() ? defaultSshUser() : host.user;
}

QString authLabel(const SshConfigHost &host)
{
    if (host.identityFile.isEmpty())
        return QStringLiteral("密码");
    return keyFileExists(host) ? QStringLiteral("密钥") : QStringLiteral("密钥（缺失）");
}

QString authToolTip(const SshConfigHost &host)
{
    if (host.identityFile.isEmpty())
        return QStringLiteral("未配置 IdentityFile，将使用密码登录");
    if (!keyFileExists(host)) {
        return QStringLiteral("私钥文件不存在：%1")
            .arg(QDir::toNativeSeparators(host.identityFile));
    }
    return QStringLiteral("私钥：%1").arg(QDir::toNativeSeparators(host.identityFile));
}

QString hostNotes(const SshConfigHost &host, bool duplicate)
{
    QStringList notes;
    if (duplicate)
        notes.append(QStringLiteral("已存在"));
    if (!host.proxyJump.isEmpty())
        notes.append(QStringLiteral("ProxyJump %1").arg(host.proxyJump));
    if (!host.proxyCommand.isEmpty())
        notes.append(QStringLiteral("ProxyCommand"));
    if (!host.identityFile.isEmpty() && !keyFileExists(host))
        notes.append(QStringLiteral("私钥文件不存在"));
    if (host.keepAliveSeconds > 0)
        notes.append(QStringLiteral("保活 %1 秒").arg(host.keepAliveSeconds));
    if (!host.localForwards.isEmpty())
        notes.append(QStringLiteral("本地转发 %1 项").arg(host.localForwards.size()));
    if (!host.dynamicForwards.isEmpty())
        notes.append(QStringLiteral("动态转发 %1 项").arg(host.dynamicForwards.size()));
    return notes.join(QStringLiteral(" · "));
}

QString truncatedProfileName(const SshConfigHost &host)
{
    QString name = host.displayName();
    if (name.size() > kMaxProfileNameLength)
        name.truncate(kMaxProfileNameLength);
    return name;
}

} // namespace

ImportSshConfigDialog::ImportSshConfigDialog(QWidget *parent, const QString &configPath,
                                             const QVector<SessionProfile> &existing)
    : MDialog(QStringLiteral("导入 SSH 配置"), parent)
    , m_configPath(configPath)
    , m_existing(existing)
{
    setPreferredWidth(780);
    setSubtitle(QStringLiteral("从 OpenSSH 客户端配置中选择要添加的主机"));

    // Config file path + browse -------------------------------------------
    auto *pathRow = new QHBoxLayout;
    pathRow->setSpacing(10);
    auto *pathText = new QVBoxLayout;
    pathText->setSpacing(3);
    auto *pathCaption = new QLabel(QStringLiteral("配置文件"));
    pathCaption->setProperty("role", QStringLiteral("muted"));
    pathCaption->setFont(Theme::instance().uiFont(8.5));
    m_pathLabel = new QLabel;
    m_pathLabel->setTextFormat(Qt::PlainText);
    m_pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_pathLabel->setWordWrap(true);
    m_pathLabel->setFont(Theme::instance().uiFont(9.5));
    pathText->addWidget(pathCaption);
    pathText->addWidget(m_pathLabel);
    pathRow->addLayout(pathText, 1);

    m_browseButton = new MButton(QStringLiteral("浏览…"), MButton::Variant::Outlined);
    m_browseButton->setIconName(QStringLiteral("folder-open"));
    m_browseButton->setFixedHeight(38);
    connect(m_browseButton, &QAbstractButton::clicked, this,
            &ImportSshConfigDialog::browseForConfig);
    pathRow->addWidget(m_browseButton, 0, Qt::AlignBottom);
    contentLayout()->addLayout(pathRow);

    // Select all / none + summary -----------------------------------------
    auto *toolRow = new QHBoxLayout;
    toolRow->setSpacing(6);
    m_selectAllButton = new MButton(QStringLiteral("全选"), MButton::Variant::Text);
    m_selectAllButton->setCompact(true);
    m_selectNoneButton = new MButton(QStringLiteral("全不选"), MButton::Variant::Text);
    m_selectNoneButton->setCompact(true);
    connect(m_selectAllButton, &QAbstractButton::clicked, this, [this] { setAllChecked(true); });
    connect(m_selectNoneButton, &QAbstractButton::clicked, this, [this] { setAllChecked(false); });
    toolRow->addWidget(m_selectAllButton);
    toolRow->addWidget(m_selectNoneButton);
    toolRow->addStretch();
    m_summaryLabel = new QLabel;
    m_summaryLabel->setProperty("role", QStringLiteral("muted"));
    m_summaryLabel->setFont(Theme::instance().uiFont(9));
    toolRow->addWidget(m_summaryLabel);
    contentLayout()->addLayout(toolRow);

    // Host table -----------------------------------------------------------
    m_table = new QTableWidget;
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels({QStringLiteral("勾选"), QStringLiteral("名称"),
                                        QStringLiteral("目标"), QStringLiteral("用户"),
                                        QStringLiteral("认证"), QStringLiteral("备注")});
    m_table->verticalHeader()->setVisible(false);
    m_table->verticalHeader()->setDefaultSectionSize(kTableRowHeight);
    m_table->setAlternatingRowColors(true);
    m_table->setShowGrid(false);
    m_table->setWordWrap(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->horizontalHeader()->setHighlightSections(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
    m_table->setColumnWidth(0, 52);
    m_table->setMinimumHeight(320);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (m_updatingTable || item == nullptr || item->column() != 0)
            return;
        const int row = item->row();
        if (row < 0 || row >= static_cast<int>(m_checked.size()) || m_duplicate.value(row))
            return;
        m_checked[row] = item->checkState() == Qt::Checked;
        updateSummary();
        updateImportButton();
    });
    contentLayout()->addWidget(m_table, 1);

    // Error / warning text -------------------------------------------------
    m_errorLabel = new QLabel;
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_errorLabel->setFont(Theme::instance().uiFont(9));
    m_errorLabel->setStyleSheet(
        QStringLiteral("color:%1;").arg(Theme::instance().palette().danger.name()));
    m_errorLabel->hide();
    contentLayout()->addWidget(m_errorLabel);

    // Footer ---------------------------------------------------------------
    auto *cancel = new MButton(QStringLiteral("取消"), MButton::Variant::Outlined);
    connect(cancel, &QAbstractButton::clicked, this, &QDialog::reject);
    addFooterButton(cancel);

    m_importButton = new MButton(QStringLiteral("导入 0 个主机"), MButton::Variant::Filled);
    m_importButton->setIconName(QStringLiteral("download"));
    connect(m_importButton, &QAbstractButton::clicked, this, [this] {
        if (checkedCount() > 0)
            accept();
    });
    addFooterButton(m_importButton);

    reload();
    if (m_importButton->isEnabled())
        m_importButton->setFocus();
    else
        m_browseButton->setFocus();
}

QVector<SessionProfile> ImportSshConfigDialog::profilesToImport() const
{
    QVector<SessionProfile> profiles;
    for (int index = 0; index < static_cast<int>(m_hosts.size()); ++index) {
        if (!m_checked.value(index) || m_duplicate.value(index))
            continue;
        profiles.append(profileFor(m_hosts.at(index)));
    }
    return profiles;
}

void ImportSshConfigDialog::reload()
{
    m_hosts.clear();
    m_duplicate.clear();
    m_checked.clear();
    m_parseError.clear();
    m_parseFailed = false;

    const QString requested = m_configPath.trimmed();
    if (requested.isEmpty()) {
        m_parseError = QStringLiteral("尚未选择 SSH 配置文件，请点击“浏览…”选择");
        m_parseFailed = true;
    } else {
        m_hosts = SshConfigFile::parse(requested, &m_parseError);
        // Only a parse that produced nothing at all disables the dialog; a
        // recoverable warning (e.g. an ignored Include) still allows importing
        // the hosts that were parsed successfully.
        m_parseFailed = !m_parseError.isEmpty() && m_hosts.isEmpty();
    }

    for (const SshConfigHost &host : std::as_const(m_hosts)) {
        const bool duplicate = isDuplicate(host);
        m_duplicate.append(duplicate);
        m_checked.append(!duplicate);
    }

    m_pathLabel->setText(requested.isEmpty()
                             ? QStringLiteral("未选择")
                             : QDir::toNativeSeparators(QFileInfo(requested).absoluteFilePath()));
    m_pathLabel->setToolTip(m_pathLabel->text());

    if (m_parseError.isEmpty()) {
        m_errorLabel->hide();
    } else {
        m_errorLabel->setText(m_parseError);
        m_errorLabel->show();
    }

    rebuildTable();
    updateSummary();
    updateImportButton();
}

void ImportSshConfigDialog::rebuildTable()
{
    m_updatingTable = true;
    m_table->clearContents();
    const int rowCount = static_cast<int>(m_hosts.size());
    m_table->setRowCount(rowCount);

    const Palette &palette = Theme::instance().palette();
    const QFont titleFont = Theme::instance().uiFont(9.5, QFont::Medium);
    const QFont bodyFont = Theme::instance().uiFont(9.5);

    for (int row = 0; row < rowCount; ++row) {
        const SshConfigHost &host = m_hosts.at(row);
        const bool duplicate = m_duplicate.value(row);

        auto *checkItem = new QTableWidgetItem;
        checkItem->setTextAlignment(Qt::AlignCenter);
        if (duplicate) {
            // Existing hosts cannot be selected or checked.
            checkItem->setFlags(Qt::ItemIsEnabled);
            checkItem->setData(Qt::CheckStateRole, QVariant());
            checkItem->setToolTip(QStringLiteral("会话列表中已存在相同的主机"));
        } else {
            checkItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable
                                | Qt::ItemIsUserCheckable);
            checkItem->setCheckState(m_checked.value(row) ? Qt::Checked : Qt::Unchecked);
        }
        m_table->setItem(row, 0, checkItem);

        auto *nameItem = new QTableWidgetItem(hostAlias(host));
        nameItem->setFont(titleFont);
        nameItem->setToolTip(QStringLiteral("%1\n%2:%3")
                                 .arg(host.displayName(),
                                      QDir::toNativeSeparators(host.source))
                                 .arg(host.lineNumber));
        m_table->setItem(row, kNameColumn, nameItem);

        auto *targetItem = new QTableWidgetItem(
            QStringLiteral("%1:%2").arg(host.hostName).arg(host.port));
        targetItem->setFont(bodyFont);
        targetItem->setToolTip(QStringLiteral("目标主机与端口"));
        m_table->setItem(row, 2, targetItem);

        const QString user = effectiveUser(host);
        auto *userItem = new QTableWidgetItem(
            host.user.isEmpty() && !user.isEmpty()
                ? QStringLiteral("%1（本机默认）").arg(user)
                : (user.isEmpty() ? QStringLiteral("未指定") : user));
        userItem->setFont(bodyFont);
        userItem->setToolTip(host.user.isEmpty()
                                 ? QStringLiteral("配置中未指定 User，导入时使用当前 Windows 用户名")
                                 : QStringLiteral("登录用户：%1").arg(host.user));
        m_table->setItem(row, 3, userItem);

        auto *authItem = new QTableWidgetItem(authLabel(host));
        authItem->setFont(bodyFont);
        authItem->setToolTip(authToolTip(host));
        m_table->setItem(row, 4, authItem);

        auto *noteItem = new QTableWidgetItem(hostNotes(host, duplicate));
        noteItem->setFont(bodyFont);
        m_table->setItem(row, 5, noteItem);

        if (duplicate) {
            for (int column = 0; column < m_table->columnCount(); ++column) {
                QTableWidgetItem *item = m_table->item(row, column);
                if (item == nullptr)
                    continue;
                item->setForeground(QBrush(palette.textMuted));
                item->setToolTip(QStringLiteral("会话列表中已存在相同的主机、端口与用户名，"
                                                "不会重复导入"));
            }
            noteItem->setForeground(QBrush(palette.warning));
        }
    }

    m_updatingTable = false;
}

void ImportSshConfigDialog::setAllChecked(bool checked)
{
    if (m_parseFailed)
        return;
    for (int index = 0; index < static_cast<int>(m_checked.size()); ++index) {
        if (!m_duplicate.value(index))
            m_checked[index] = checked;
    }

    m_updatingTable = true;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        QTableWidgetItem *item = m_table->item(row, 0);
        if (item == nullptr || m_duplicate.value(row))
            continue;
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    }
    m_updatingTable = false;

    updateSummary();
    updateImportButton();
}

void ImportSshConfigDialog::updateSummary()
{
    int duplicateCount = 0;
    for (const bool duplicate : std::as_const(m_duplicate)) {
        if (duplicate)
            ++duplicateCount;
    }

    QString summary;
    if (m_parseFailed) {
        summary = QStringLiteral("解析失败，无法导入");
    } else if (m_hosts.isEmpty()) {
        summary = QStringLiteral("未找到可导入的主机");
    } else {
        summary = QStringLiteral("共 %1 个主机").arg(m_hosts.size());
        if (duplicateCount > 0)
            summary += QStringLiteral("，%1 个已存在").arg(duplicateCount);
        summary += QStringLiteral("，已选择 %1 个").arg(checkedCount());
    }
    m_summaryLabel->setText(summary);

    const bool interactive = !m_parseFailed && !m_hosts.isEmpty();
    m_selectAllButton->setEnabled(interactive);
    m_selectNoneButton->setEnabled(interactive);
}

void ImportSshConfigDialog::updateImportButton()
{
    const int count = checkedCount();
    m_importButton->setText(QStringLiteral("导入 %1 个主机").arg(count));
    m_importButton->setEnabled(count > 0 && !m_parseFailed);
}

void ImportSshConfigDialog::browseForConfig()
{
    const QString current = m_configPath.trimmed();
    QString start = QDir::homePath() + QStringLiteral("/.ssh");
    if (!current.isEmpty())
        start = QFileInfo(current).absolutePath();

    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择 OpenSSH 配置文件"), start,
        QStringLiteral("SSH 配置文件 (*);;所有文件 (*)"));
    if (path.isEmpty())
        return;
    m_configPath = path;
    reload();
}

int ImportSshConfigDialog::checkedCount() const
{
    int count = 0;
    for (int index = 0; index < static_cast<int>(m_checked.size()); ++index) {
        if (m_checked.value(index) && !m_duplicate.value(index))
            ++count;
    }
    return count;
}

bool ImportSshConfigDialog::isDuplicate(const SshConfigHost &host) const
{
    for (const SessionProfile &profile : m_existing) {
        if (profile.port != host.port)
            continue;
        if (profile.host.compare(host.hostName, Qt::CaseInsensitive) != 0)
            continue;
        if (profile.username != effectiveUser(host))
            continue;
        return true;
    }
    return false;
}

SessionProfile ImportSshConfigDialog::profileFor(const SshConfigHost &host) const
{
    SessionProfile profile;
    profile.name = truncatedProfileName(host);
    profile.host = host.hostName;
    profile.port = host.port;
    profile.username = effectiveUser(host);
    profile.privateKeyPath = host.identityFile; // Already "~" expanded by the parser.
    profile.auth = host.identityFile.isEmpty() ? AuthType::Password : AuthType::PublicKey;
    profile.color = SessionProfile::defaultColorFor(host.hostName + host.user);
    profile.rememberPassword = false;
    if (host.keepAliveSeconds > 0)
        profile.keepAliveSeconds = host.keepAliveSeconds;
    QStringList noteParts{QStringLiteral("导入自 ~/.ssh/config")};
    if (!host.proxyJump.isEmpty())
        noteParts.append(QStringLiteral("ProxyJump: %1（尚未支持）").arg(host.proxyJump));
    if (!host.proxyCommand.isEmpty())
        noteParts.append(QStringLiteral("ProxyCommand（尚未支持）"));
    if (host.keepAliveSeconds > 0)
        noteParts.append(QStringLiteral("ServerAliveInterval: %1 秒").arg(host.keepAliveSeconds));
    profile.note = noteParts.join(QLatin1Char('\n'));
    return profile;
}

} // namespace nyan::ui
