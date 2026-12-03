#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace nyan {

/// One importable host block of an OpenSSH client configuration file
/// (usually ~/.ssh/config).  Values already have the OpenSSH "first obtained
/// value wins" semantics applied: global defaults first, then the matching
/// Host blocks in file order (an option that was already set is not replaced).
struct SshConfigHost {
    QStringList patterns;        ///< All Host patterns, including "!" and wildcards.
    QString hostName;            ///< HostName, or the first concrete Host pattern.
    QString user;                ///< User (may be empty).
    quint16 port = 22;           ///< Port.
    QString identityFile;        ///< First IdentityFile with "~" expanded (may be empty).
    QString proxyJump;           ///< ProxyJump (display only for now).
    QString proxyCommand;        ///< ProxyCommand (display only for now).
    int keepAliveSeconds = 0;    ///< ServerAliveInterval (0 = not configured).
    QStringList localForwards;   ///< Raw LocalForward argument lines.
    QStringList dynamicForwards; ///< Raw DynamicForward argument lines.
    QString source;              ///< Absolute path of the file that declared the Host.
    int lineNumber = 0;          ///< Line number of the Host keyword (1-based).

    /// Human readable label such as "web-prod (deploy@10.0.0.5:22)".
    QString displayName() const;
};

/// Parser for OpenSSH client configuration files.  Pure QtCore logic, so it
/// can be unit tested without a running GUI.
class SshConfigFile {
public:
    /// %USERPROFILE%/.ssh/config on Windows (QDir::homePath() based).
    static QString defaultPath();

    /// Parses the configuration file at @p path.
    ///
    /// Supported syntax: comments (#), blank lines, "Key Value" and
    /// "Key=Value", double quoted values, case-insensitive keywords, Include
    /// (relative to the including file, wildcards, recursion limited to 8
    /// levels) and Host wildcard patterns (* and ?) including "!" negation.
    /// One SshConfigHost is returned per "connectable" Host block: blocks made
    /// only of wildcard/negated patterns are skipped, as are blocks whose host
    /// name cannot be determined.  Duplicate host/user/port combinations are
    /// collapsed to the first occurrence.
    ///
    /// Parse errors never abort the scan: the first error is reported through
    /// @p error (if non-null) and parsing continues as far as possible.  A
    /// missing/unreadable file returns an empty list and an error message.
    static QVector<SshConfigHost> parse(const QString &path, QString *error = nullptr);
};

} // namespace nyan
