#include "core/SshConfigFile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <utility>

namespace nyan {
namespace {

constexpr int kMaxIncludeDepth = 8;

// ---------------------------------------------------------------------------
// Small string helpers
// ---------------------------------------------------------------------------

bool hasWildcard(const QString &text)
{
    return text.contains(QLatin1Char('*')) || text.contains(QLatin1Char('?'));
}

bool isConcretePattern(const QString &pattern)
{
    return !pattern.isEmpty() && !pattern.startsWith(QLatin1Char('!')) && !hasWildcard(pattern);
}

QString expandHomePath(const QString &path)
{
    if (path == QStringLiteral("~"))
        return QDir::homePath();
    if (path.startsWith(QStringLiteral("~/")))
        return QDir::homePath() + path.mid(1);
    if (path.startsWith(QStringLiteral("~\\")))
        return QDir::homePath() + QLatin1Char('/') + path.mid(2);
    return path;
}

/// Splits the argument part of a configuration line into words.  Double quotes
/// group spaces and support \" and \\ escapes; this matches the OpenSSH
/// tokenizer closely enough for the directives this parser consumes.
QStringList splitArguments(const QString &text)
{
    QStringList arguments;
    QString current;
    bool hasToken = false;
    bool inQuotes = false;
    for (int index = 0; index < text.size(); ++index) {
        const QChar character = text.at(index);
        if (inQuotes) {
            if (character == QLatin1Char('\\') && index + 1 < text.size()
                && (text.at(index + 1) == QLatin1Char('"') || text.at(index + 1) == QLatin1Char('\\'))) {
                current.append(text.at(++index));
            } else if (character == QLatin1Char('"')) {
                inQuotes = false;
            } else {
                current.append(character);
            }
        } else if (character == QLatin1Char('"')) {
            inQuotes = true;
            hasToken = true;
        } else if (character.isSpace()) {
            if (hasToken) {
                arguments.append(current);
                current.clear();
                hasToken = false;
            }
        } else {
            current.append(character);
            hasToken = true;
        }
    }
    if (hasToken)
        arguments.append(current);
    return arguments;
}

/// Expands one Include argument.  Paths without wildcards are returned as a
/// single entry (even when the file does not exist, so the caller can report
/// it); wildcards are expanded component by component, sorted by name.
QStringList expandIncludeGlob(const QString &pattern)
{
    const QString normalized = QDir::fromNativeSeparators(pattern);
    if (!hasWildcard(normalized))
        return {QDir::cleanPath(normalized)};

    const bool absolute = QDir::isAbsolutePath(normalized);
    const bool unc = normalized.startsWith(QStringLiteral("//"));
    QStringList parts = normalized.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return {};

    QStringList bases;
    int firstPart = 0;
    if (unc) {
        bases.append(QStringLiteral("//"));
    } else if (absolute) {
        if (parts.first().endsWith(QLatin1Char(':'))) {
            bases.append(parts.first() + QLatin1Char('/'));
            firstPart = 1;
        } else {
            bases.append(QStringLiteral("/"));
        }
    } else {
        bases.append(QString());
    }

    for (int partIndex = firstPart; partIndex < parts.size(); ++partIndex) {
        const QString &part = parts.at(partIndex);
        const bool lastPart = partIndex + 1 == parts.size();
        QStringList next;
        if (hasWildcard(part)) {
            for (const QString &base : std::as_const(bases)) {
                QDir directory(base.isEmpty() ? QStringLiteral(".") : base);
                const QStringList names =
                    directory.entryList({part}, QDir::AllEntries | QDir::Hidden | QDir::System
                                                    | QDir::NoDotAndDotDot,
                                        QDir::Name);
                for (const QString &name : names) {
                    const QString candidate = base + name;
                    if (!lastPart && !QFileInfo(candidate).isDir())
                        continue;
                    next.append(candidate + QLatin1Char('/'));
                }
            }
        } else {
            for (const QString &base : std::as_const(bases))
                next.append(base + part + QLatin1Char('/'));
        }
        bases = next;
        if (bases.isEmpty())
            break;
    }

    QStringList matches;
    for (const QString &base : std::as_const(bases)) {
        const QString candidate = base.endsWith(QLatin1Char('/')) ? base.left(base.size() - 1) : base;
        if (QFileInfo(candidate).isFile())
            matches.append(QDir::cleanPath(candidate));
    }
    return matches;
}

bool wildcardMatch(const QString &text, const QString &pattern)
{
    const QRegularExpression expression(QRegularExpression::wildcardToRegularExpression(pattern),
                                        QRegularExpression::CaseInsensitiveOption);
    return expression.match(text).hasMatch();
}

// ---------------------------------------------------------------------------
// Parse state
// ---------------------------------------------------------------------------

struct Block {
    QStringList patterns;
    QHash<QString, QString> values; // First value per directive wins.
    QStringList identityFiles;
    QStringList localForwards;
    QStringList dynamicForwards;
    QString source;
    int lineNumber = 0;
};

struct ParseState {
    QHash<QString, QString> globalValues;
    QStringList globalIdentityFiles;
    QStringList globalLocalForwards;
    QStringList globalDynamicForwards;
    QVector<Block> blocks;
    int currentBlock = -1;
    bool inMatchBlock = false;
    QString firstError;

