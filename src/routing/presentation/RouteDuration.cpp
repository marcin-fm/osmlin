#include "RouteDuration.h"

#include <QCoreApplication>
#include <QLocale>

namespace RoutePresentation
{
QString formatDuration(double seconds)
{
    const QLocale locale;
    const int minutes = qMax(1, qRound(seconds / 60));
    return minutes < 60 ? QCoreApplication::translate("RoutePlanner", "%n min", nullptr, minutes)
        : QCoreApplication::translate("RoutePlanner", "%1 h %2 min")
              .arg(locale.toString(minutes / 60), locale.toString(minutes % 60));
}
}
