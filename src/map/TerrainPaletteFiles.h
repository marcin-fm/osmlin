#pragma once

#include <QDir>
#include <QStringList>
#include <QVariantList>

namespace TerrainPaletteFiles {
QStringList files(const QDir &directory, const QStringList &prefixes, const QString &key, bool altitude);
QVariantList catalog(const QDir &directory, const QStringList &prefixes, bool altitude);
QString read(const QStringList &files, bool secondary);
bool write(const QStringList &files, bool secondary, const QString &text);
}