    void recordError(const QString &message)
    {
        if (firstError.isEmpty())
            firstError = message;
    }
};

void parseFile(const QString &filePath, int depth, ParseState &state);

/// Applies one already tokenized directive to the current Host block, or to
/// the global defaults before the first Host line.
void applyDirective(ParseState &state, const QString &key, const QStringList &args,
                    const QString &rawValue)
{
    const bool inBlock = state.currentBlock >= 0 && state.currentBlock < state.blocks.size();
    Block *block = inBlock ? &state.blocks[state.currentBlock] : nullptr;
    QHash<QString, QString> &values = block ? block->values : state.globalValues;
    QStringList &identityFiles = block ? block->identityFiles : state.globalIdentityFiles;
    QStringList &localForwards = block ? block->localForwards : state.globalLocalForwards;
    QStringList &dynamicForwards = block ? block->dynamicForwards : state.globalDynamicForwards;

    const auto storeFirstValue = [&values, &key](const QString &value) {
        if (!value.isEmpty() && !values.contains(key))
            values.insert(key, value);
    };

    if (key == QLatin1String("hostname") || key == QLatin1String("user")
        || key == QLatin1String("port") || key == QLatin1String("serveraliveinterval")) {
        if (!args.isEmpty())
            storeFirstValue(args.first());
    } else if (key == QLatin1String("identityfile")) {
        // Multiple IdentityFile lines are allowed; the import keeps the first.
        for (const QString &argument : args) {
            const QString expanded = expandHomePath(argument);
            if (!expanded.isEmpty())
                identityFiles.append(expanded);
        }
    } else if (key == QLatin1String("proxyjump")) {
        // Keep every hop, the way OpenSSH appends multiple ProxyJump values.
        if (!args.isEmpty())
            storeFirstValue(args.join(QLatin1Char(',')));
    } else if (key == QLatin1String("proxycommand")) {
        // Raw remainder: the command legitimately contains spaces and quotes.
        storeFirstValue(rawValue);
    } else if (key == QLatin1String("localforward")) {
        if (!rawValue.isEmpty())
            localForwards.append(rawValue);
    } else if (key == QLatin1String("dynamicforward")) {
        if (!rawValue.isEmpty())
            dynamicForwards.append(rawValue);
    }
    // Every other OpenSSH keyword (StrictHostKeyChecking, ForwardAgent, ...)
    // is intentionally ignored: a SessionProfile cannot represent it.
}

void parseFile(const QString &filePath, int depth, ParseState &state)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        state.recordError(QStringLiteral("无法读取配置文件：%1（%2）")
                              .arg(QDir::toNativeSeparators(filePath), file.errorString()));
        return;
    }
    const QString text = QString::fromUtf8(file.readAll());
    file.close();

    const QString source = QFileInfo(filePath).absoluteFilePath();
    const QString baseDir = QFileInfo(source).absolutePath();

    const QStringList lines = text.split(QLatin1Char('\n'), Qt::KeepEmptyParts);
    for (int index = 0; index < lines.size(); ++index) {
        QString line = lines.at(index);
        const int lineNumber = index + 1;

        // UTF-8 BOM and Windows line endings.
        if (lineNumber == 1 && !line.isEmpty() && line.at(0).unicode() == 0xFEFF)
            line.remove(0, 1);
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);

        int start = 0;
        while (start < line.size() && line.at(start).isSpace())
            ++start;
        if (start >= line.size() || line.at(start) == QLatin1Char('#'))
            continue; // Blank line or comment.
        line = line.mid(start);

