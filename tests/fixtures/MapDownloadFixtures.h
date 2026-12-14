#pragma once

#include <QByteArray>
#include <QFile>
#include <QList>

#include <archive.h>
#include <archive_entry.h>
#include <memory>

namespace MapDownloadFixtures {

inline QByteArray archiveBytes(const QList<QPair<QByteArray, QByteArray>> &files, bool gzip = false)
{
    using Writer = std::unique_ptr<archive, decltype(&archive_write_free)>;
    using Entry = std::unique_ptr<archive_entry, decltype(&archive_entry_free)>;
    Writer writer(archive_write_new(), &archive_write_free);
    if (gzip) {
        archive_write_set_format_raw(writer.get());
        archive_write_add_filter_gzip(writer.get());
        archive_write_set_bytes_in_last_block(writer.get(), 1);
    } else {
        archive_write_set_format_zip(writer.get());
    }

    qsizetype capacity = 65536;
    for (const auto &[name, data] : files)
        capacity += 1024 + name.size() + data.size();
    QByteArray bytes(capacity, '\0');
    size_t written = 0;
    if (archive_write_open_memory(writer.get(), bytes.data(), bytes.size(), &written) != ARCHIVE_OK)
        return {};
    for (const auto &[name, data] : files) {
        Entry entry(archive_entry_new(), &archive_entry_free);
        archive_entry_set_pathname(entry.get(), name.constData());
        archive_entry_set_filetype(entry.get(), AE_IFREG);
        archive_entry_set_perm(entry.get(), 0644);
        archive_entry_set_size(entry.get(), data.size());
        if (archive_write_header(writer.get(), entry.get()) != ARCHIVE_OK
            || archive_write_data(writer.get(), data.constData(), data.size()) != data.size())
            return {};
    }
    if (archive_write_close(writer.get()) != ARCHIVE_OK)
        return {};
    bytes.resize(written);
    return bytes;
}

inline QByteArray archiveBytes(const QByteArray &name, const QByteArray &data, bool gzip)
{
    return archiveBytes({{name, data}}, gzip);
}

inline QByteArray specializedCatalog()
{
    return archiveBytes("index.xml",
        "<osmand_regions>"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "<road_region type=\"road_map\" name=\"Monaco_europe_2.road.obf.zip\"/>"
        "<road_region type=\"road_map\" name=\"Other_2.obf.zip\"/>"
        "<srtmcountry type=\"srtm_map\" name=\"Monaco_europe_2.srtm.obf.zip\"/>"
        "<srtmfeetcountry type=\"srtm_map\" name=\"Monaco_europe_2.srtmf.obf.zip\"/>"
        "<srtmcountry type=\"srtm_map\" name=\"../Other_2.srtm.obf.zip\"/>"
        "<srtmcountry type=\"srtm_map\" name=\"Hidden_2.srtm.obf.zip\" isHidden=\"true\"/>"
        "<wiki type=\"wikimap\" name=\"Monaco_europe_2.wiki.obf.zip\"/>"
        "<depth type=\"depthmap\" name=\"Great_Lakes_contours_2.depth.obf.zip\"/>"
        "<depth type=\"depth\" name=\"Obsolete_2.depth.obf.zip\"/>"
        "<depth type=\"depth\" name=\"Sea_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Invalid_2.wiki.obf.zip\"/>"
        "</osmand_regions>", true);
}

inline QByteArray nestedCatalog()
{
    return archiveBytes("index.xml",
        "<osmand_regions><group name=\"Europe\"><region type=\"map\" "
        "name=\"France_2.obf.zip\" description=\"France map\" timestamp=\"1704067200000\"/>"
        "<group><region type=\"road_map\" name=\"France_2.road.obf.zip\"/></group>"
        "</group><region type=\"map\" name=\"Germany_2.obf.zip\"/>"
        "<region type=\"deleted_map\" name=\"Historic_2.road.obf.zip\"/>"
        "<region type=\"deleted_map\" name=\"Invalid_2.wiki.obf.zip\"/></osmand_regions>", true);
}

inline QByteArray obfDateField(quint64 timestamp)
{
    // OBF.OsmAndStructure.dateCreated is protobuf varint field 18.
    QByteArray bytes = QByteArray::fromHex("9001");
    while (timestamp >= 128) {
        bytes.append(char((timestamp & 0x7f) | 0x80));
        timestamp >>= 7;
    }
    bytes.append(char(timestamp));
    return bytes;
}

inline QByteArray liveObf(const QByteArray &sectionName, quint64 timestamp)
{
    // OBF's map index is field 6, wire type 6, with a big-endian 32-bit length.
    // Its only required field is the section name (field 2).
    return QByteArray::fromHex("0802") + obfDateField(timestamp)
        + QByteArray::fromHex("36000000") + char(sectionName.size() + 2)
        + char(0x12) + char(sectionName.size()) + sectionName + QByteArray::fromHex("800202");
}

inline QByteArray liveIndexEntry(const QByteArray &region, const QByteArray &date, qsizetype compressed,
                                qsizetype expanded, qint64 timestamp)
{
    return "<update name=\"" + region + '_' + date + ".obf.gz\" updateDate=\"" + date
        + "\" containerSize=\"" + QByteArray::number(compressed)
        + "\" contentSize=\"" + QByteArray::number(expanded)
        + "\" timestamp=\"" + QByteArray::number(timestamp) + "\" size=\"1 MB\"/>";
}

inline bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return !data.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

}
