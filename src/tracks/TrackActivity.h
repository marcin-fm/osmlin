#pragma once

#include <QString>
#include <QVariantList>

namespace TrackActivity {

QVariantList options();
QString label(const QString &id);
QString read(const QString &path);
bool write(const QString &path, const QString &id);

}