        // Keyword: terminated by whitespace or '='.  Both "Key Value" and
        // "Key=Value" (and "Key = Value") are accepted.
        int keyEnd = 0;
        while (keyEnd < line.size() && !line.at(keyEnd).isSpace()
               && line.at(keyEnd) != QLatin1Char('=')) {
            ++keyEnd;
        }
        const QString key = line.left(keyEnd).toLower();
        QString rest = line.mid(keyEnd);
        int restStart = 0;
        while (restStart < rest.size() && rest.at(restStart).isSpace())
            ++restStart;
        if (restStart < rest.size() && rest.at(restStart) == QLatin1Char('='))
            ++restStart;
        while (restStart < rest.size() && rest.at(restStart).isSpace())
            ++restStart;
        rest = rest.mid(restStart);
        const QString rawValue = rest.trimmed();
        const QStringList arguments = splitArguments(rest);

        if (key.isEmpty()) {
            state.recordError(QStringLiteral("%1 第 %2 行：无法识别的配置行")
                                  .arg(QDir::toNativeSeparators(source))
                                  .arg(lineNumber));
            continue;
        }

        if (key == QLatin1String("host")) {
            // A Host line always starts a new block and ends any Match block.
            state.inMatchBlock = false;
            Block block;
            block.patterns = arguments;
            block.source = source;
            block.lineNumber = lineNumber;
            state.blocks.append(block);
            state.currentBlock = state.blocks.size() - 1;
            if (block.patterns.isEmpty()) {
                state.recordError(QStringLiteral("%1 第 %2 行：Host 缺少主机模式")
                                      .arg(QDir::toNativeSeparators(source))
                                      .arg(lineNumber));
            }
            continue;
        }

        if (key == QLatin1String("match")) {
            // A Match condition cannot be evaluated reliably while importing,
            // so the conservative choice is to ignore everything up to the
            // next Host line.
            state.inMatchBlock = true;
            state.currentBlock = -1;
            if (arguments.isEmpty()) {
                state.recordError(QStringLiteral("%1 第 %2 行：Match 缺少条件")
                                      .arg(QDir::toNativeSeparators(source))
                                      .arg(lineNumber));
            }
            continue;
        }

        if (state.inMatchBlock)
            continue; // Inside a Match block: skip content (including Include).

        if (key == QLatin1String("include")) {
            if (arguments.isEmpty()) {
                state.recordError(QStringLiteral("%1 第 %2 行：Include 缺少路径")
                                      .arg(QDir::toNativeSeparators(source))
                                      .arg(lineNumber));
                continue;
            }
            if (depth >= kMaxIncludeDepth) {
                state.recordError(QStringLiteral("%1 第 %2 行：Include 嵌套超过 %3 层，已忽略")
                                      .arg(QDir::toNativeSeparators(source))
                                      .arg(lineNumber)
                                      .arg(kMaxIncludeDepth));
                continue;
            }
            for (const QString &argument : arguments) {
                const QString expanded = expandHomePath(argument);
                if (expanded.isEmpty())
                    continue;
                // Relative includes are resolved against the including file.
                const QString fullPath = QDir::isAbsolutePath(expanded)
                                             ? QDir::cleanPath(expanded)
                                             : QDir::cleanPath(baseDir + QLatin1Char('/') + expanded);
                if (!hasWildcard(expanded)) {
                    parseFile(fullPath, depth + 1, state);
                } else {
                    // A wildcard that matches nothing is not an error (OpenSSH
                    // silently ignores it).
                    const QStringList matches = expandIncludeGlob(fullPath);
                    for (const QString &match : matches)
                        parseFile(match, depth + 1, state);
                }
            }
            continue;
        }

        applyDirective(state, key, arguments, rawValue);
    }
}

// ---------------------------------------------------------------------------
// Host resolution
// ---------------------------------------------------------------------------

QString firstConcretePattern(const QStringList &patterns)
{
    for (const QString &pattern : patterns) {
        if (isConcretePattern(pattern))
            return pattern;
    }
    return {};
}

bool blockMatches(const Block &block, const QString &host)
{
    bool positiveMatch = false;
    for (const QString &pattern : block.patterns) {
        if (pattern.isEmpty())
            continue;
        const bool negated = pattern.startsWith(QLatin1Char('!'));
        const QString body = negated ? pattern.mid(1) : pattern;
        if (body.isEmpty() || !wildcardMatch(host, body))
            continue;
        if (negated)
            return false;
        positiveMatch = true;
    }
    return positiveMatch;
}

struct ResolvedOptions {
    QHash<QString, QString> values;
    QStringList identityFiles;
    QStringList localForwards;
    QStringList dynamicForwards;
};

quint16 parsePort(const QString &value)
{
    if (value.isEmpty())
        return 22;
    bool ok = false;
    const uint port = value.toUInt(&ok);
    if (!ok || port < 1 || port > 65535)
        return 22;
    return static_cast<quint16>(port);
}

