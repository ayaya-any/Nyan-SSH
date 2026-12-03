#pragma once

#include "ui/MaterialWidgets.h"

#include <QByteArray>
#include <QStringList>
#include <QVector>

namespace nyan::ui {

class HostKeyDialog : public MDialog {
    Q_OBJECT
public:
    HostKeyDialog(QWidget *parent, const QString &host, quint16 port, const QString &keyType,
                  const QString &fingerprint, const QString &expectedFingerprint);

    bool rememberKey() const;

private:
    MSwitch *m_remember = nullptr;
};

class PasswordDialog : public MDialog {
    Q_OBJECT
public:
    enum class Mode {
        Password,
        Passphrase,
    };

    PasswordDialog(QWidget *parent, Mode mode, const QString &target, const QString &error = QString(),
                   bool rememberDefault = true);

    QString secret() const;
    bool remember() const;

private:
    MTextField *m_field = nullptr;
    MSwitch *m_remember = nullptr;
    Mode m_mode = Mode::Password;
};

/// Multi-round keyboard-interactive prompt used by 2FA, OTP and bastion
/// servers.  Passwords are masked according to the server's echo flag; the
/// dialog accepts any number of prompts in one round.
class KeyboardInteractiveDialog : public MDialog {
    Q_OBJECT
public:
    KeyboardInteractiveDialog(QWidget *parent, const QString &target, const QString &name,
                              const QString &instruction, const QStringList &prompts,
                              const QByteArray &echoMasks, const QStringList &prefills);

    QStringList answers() const;

private:
    void submit();

    QVector<MTextField *> m_fields;
};

} // namespace nyan::ui
