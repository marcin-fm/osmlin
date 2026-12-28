#pragma once

#include "fixtures/MapDownloadFixtures.h"
#include "mapview/TestSupport.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace OfflineMapFixtures {
struct DownloadArchive
{
    QString archive;
    QString catalog;
    qint64 size = 0;

    void prepare(const QTemporaryDir &directory, bool validArchive)
    {
        using namespace MapDownloadFixtures;
        QFile source(MapViewTestSupport::testMap().toLocalFile());
        QVERIFY(source.open(QIODevice::ReadOnly));
        const auto zip = archiveBytes("New_region_2.obf", source.readAll(), false);
        archive = directory.filePath(QStringLiteral("New_region_2.obf.zip"));
        catalog = directory.filePath(QStringLiteral("index.gz"));
        QVERIFY(writeFile(archive, validArchive ? zip : QByteArray(zip.size(), 'x')));
        QVERIFY(writeFile(catalog, archiveBytes("index.xml",
            "<osmand_regions><group><region type=\"map\" name=\"New_region_2.obf.zip\" containerSize=\""
            + QByteArray::number(zip.size()) + "\"/></group></osmand_regions>", true)));
        size = zip.size();
    }
};
} // namespace OfflineMapFixtures
