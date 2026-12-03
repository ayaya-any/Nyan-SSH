#include "ui/Sidebar.h"

#include "ui/Icons.h"
#include "ui/MaterialWidgets.h"
#include "ui/Theme.h"

#include <QContextMenuEvent>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QSet>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <utility>

namespace nyan::ui {
namespace {

class SessionAvatar : public QWidget {
public:
    SessionAvatar(const QColor &color, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_color(color)
    {
        setFixedSize(38, 38);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor background = m_color;
        background.setAlpha(36);
        painter.setPen(QPen(QColor(m_color.red(), m_color.green(), m_color.blue(), 85), 1));
        painter.setBrush(background);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 11, 11);
        const QPixmap iconPixmap = Icons::pixmap(QStringLiteral("server"), m_color, 20, 2.0);
        painter.drawPixmap(QRect(9, 9, 20, 20), iconPixmap);
    }

private:
    QColor m_color;
};

QString sessionDisplaySignature(const SessionProfile &profile)
{
    return QStringLiteral("%1|%2|%3|%4|%5|%6")
        .arg(profile.displayName(), profile.subtitle(),
             profile.color.isEmpty() ? SessionProfile::defaultColorFor(profile.id) : profile.color,
             profile.auth == AuthType::PublicKey ? QStringLiteral("key") : QStringLiteral("password"),
             profile.autoLogin ? QStringLiteral("auto") : QStringLiteral("manual"),
             profile.isUsableForAutoLogin() ? QStringLiteral("usable") : QStringLiteral("incomplete"));
}

bool profileNewer(const SessionProfile &a, const SessionProfile &b)
{
    const QDateTime at = a.lastUsedAt.isValid() ? a.lastUsedAt : a.createdAt;
    const QDateTime bt = b.lastUsedAt.isValid() ? b.lastUsedAt : b.createdAt;
    if (at == bt)
        return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
    return at > bt;
}

quint64 profilesFingerprint(const QVector<SessionProfile> &profiles)
{
    quint64 hash = 1469598103934665603ull;
    const auto mixString = [&hash](const QString &value) {
        hash ^= qHash(value);
        hash *= 1099511628211ull;
    };
    for (const SessionProfile &profile : profiles) {
        mixString(profile.id);
        mixString(profile.name);
        mixString(profile.host);
        mixString(profile.username);
        mixString(profile.privateKeyPath);
        mixString(profile.color);
        hash ^= static_cast<quint64>(profile.port);
        hash *= 1099511628211ull;
        hash ^= static_cast<quint64>(profile.auth);
        hash *= 1099511628211ull;
        hash ^= profile.autoLogin ? 1ull : 0ull;
        hash *= 1099511628211ull;
        hash ^= profile.rememberPassword ? 1ull : 0ull;
        hash *= 1099511628211ull;
        hash ^= profile.lastUsedAt.isValid()
                    ? static_cast<quint64>(profile.lastUsedAt.toMSecsSinceEpoch())
                    : 0ull;
        hash *= 1099511628211ull;
        hash ^= profile.createdAt.isValid()
                    ? static_cast<quint64>(profile.createdAt.toMSecsSinceEpoch())
                    : 0ull;
        hash *= 1099511628211ull;
    }
    return hash;
}

class SessionCard : public MCard {
public:
    SessionCard(const SessionProfile &profile, QWidget *parent = nullptr)
        : MCard(parent)
        , m_profile(profile)
    {
        setHoverable(true);
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(76);
        setToolTip(QStringLiteral("%1\n%2").arg(profile.displayName(), profile.subtitle()));
        setProperty("sessionId", profile.id);
        setProperty("displaySignature", sessionDisplaySignature(profile));

        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(12, 10, 10, 10);
        layout->setSpacing(11);

        const QColor color(profile.color.isEmpty() ? SessionProfile::defaultColorFor(profile.id)
                                                   : profile.color);
        layout->addWidget(new SessionAvatar(color, this), 0, Qt::AlignVCenter);

        auto *textLayout = new QVBoxLayout;
        textLayout->setSpacing(3);
        auto *name = new QLabel(profile.displayName(), this);
        name->setFont(Theme::instance().uiFont(9.5, QFont::DemiBold));
        auto *host = new QLabel(profile.subtitle(), this);
        host->setProperty("role", QStringLiteral("muted"));
        host->setFont(Theme::instance().uiFont(8.3));
        textLayout->addWidget(name);
        textLayout->addWidget(host);

        auto *tags = new QHBoxLayout;
        tags->setContentsMargins(0, 1, 0, 0);
        tags->setSpacing(5);
        const bool autoTag = profile.autoLogin && profile.isUsableForAutoLogin();
        if (autoTag)
            tags->addWidget(new MTag(QStringLiteral("自动登录"), Theme::instance().palette().success, this));
        if (profile.auth == AuthType::PublicKey)
            tags->addWidget(new MTag(QStringLiteral("密钥"), Theme::instance().palette().warning, this));
        else if (!autoTag)
            tags->addWidget(new MTag(QStringLiteral("密码"), color, this));
        if (profile.autoLogin && !profile.isUsableForAutoLogin())
            tags->addWidget(new MTag(QStringLiteral("待补全"), Theme::instance().palette().textMuted, this));
        tags->addStretch();
        textLayout->addLayout(tags);
        layout->addLayout(textLayout, 1);

        auto *chevron = new QLabel(this);
        chevron->setPixmap(Icons::pixmap(QStringLiteral("chevron-right"), Theme::instance().palette().textFaint,
                                         16, 2.0));
        layout->addWidget(chevron, 0, Qt::AlignVCenter);
    }

