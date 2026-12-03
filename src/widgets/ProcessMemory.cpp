#include "ProcessMemory.h"

#include <QFile>

void ProcessMemory::refresh()
{
    QVariantMap reading;
    QFile status(QStringLiteral("/proc/self/status"));
    if (status.open(QIODevice::ReadOnly)) {
        for (auto line = status.readLine(); !line.isEmpty(); line = status.readLine()) {
            const auto separator = line.indexOf(':');
            if (separator < 0)
                continue;
            const auto key = line.first(separator);
            if (key != "VmRSS" && key != "VmSize" && key != "VmHWM")
                continue;
            const auto value = line.sliced(separator + 1).simplified();
            if (!value.endsWith(" kB"))
                continue;
            bool valid = false;
            const auto kibibytes = value.chopped(3).toULongLong(&valid);
            if (valid)
                reading.insert(QString::fromLatin1(key), kibibytes / 1024.0);
        }
    }
    if (m_reading == reading)
        return;
    m_reading = std::move(reading);
    emit readingChanged();
}
