#pragma once

#include "routing/progress/StopProgress.h"

// Preserve deliberately constructed planner states in integration tests.
class StopProgressTestAccess
{
public:
    static void setPassed(StopProgress &progress, qsizetype passed) { progress.m_passed = passed; }
    static qsizetype routeBase(const StopProgress &progress) { return progress.m_routeBase; }
};
