#pragma once

#include <QByteArray>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

// Advisory inventory only. An empty inventory does not authorize creation:
// parent trust, legacy locations, data and explicit consent need separate checks.
enum class SetupInventory { Empty, Review, Unavailable };

inline SetupInventory inspectSetupInventory(const QByteArray &root)
{
    const int fd = ::open(root.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return SetupInventory::Unavailable;
    DIR *dir = ::fdopendir(fd);
    if (!dir) {
        ::close(fd);
        return SetupInventory::Unavailable;
    }
    SetupInventory result = SetupInventory::Empty;
    unsigned count = 0;
    for (;;) {
        errno = 0;
        const auto *entry = ::readdir(dir);
        if (!entry) {
            if (errno)
                result = SetupInventory::Unavailable;
            break;
        }
        const QByteArray name(entry->d_name);
        if (name == "." || name == "..")
            continue;
        if (++count > 4096) {
            result = SetupInventory::Unavailable;
            break;
        }
        if (name == "settings-v1.ini" || name == "setup-v1.record"
            || name == "osmlin.conf" || name.startsWith("settings-v1-generation-"))
            result = SetupInventory::Review;
    }
    ::closedir(dir);
    return result;
}
