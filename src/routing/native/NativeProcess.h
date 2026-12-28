#pragma once

#include <QByteArray>
#include <QStringList>

#include <atomic>
#include <optional>

namespace NativeProcess {

// Each worker owns and reaps its child. The deadline is for cancellation,
// not the duration of a valid route calculation.
constexpr int pollMs = 20;
constexpr int terminateMs = 100;
constexpr int shutdownBudgetMs = 2000;

std::optional<QByteArray> run(const QStringList &arguments, const QByteArray &request,
                              const std::atomic_bool &cancelled, const QString &program = {},
                              std::atomic<float> *fraction = nullptr);

}
