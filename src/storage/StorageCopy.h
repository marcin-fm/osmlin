#pragma once

#include <QString>
#include <functional>

// Copies a closed, quiescent data tree. The caller must not switch the active
// location until this operation succeeds and the new location is persisted.
class StorageCopy {
public:
    using Progress = std::function<bool(qint64 copied, qint64 total, const QString &file)>;
    struct Result {
        bool success = false;
        bool cancelled = false;
        QString error;
    };

    static Result copy(const QString &source, const QString &destination, Progress progress = {},
                       std::function<bool()> shouldContinue = {});
};
