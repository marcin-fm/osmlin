#pragma once

#include <QByteArray>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

// Advisory inventory only. An empty inventory does not authorize creation:
// parent trust, legacy locations, data and explicit consent need separate checks.
enum class SetupInventory { Empty, Review, Unavailable };

template<typename ReadEntry>
inline SetupInventory inspectSetupInventoryWith(const QByteArray &root, ReadEntry readEntry)
{
    if (root.isEmpty() || !root.startsWith('/') || root.contains('\0')
        || (root.size() > 1 && root.endsWith('/')))
        return SetupInventory::Unavailable;
    for (const auto &part : root.split('/')) {
        if (part == "." || part == "..")
            return SetupInventory::Unavailable;
    }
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
        const auto *entry = readEntry(dir);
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
        // Unknown, case-equivalent and scratch names are not evidence of a fresh setup.
        result = SetupInventory::Review;
    }
    ::closedir(dir);
    return result;
}

inline SetupInventory inspectSetupInventory(const QByteArray &root)
{
    return inspectSetupInventoryWith(root, [](DIR *dir) { return ::readdir(dir); });
}
