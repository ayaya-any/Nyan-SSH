// SFTP buffer-size benchmark against the local paramiko test server.
//
// Usage: nyan_sftp_bench [--host 127.0.0.1] [--port 2222]

#include "core/SshConnection.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>

#include <libssh2_sftp.h>

using namespace nyan;

namespace {

QTextStream &out()
{
    static QTextStream stream(stdout);
    return stream;
}

bool writeAll(LIBSSH2_SFTP *sftp, const QByteArray &path, const QString &localPath, int bufferSize,
              double *elapsedMs)
{
    QFile file(localPath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    LIBSSH2_SFTP_HANDLE *handle = libssh2_sftp_open_ex(
        sftp, path.constData(), static_cast<unsigned int>(path.size()),
        LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC, 0644, LIBSSH2_SFTP_OPENFILE);
    if (!handle)
        return false;

    QByteArray buffer(bufferSize, Qt::Uninitialized);
    QElapsedTimer timer;
    timer.start();
    bool ok = true;
    while (true) {
        const qint64 read = file.read(buffer.data(), buffer.size());
        if (read < 0) {
            ok = false;
            break;
        }
        if (read == 0)
            break;
        qint64 offset = 0;
        while (offset < read) {
            const auto written = libssh2_sftp_write(
                handle, buffer.constData() + offset, static_cast<size_t>(read - offset));
            if (written > 0) {
                offset += written;
            } else if (written == LIBSSH2_ERROR_EAGAIN) {
                QThread::msleep(1);
            } else {
                ok = false;
                break;
            }
        }
        if (!ok)
            break;
    }
    libssh2_sftp_close_handle(handle);
    *elapsedMs = timer.nsecsElapsed() / 1.0e6;
    return ok;
}

bool readAll(LIBSSH2_SFTP *sftp, const QByteArray &path, const QString &localPath, int bufferSize,
             double *elapsedMs)
{
    LIBSSH2_SFTP_HANDLE *handle = libssh2_sftp_open_ex(
        sftp, path.constData(), static_cast<unsigned int>(path.size()), LIBSSH2_FXF_READ, 0,
        LIBSSH2_SFTP_OPENFILE);
    if (!handle)
        return false;
    QFile file(localPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        libssh2_sftp_close_handle(handle);
        return false;
    }

    QByteArray buffer(bufferSize, Qt::Uninitialized);
    QElapsedTimer timer;
    timer.start();
    bool ok = true;
    for (;;) {
        const auto read = libssh2_sftp_read(handle, buffer.data(), static_cast<size_t>(buffer.size()));
        if (read > 0) {
            if (file.write(buffer.constData(), read) != read) {
                ok = false;
                break;
            }
        } else if (read == 0) {
            break;
        } else if (read == LIBSSH2_ERROR_EAGAIN) {
            QThread::msleep(1);
        } else {
            ok = false;
            break;
        }
    }
    libssh2_sftp_close_handle(handle);
    file.close();
    *elapsedMs = timer.nsecsElapsed() / 1.0e6;
    return ok;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QString host = QStringLiteral("127.0.0.1");
    quint16 port = 2222;
    const QStringList args = app.arguments();
    for (int index = 1; index + 1 < args.size(); ++index) {
        if (args.at(index) == QStringLiteral("--host"))
            host = args.at(index + 1);
        else if (args.at(index) == QStringLiteral("--port"))
            port = static_cast<quint16>(args.at(index + 1).toUShort());
    }

    SshConfig config;
    config.host = host;
    config.port = port;
    config.username = QStringLiteral("nyan");
    config.auth = AuthType::Password;
    config.password = QStringLiteral("nyan123");

    SshConnection connection;
    QString error;
    const auto accept = [](const QString &, const QString &, const QString &) { return true; };
    if (!connection.connect(config, QString(), accept,
                            SshConnection::KeyboardInteractiveCallback{}, &error)) {
        out() << "connect failed: " << error << "\n";
        return 1;
    }
    LIBSSH2_SFTP *sftp = connection.openSftp(&error);
    if (!sftp) {
        out() << "sftp failed: " << error << "\n";
        return 1;
    }

    QTemporaryDir dir;
    if (!dir.isValid())
        return 1;
    const QString uploadPath = dir.filePath(QStringLiteral("upload.bin"));
    const qint64 payloadSize = 16LL * 1024 * 1024;
    QFile upload(uploadPath);
    if (!upload.open(QIODevice::WriteOnly))
        return 1;
    QByteArray block(256 * 1024, 'n');
    qint64 remaining = payloadSize;
    while (remaining > 0) {
        const qint64 count = qMin<qint64>(remaining, block.size());
        if (upload.write(block.constData(), count) != count)
            return 1;
        remaining -= count;
    }
    upload.close();

    out() << "SFTP buffer benchmark: " << (payloadSize / (1024.0 * 1024.0)) << " MiB\n";
    for (const int bufferKiB : {64, 128, 256}) {
        const int bufferSize = bufferKiB * 1024;
        const QByteArray remote = QStringLiteral("/nyan-sftp-bench-%1.bin").arg(bufferKiB).toUtf8();
        const QString downloadPath = dir.filePath(QStringLiteral("download-%1.bin").arg(bufferKiB));
        double uploadMs = 0;
        double downloadMs = 0;
        const bool uploadOk = writeAll(sftp, remote, uploadPath, bufferSize, &uploadMs);
        const bool downloadOk = readAll(sftp, remote, downloadPath, bufferSize, &downloadMs);
        const double mib = payloadSize / (1024.0 * 1024.0);
        if (uploadOk) {
            out() << bufferKiB << " KiB upload: " << QString::number(mib / (uploadMs / 1000.0), 'f', 2)
                  << " MiB/s\n";
        } else {
            out() << bufferKiB << " KiB upload: FAILED\n";
        }
        if (downloadOk) {
            out() << bufferKiB << " KiB download: "
                  << QString::number(mib / (downloadMs / 1000.0), 'f', 2) << " MiB/s\n";
        } else {
            out() << bufferKiB << " KiB download: FAILED\n";
        }
        libssh2_sftp_unlink_ex(sftp, remote.constData(), static_cast<unsigned int>(remote.size()));
        QFile::remove(downloadPath);
    }

    out().flush();
    libssh2_sftp_shutdown(sftp);
    connection.disconnect();
    return 0;
}
