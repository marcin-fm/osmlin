#pragma once

#include <QRegularExpression>
#include <QString>

namespace TrackPathName {

inline bool validPathName(const QString &name)
{
    static const QRegularExpression illegal(QStringLiteral(R"([/\\:*?"<>|\p{Cc}])"));
    return !name.isEmpty() && !name.startsWith(u'.') && !name.endsWith(u' ') && !illegal.match(name).hasMatch();
}

}
