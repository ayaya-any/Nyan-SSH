#pragma once

#include "core/SessionProfile.h"
#include "core/SshConfigFile.h"
#include "ui/MaterialWidgets.h"

#include <QString>
#include <QVector>

class QLabel;
class QTableWidget;

namespace nyan::ui {

/// Imports hosts found in an OpenSSH client configuration file (~/.ssh/config).
/// The dialog lists every importable host, lets the user pick a subset and
/// converts the selection into SessionProfile objects.  Hosts that already
/// exist in the session library (same host/port/user) are shown as "已存在"
/// and cannot be selected.
class ImportSshConfigDialog : public MDialog {
    Q_OBJECT
public:
    ImportSshConfigDialog(QWidget *parent, const QString &configPath,
                          const QVector<SessionProfile> &existing);

    /// Selected hosts only; already existing (duplicate) hosts are excluded.
    QVector<SessionProfile> profilesToImport() const;

private:
    void reload();
    void rebuildTable();
    void setAllChecked(bool checked);
    void updateSummary();
    void updateImportButton();
    void browseForConfig();
    int checkedCount() const;
    bool isDuplicate(const SshConfigHost &host) const;
    SessionProfile profileFor(const SshConfigHost &host) const;

    QString m_configPath;
    QVector<SessionProfile> m_existing;
    QVector<SshConfigHost> m_hosts;
    QVector<bool> m_duplicate;
    QVector<bool> m_checked;
    QString m_parseError;
    bool m_parseFailed = false;
    bool m_updatingTable = false;

    QLabel *m_pathLabel = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QLabel *m_errorLabel = nullptr;
    MButton *m_browseButton = nullptr;
    MButton *m_selectAllButton = nullptr;
    MButton *m_selectNoneButton = nullptr;
    MButton *m_importButton = nullptr;
    QTableWidget *m_table = nullptr;
};

} // namespace nyan::ui
