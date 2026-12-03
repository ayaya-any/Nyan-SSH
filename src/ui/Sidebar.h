#pragma once

#include "core/SessionProfile.h"

#include <QWidget>
#include <QVariant>
#include <QVector>

class QLabel;
class QListView;
class QStackedWidget;
class QWidget;

namespace nyan::ui {

class MIconButton;
class MTextField;
class SessionListModel;

class Sidebar : public QWidget {
    Q_OBJECT
public:
    explicit Sidebar(QWidget *parent = nullptr);

    void setProfiles(const QVector<SessionProfile> &profiles);
    void setProfiles(const QVector<SessionProfile> &profiles, quint64 revision);
    void setActiveSessionCount(int count);
    void setFooterText(const QString &text);
    void setBackdropActive(bool active);
    void setCollapsed(bool collapsed);
    bool isCollapsed() const { return m_collapsed; }

signals:
    void newConnectionRequested();
    void connectRequested(const QString &id);
    void editRequested(const QString &id);
    void duplicateRequested(const QString &id);
    void deleteRequested(const QString &id);
    void settingsRequested();
    void collapsedChanged(bool collapsed);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void applyFilter();
    void updateListState();
    void showContextMenu(const QPoint &position);

    SessionListModel *m_listModel = nullptr;
    QListView *m_listView = nullptr;
    QStackedWidget *m_listStack = nullptr;
    QWidget *m_emptyPage = nullptr;
    QLabel *m_emptyLabel = nullptr;
    quint64 m_profilesFingerprint = 0;
    quint64 m_profilesRevision = 0;
    bool m_profilesFingerprintValid = false;
    QWidget *m_expanded = nullptr;
    QWidget *m_rail = nullptr;
    MTextField *m_search = nullptr;
    QLabel *m_countLabel = nullptr;
    QLabel *m_footerLabel = nullptr;
    QLabel *m_footerDot = nullptr;
    int m_activeCount = 0;
    bool m_backdropActive = false;
    bool m_collapsed = false;
};

} // namespace nyan::ui
