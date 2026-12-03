#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>

namespace nyan {

/// Buffered session log writer.  Small terminal chunks are accumulated and
/// written in larger blocks; callers can flush periodically and on shutdown.
class SessionLogWriter {
public:
    explicit SessionLogWriter(qint64 flushThreshold = 64 * 1024);
    ~SessionLogWriter();

    SessionLogWriter(const SessionLogWriter &) = delete;
    SessionLogWriter &operator=(const SessionLogWriter &) = delete;

    bool open(const QString &path, QString *error = nullptr);
    bool append(const QByteArray &data, QString *error = nullptr);
    bool flush(QString *error = nullptr);
    void close(QString *error = nullptr);

    bool isOpen() const { return m_file.isOpen(); }
    qint64 bufferedBytes() const { return m_buffer.size(); }
    QString path() const { return m_file.fileName(); }
    bool hasError() const { return !m_error.isEmpty(); }
    QString errorString() const { return m_error; }

private:
    bool writePending(bool flushFile, QString *error);
    void setError(const QString &error, QString *output);

    QFile m_file;
    QByteArray m_buffer;
    qint64 m_flushThreshold = 64 * 1024;
    QString m_error;
};

} // namespace nyan