    std::function<void()> connectCallback;
    std::function<void()> editCallback;
    std::function<void()> duplicateCallback;
    std::function<void()> deleteCallback;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
            if (connectCallback)
                connectCallback();
            event->accept();
            return;
        }
        MCard::mouseReleaseEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        QMenu menu(this);
        QAction *connectAction = menu.addAction(QStringLiteral("连接"));
        QAction *editAction = menu.addAction(QStringLiteral("编辑"));
        QAction *duplicateAction = menu.addAction(QStringLiteral("复制会话"));
        menu.addSeparator();
        QAction *deleteAction = menu.addAction(QStringLiteral("删除"));
        QAction *chosen = menu.exec(event->globalPos());
        if (!chosen)
            return;
        if (chosen == connectAction && connectCallback)
            connectCallback();
        else if (chosen == editAction && editCallback)
            editCallback();
        else if (chosen == duplicateAction && duplicateCallback)
            duplicateCallback();
        else if (chosen == deleteAction && deleteCallback)
            deleteCallback();
        event->accept();
    }

private:
    SessionProfile m_profile;
};

} // namespace

Sidebar::Sidebar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("sidebar"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedWidth(300);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    m_expanded = new QWidget(this);
    outer->addWidget(m_expanded);

    auto *root = new QVBoxLayout(m_expanded);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(8);
    auto *newButton = new MButton(QStringLiteral("新建连接"), MButton::Variant::Filled);
    newButton->setIconName(QStringLiteral("plus"));
    connect(newButton, &QAbstractButton::clicked, this, &Sidebar::newConnectionRequested);
    topRow->addWidget(newButton, 1);
    auto *collapseButton = new MIconButton(QStringLiteral("chevron-left"),
                                           QStringLiteral("收起侧边栏 (Ctrl+B)"), m_expanded);
    collapseButton->setButtonSize(34);
    connect(collapseButton, &QAbstractButton::clicked, this, [this] {
        setCollapsed(true);
        emit collapsedChanged(true);
    });
    topRow->addWidget(collapseButton, 0, Qt::AlignVCenter);
    root->addLayout(topRow);

    m_search = new MTextField(QStringLiteral("搜索会话"), QStringLiteral("search"));
    m_search->setPlaceholder(QStringLiteral("名称、主机或用户名"));
    connect(m_search, &MTextField::textChanged, this, [this](const QString &) { applyFilter(); });
    root->addWidget(m_search);

    auto *sectionRow = new QHBoxLayout;
    sectionRow->setContentsMargins(2, 4, 2, 0);
    auto *section = new QLabel(QStringLiteral("会话"));
    section->setProperty("role", QStringLiteral("muted"));
    section->setFont(Theme::instance().uiFont(8.5, QFont::DemiBold));
    sectionRow->addWidget(section);
    sectionRow->addStretch();
    m_countLabel = new QLabel;
    m_countLabel->setProperty("role", QStringLiteral("faint"));
    m_countLabel->setFont(Theme::instance().uiFont(8));
    sectionRow->addWidget(m_countLabel);
    root->addLayout(sectionRow);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; }"));
    m_listContainer = new QWidget;
    m_listContainer->setObjectName(QStringLiteral("sessionListContainer"));
    m_listContainer->setStyleSheet(QStringLiteral("background: transparent;"));
    m_listLayout = new QVBoxLayout(m_listContainer);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->setSpacing(8);

    m_emptyLabel = new QLabel(QStringLiteral("还没有保存的会话\n点击上方按钮创建第一个连接"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setProperty("role", QStringLiteral("faint"));
    m_emptyLabel->setFont(Theme::instance().uiFont(9));
    m_emptyLabel->setMinimumHeight(120);
    m_listLayout->addWidget(m_emptyLabel);
    m_listLayout->addStretch();
    scroll->setWidget(m_listContainer);
    root->addWidget(scroll, 1);

    auto *footerCard = new MCard;
    footerCard->setFixedHeight(54);
    auto *footerLayout = new QHBoxLayout(footerCard);
    footerLayout->setContentsMargins(12, 8, 8, 8);
    footerLayout->setSpacing(8);
    m_footerDot = new QLabel;
    m_footerDot->setFixedSize(8, 8);
    m_footerDot->setStyleSheet(QStringLiteral("background:%1;border-radius:4px;")
                                   .arg(Theme::instance().palette().textFaint.name()));
    footerLayout->addWidget(m_footerDot);
    m_footerLabel = new QLabel(QStringLiteral("暂无活动会话"));
    m_footerLabel->setProperty("role", QStringLiteral("muted"));
    m_footerLabel->setFont(Theme::instance().uiFont(8.5));
    footerLayout->addWidget(m_footerLabel, 1);
    auto *settings = new MIconButton(QStringLiteral("settings"), QStringLiteral("设置"), footerCard);
    settings->setButtonSize(30);
    connect(settings, &QAbstractButton::clicked, this, &Sidebar::settingsRequested);
    footerLayout->addWidget(settings);
    root->addWidget(footerCard);

    m_rail = new QWidget(this);
    m_rail->setFixedWidth(46);
    auto *railLayout = new QVBoxLayout(m_rail);
    railLayout->setContentsMargins(7, 10, 7, 10);
    railLayout->setSpacing(8);
    auto *expandButton = new MIconButton(QStringLiteral("chevron-right"),
                                         QStringLiteral("展开侧边栏 (Ctrl+B)"), m_rail);
    expandButton->setButtonSize(32);
    connect(expandButton, &QAbstractButton::clicked, this, [this] {
        setCollapsed(false);
        emit collapsedChanged(false);
    });
    railLayout->addWidget(expandButton, 0, Qt::AlignHCenter);
    auto *railNewButton = new MIconButton(QStringLiteral("plus"), QStringLiteral("新建连接"), m_rail);
    railNewButton->setButtonSize(32);
    connect(railNewButton, &QAbstractButton::clicked, this, &Sidebar::newConnectionRequested);
    railLayout->addWidget(railNewButton, 0, Qt::AlignHCenter);
    railLayout->addStretch();
    auto *railSettings = new MIconButton(QStringLiteral("settings"), QStringLiteral("设置"), m_rail);
    railSettings->setButtonSize(32);
    connect(railSettings, &QAbstractButton::clicked, this, &Sidebar::settingsRequested);
    railLayout->addWidget(railSettings, 0, Qt::AlignHCenter);
    outer->addWidget(m_rail);

    setCollapsed(false);

    connect(&Theme::instance(), &Theme::changed, this, [this] {
        update();
        m_cardSignatures.clear();
        rebuild();
    });
}

void Sidebar::setCollapsed(bool collapsed)
{
    m_collapsed = collapsed;
    if (m_expanded)
        m_expanded->setVisible(!collapsed);
    if (m_rail)
        m_rail->setVisible(collapsed);
    setFixedWidth(collapsed ? 46 : 300);
    updateGeometry();
}

void Sidebar::paintEvent(QPaintEvent *)
{
    const Palette &palette = Theme::instance().palette();
    QColor background = palette.sidebar;
    if (m_backdropActive)
        background.setAlpha(218);
    QPainter painter(this);
    painter.fillRect(rect(), background);
    painter.setPen(QPen(palette.border, 1));
    painter.drawLine(width() - 1, 0, width() - 1, height());
}

void Sidebar::setBackdropActive(bool active)
{
    if (m_backdropActive == active)
        return;
    m_backdropActive = active;
    update();
}

void Sidebar::setProfiles(const QVector<SessionProfile> &profiles)
{
    QVector<SessionProfile> sorted = profiles;
    std::sort(sorted.begin(), sorted.end(), profileNewer);

    bool unchanged = sorted.size() == m_profiles.size();
    if (unchanged) {
        for (int index = 0; index < sorted.size(); ++index) {
            const SessionProfile &next = sorted.at(index);
            const SessionProfile &current = m_profiles.at(index);
            if (next.id != current.id
                || sessionDisplaySignature(next) != sessionDisplaySignature(current)) {
                unchanged = false;
                break;
            }
        }
    }
    if (unchanged)
        return;

    m_profiles = std::move(sorted);
    rebuild();
}

void Sidebar::rebuild()
{
    if (!m_listLayout)
        return;

    QSet<QString> wantedIds;
    QHash<QString, QString> wantedSignatures;
    for (const SessionProfile &profile : m_profiles) {
        wantedIds.insert(profile.id);
        wantedSignatures.insert(profile.id, sessionDisplaySignature(profile));
    }

    while (m_listLayout->count() > 0) {
        QLayoutItem *item = m_listLayout->takeAt(0);
        QWidget *widget = item ? item->widget() : nullptr;
        if (widget && widget != m_emptyLabel) {
            const QString id = widget->property("sessionId").toString();
            if (!wantedIds.contains(id)) {
                if (m_cards.value(id) == widget)
                    m_cards.remove(id);
                m_cardSignatures.remove(id);
                widget->deleteLater();
            }
        }
        delete item;
    }
    m_listLayout->addWidget(m_emptyLabel);
    m_listLayout->addStretch();

    for (const SessionProfile &profile : m_profiles) {
        const QString signature = wantedSignatures.value(profile.id);
        QWidget *card = m_cards.value(profile.id);
        if (!card || m_cardSignatures.value(profile.id) != signature) {
            if (card) {
                card->deleteLater();
                m_cards.remove(profile.id);
            }
            card = new SessionCard(profile, m_listContainer);
            m_cards.insert(profile.id, card);
            m_cardSignatures.insert(profile.id, signature);
        }
        m_listLayout->insertWidget(m_listLayout->count() - 1, card);
    }

    m_countLabel->setText(QStringLiteral("%1 个").arg(m_profiles.size()));
    applyFilter();
}

void Sidebar::applyFilter()
{
    const QString needle = m_search ? m_search->text().trimmed().toLower() : QString();
    int visible = 0;
    for (int i = 0; i < m_listLayout->count(); ++i) {
        QLayoutItem *item = m_listLayout->itemAt(i);
        if (!item || !item->widget() || item->widget() == m_emptyLabel)
            continue;
        const bool match = needle.isEmpty() || item->widget()->toolTip().toLower().contains(needle);
        item->widget()->setVisible(match);
        if (match)
            ++visible;
    }
    m_emptyLabel->setVisible(visible == 0);
    if (visible == 0 && !needle.isEmpty())
        m_emptyLabel->setText(QStringLiteral("没有匹配的会话"));
    else
        m_emptyLabel->setText(QStringLiteral("还没有保存的会话\n点击上方按钮创建第一个连接"));
}

void Sidebar::setActiveSessionCount(int count)
{
    m_activeCount = count;
    setFooterText(count > 0 ? QStringLiteral("%1 个活动会话").arg(count)
                           : QStringLiteral("暂无活动会话"));
    if (m_footerDot) {
        const QColor color = count > 0 ? Theme::instance().palette().success
                                       : Theme::instance().palette().textFaint;
        m_footerDot->setStyleSheet(
            QStringLiteral("background:%1;border-radius:4px;").arg(color.name()));
    }
}

void Sidebar::setFooterText(const QString &text)
{
    if (m_footerLabel)
        m_footerLabel->setText(text);
}

} // namespace nyan::ui