int parseKeepAliveSeconds(const QString &value)
{
    if (value.isEmpty())
        return 0;
    bool ok = false;
    const int seconds = value.toInt(&ok);
    if (!ok || seconds < 0)
        return 0;
    return seconds;
}

} // namespace

QString SshConfigFile::defaultPath()
{
    return QDir::homePath() + QStringLiteral("/.ssh/config");
}

QVector<SshConfigHost> SshConfigFile::parse(const QString &path, QString *error)
{
    if (error)
        error->clear();
    QVector<SshConfigHost> result;

    const QString requested = path.trimmed();
    if (requested.isEmpty()) {
        if (error)
            *error = QStringLiteral("未指定 SSH 配置文件路径");
        return result;
    }
    const QFileInfo fileInfo(expandHomePath(requested));
    if (!fileInfo.exists()) {
        if (error) {
            *error = QStringLiteral("配置文件不存在：%1")
                         .arg(QDir::toNativeSeparators(fileInfo.absoluteFilePath()));
        }
        return result;
    }
    if (!fileInfo.isFile()) {
        if (error) {
            *error = QStringLiteral("配置路径不是文件：%1")
                         .arg(QDir::toNativeSeparators(fileInfo.absoluteFilePath()));
        }
        return result;
    }

    ParseState state;
    parseFile(fileInfo.absoluteFilePath(), 0, state);

    QSet<QString> seen;
    for (const Block &block : std::as_const(state.blocks)) {
        // Only concrete hosts are importable: "Host *", "Host prod-*" and
        // negation-only blocks are skipped.
        const QString query = firstConcretePattern(block.patterns);
        if (query.isEmpty())
            continue;

        // OpenSSH semantics: global values first, then matching blocks in file
        // order, and the first value obtained for an option wins.
        ResolvedOptions resolved;
        resolved.values = state.globalValues;
        resolved.identityFiles = state.globalIdentityFiles;
        resolved.localForwards = state.globalLocalForwards;
        resolved.dynamicForwards = state.globalDynamicForwards;
        for (const Block &candidate : std::as_const(state.blocks)) {
            if (!blockMatches(candidate, query))
                continue;
            for (auto it = candidate.values.constBegin(); it != candidate.values.constEnd(); ++it) {
                if (!resolved.values.contains(it.key()))
                    resolved.values.insert(it.key(), it.value());
            }
            resolved.identityFiles.append(candidate.identityFiles);
            resolved.localForwards.append(candidate.localForwards);
            resolved.dynamicForwards.append(candidate.dynamicForwards);
        }

        SshConfigHost host;
        host.patterns = block.patterns;
        host.hostName = resolved.values.value(QStringLiteral("hostname")).trimmed();
        if (host.hostName.isEmpty())
            host.hostName = query; // Fall back to the first concrete pattern.
        if (host.hostName.isEmpty() || host.hostName.startsWith(QLatin1Char('*')))
            continue;
        host.user = resolved.values.value(QStringLiteral("user")).trimmed();
        host.port = parsePort(resolved.values.value(QStringLiteral("port")));
        host.identityFile = resolved.identityFiles.value(0);
        host.proxyJump = resolved.values.value(QStringLiteral("proxyjump")).trimmed();
        host.proxyCommand = resolved.values.value(QStringLiteral("proxycommand")).trimmed();
        host.keepAliveSeconds =
            parseKeepAliveSeconds(resolved.values.value(QStringLiteral("serveraliveinterval")));
        host.localForwards = resolved.localForwards;
        host.dynamicForwards = resolved.dynamicForwards;
        host.source = block.source;
        host.lineNumber = block.lineNumber;

        // Collapse duplicate host/user/port combinations, keeping the first.
        const QString duplicateKey = host.hostName.toLower() + QLatin1Char('\x1f') + host.user
                                     + QLatin1Char('\x1f') + QString::number(host.port);
        if (seen.contains(duplicateKey))
            continue;
        seen.insert(duplicateKey);
        result.append(host);
    }

    if (error)
        *error = state.firstError;
    return result;
}

QString SshConfigHost::displayName() const
{
    QString alias;
    for (const QString &pattern : patterns) {
        if (isConcretePattern(pattern)) {
            alias = pattern;
            break;
        }
    }
    if (alias.isEmpty())
        alias = hostName;

    const QString target = user.isEmpty()
                               ? QStringLiteral("%1:%2").arg(hostName).arg(port)
                               : QStringLiteral("%1@%2:%3").arg(user, hostName).arg(port);
    if (alias.isEmpty() || alias.compare(hostName, Qt::CaseInsensitive) == 0)
        return target;
    return QStringLiteral("%1 (%2)").arg(alias, target);
}

} // namespace nyan
