#pragma once

#include <QDir>
#include <QFile>

// Exercise a real failed write and restore the original file even on early test return.
class BlockedHistoryFile
{
public:
    explicit BlockedHistoryFile(const QString &path, const QString &suffix = QStringLiteral(".saved"))
        : m_path(path), m_saved(path + suffix) {}
    Q_DISABLE_COPY(BlockedHistoryFile)
    ~BlockedHistoryFile() { restore(); }

    bool block()
    {
        if (m_moved || !QFile::rename(m_path, m_saved))
            return false;
        m_moved = true;
        m_blocked = QDir().mkdir(m_path);
        return m_blocked;
    }

    bool restore()
    {
        if (m_blocked && !QDir().rmdir(m_path))
            return false;
        m_blocked = false;
        if (m_moved && !QFile::rename(m_saved, m_path))
            return false;
        m_moved = false;
        return true;
    }

private:
    const QString m_path;
    const QString m_saved;
    bool m_moved = false;
    bool m_blocked = false;
};
