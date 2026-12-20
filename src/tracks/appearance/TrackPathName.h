#pragma once

#include <QRegularExpression>
#include <QString>

namespace TrackPathName {

inline QString parentFolder(const QString &path)
{
    const auto separator = path.lastIndexOf(u'/');
    return separator < 0 ? QString() : path.left(separator);
}

inline QString childPath(const QString &folder, const QString &name)
{
    return folder.isEmpty() ? name : folder + u'/' + name;
}

inline bool validPathName(const QString &name)
{
    static const QRegularExpression illegal(QStringLiteral(R"([/\\:*?"<>|\p{Cc}])"));
    return !name.isEmpty() && !name.startsWith(u'.') && !name.endsWith(u' ') && !illegal.match(name).hasMatch();
}

inline QString trackStem(const QString &name)
{
    auto stem = name.trimmed();
    if (stem.endsWith(QStringLiteral(".gpx"), Qt::CaseInsensitive))
        stem.chop(4);
    return validPathName(stem) ? stem : QString();
}

}
