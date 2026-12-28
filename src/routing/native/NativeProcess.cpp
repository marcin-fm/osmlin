#include "NativeProcess.h"

#include <QCoreApplication>
#include <QProcess>

std::optional<QByteArray> NativeProcess::run(const QStringList &arguments, const QByteArray &request,
                                            const std::atomic_bool &cancelled, const QString &program)
{
    if (cancelled)
        return {};
    QProcess child;
    child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    child.start(program.isEmpty() ? QCoreApplication::applicationFilePath() : program, arguments);
    while (child.state() == QProcess::Starting && !cancelled)
        child.waitForStarted(pollMs);
    if (child.state() == QProcess::NotRunning)
        return {};
    bool sent = false;
    if (!cancelled) {
        sent = child.write(request) == request.size();
        child.closeWriteChannel();
    }
    while (child.state() != QProcess::NotRunning && sent && !cancelled
           && child.error() != QProcess::WriteError)
        child.waitForFinished(pollMs);
    if (child.state() != QProcess::NotRunning) {
        child.terminate();
        if (!child.waitForFinished(terminateMs)) {
            child.kill();
            // Reap even on a kernel stall. Never release the core under a worker.
            child.waitForFinished(-1);
        }
    }
    if (cancelled || !sent || child.bytesToWrite() || child.error() == QProcess::WriteError
        || child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0)
        return {};
    return child.readAllStandardOutput();
}
