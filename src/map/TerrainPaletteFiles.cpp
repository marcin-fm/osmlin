#include "TerrainPaletteFiles.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

#include <cmath>

namespace {
constexpr qint64 maximumSize = 1024 * 1024;

bool valid(const QString &text)
{
    static const QRegularExpression separator(QStringLiteral("[,\\s]+"));
    int rows = 0;
    for (const auto &line : text.split(u'\n')) {
        const auto trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(u'#'))
            continue;
        const auto fields = trimmed.split(separator, Qt::SkipEmptyParts);
        if (fields.size() < 4)
            return false;
        bool ok = false;
        if (fields.first().compare(QStringLiteral("nv"), Qt::CaseInsensitive) != 0) {
            auto first = fields.first();
            if (first.endsWith(u'%'))
                first.chop(1);
            const double value = first.toDouble(&ok);
            if (!ok || !std::isfinite(value))
                return false;
        }
        for (qsizetype i = 1; i < qMin(fields.size(), qsizetype(5)); ++i) {
            const int component = fields.at(i).toInt(&ok);
            if (!ok || component < 0 || component > 255)
                return false;
        }
        ++rows;
    }
    return rows >= 2;
}

QStringList validatedFiles(const QDir &directory, const QStringList &prefixes, const QString &key)
{
    QStringList result;
    for (const auto &prefix : prefixes) {
        const QFileInfo file(directory.filePath(prefix + key + QStringLiteral(".txt")));
        if (!file.isFile() || !file.isReadable() || file.size() == 0 || file.size() > maximumSize)
            return {};
        QFile input(file.absoluteFilePath());
        if (!input.open(QIODevice::ReadOnly) || !valid(QString::fromUtf8(input.readAll())))
            return {};
        result.append(file.absoluteFilePath());
    }
    return result;
}

QStringList eligibleKeys(const QDir &directory, const QStringList &prefixes, bool altitude)
{
    QStringList keys;
    if (prefixes.isEmpty())
        return keys;
    const auto names = directory.entryList(
        {prefixes.first() + QStringLiteral("*.txt")}, QDir::Files | QDir::Readable, QDir::Name);
    for (const auto &file : names) {
        const auto key = file.mid(prefixes.first().size(), file.size() - prefixes.first().size() - 4);
        if (key.isEmpty() || key == QStringLiteral("default")
            || (altitude && key == QStringLiteral("altitude_default")))
            continue;
        keys.append(key);
    }
    return keys;
}
}

QStringList TerrainPaletteFiles::files(const QDir &directory, const QStringList &prefixes,
                                      const QString &key, bool altitude)
{
    if (key.isEmpty() || !eligibleKeys(directory, prefixes, altitude).contains(key))
        return {};
    return validatedFiles(directory, prefixes, key);
}

QVariantList TerrainPaletteFiles::catalog(const QDir &directory, const QStringList &prefixes, bool altitude)
{
    QVariantList palettes;
    for (const auto &key : eligibleKeys(directory, prefixes, altitude)) {
        if (validatedFiles(directory, prefixes, key).isEmpty())
            continue;
        auto name = key;
        name.replace(u'_', u' ');
        name[0] = name[0].toUpper();
        palettes.append(QVariantMap{{QStringLiteral("key"), key}, {QStringLiteral("name"), name}});
    }
    return palettes;
}

QString TerrainPaletteFiles::read(const QStringList &files, bool secondary)
{
    const int index = secondary ? 1 : 0;
    if (files.size() <= index)
        return {};
    QFile file(files.at(index));
    if (!file.open(QIODevice::ReadOnly) || file.size() > maximumSize)
        return {};
    return QString::fromUtf8(file.readAll());
}

bool TerrainPaletteFiles::write(const QStringList &files, bool secondary, const QString &text)
{
    const int index = secondary ? 1 : 0;
    const auto bytes = text.toUtf8();
    if (files.size() <= index || bytes.size() > maximumSize)
        return false;
    // GDAL color relief accepts comma- or whitespace-separated numeric rows.
    // Keep comments and additional Android metadata columns intact.
    if (!valid(text))
        return false;
    QSaveFile file(files.at(index));
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}
