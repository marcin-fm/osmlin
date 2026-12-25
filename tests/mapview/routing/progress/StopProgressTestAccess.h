#pragma once

#include "routing/progress/RouteProgressSession.h"

// Preserve deliberately constructed planner states in integration tests.
class StopProgressTestAccess
{
public:
    static void setPassed(RouteProgressSession &progress, qsizetype passed) { progress.m_passed = passed; }
    static qsizetype routeBase(const RouteProgressSession &progress) { return progress.m_routeBase; }
};
