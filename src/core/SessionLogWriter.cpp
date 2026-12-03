#include "core/SessionLogWriter.h"

#include <utility>

namespace nyan {

SessionLogWriter::SessionLogWriter(qint64 flushThreshold)
    : m_flushThreshold(qMax<qint64>(1, flushThreshold))
{
}

SessionLogWriter::~SessionLogWriter()
{
    close();
}

bool SessionLogWriter::open(const QString &path, QString *error)
{
    if (error)
        error->clear();
    close();
    m_error.clear();
    m_buffer.clear();
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Append)) {
        setError(QStringLiteral("无法打开会话日志：%1").arg(m_file.errorString()), error);
        return false;
    }
    return true;
}

bool SessionLogWriter::append(const QByteArray &data, QString *error)
{
    if (error)
        error->clear();
    if (!m_file.isOpen()) {
        setError(QStringLiteral("会话日志尚未打开"), error);
        return false;
    }
    if (data.isEmpty())
        return true;

    m_buffer.append(data);
    if (m_buffer.size() >= m_flushThreshold)
        return writePending(false, error);
    return true;
}

bool SessionLogWriter::flush(QString *error)
{
    if (error)
        error->clear();
    if (!m_file.isOpen()) {
        setError(QStringLiteral("会话日志尚未打开"), error);
        return false;
    }
    return writePending(true, error);
}

void SessionLogWriter::close(QString *error)
{
    if (error)
        error->clear();
    if (!m_file.isOpen()) {
        m_buffer.clear();
        return;
    }

    QString flushError;
    if (!writePending(true, &flushError))
        setError(flushError, error);
    m_file.close();
    m_buffer.clear();
}

bool SessionLogWriter::writePending(bool flushFile, QString *error)
{
    if (!m_file.isOpen()) {
        setError(QStringLiteral("会话日志尚未打开"), error);
        return false;
    }
    if (!m_buffer.isEmpty()) {
        const qint64 written = m_file.write(m_buffer);
        if (written != m_buffer.size()) {
            setError(QStringLiteral("写入会话日志失败：%1").arg(m_file.errorString()), error);
            return false;
        }
        m_buffer.clear();
    }
    if (flushFile && !m_file.flush()) {
        setError(QStringLiteral("刷新会话日志失败：%1").arg(m_file.errorString()), error);
        return false;
    }
    m_error.clear();
    return true;
}

void SessionLogWriter::setError(const QString &error, QString *output)
{
    m_error = error;
    if (output)
        *output = error;
}

} // namespace nyan
