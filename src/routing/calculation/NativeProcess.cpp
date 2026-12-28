#include "NativeProcess.h"

#include <QCoreApplication>
#include <QProcess>

std::optional<QByteArray> NativeProcess::run(const QStringList &arguments, const QByteArray &request,
                                            const std::atomic_bool &cancelled)
{
    if (cancelled)
        return {};
    QProcess child;
    child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    child.start(QCoreApplication::applicationFilePath(), arguments);
    while (child.state() == QProcess::Starting && !cancelled)
        child.waitForStarted(pollMs);
    if (child.state() == QProcess::NotRunning)
        return {};
    if (!cancelled) {
        child.write(request);
        child.closeWriteChannel();
    }
    while (child.state() != QProcess::NotRunning && !cancelled)
        child.waitForFinished(pollMs);
    if (child.state() != QProcess::NotRunning) {
        child.terminate();
        if (!child.waitForFinished(terminateMs)) {
            child.kill();
            // Reap even on a kernel stall. Never release the core under a worker.
            child.waitForFinished(-1);
        }
    }
    if (cancelled || child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0)
        return {};
    return child.readAllStandardOutput();
}
