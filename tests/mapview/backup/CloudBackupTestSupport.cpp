#include <OsmAndCore/QtExtensions.h>

#include "mapview/backup/CloudBackupTestSupport.h"

#include <QtTest>
#include <zlib.h>

namespace CloudBackupTestSupport {
const QByteArray cloudInventory = R"({"allFiles":[
    {"type":"GPX","name":"Trips/River.gpx","filesize":400,"zipSize":123,"clienttimems":"1785339500000","updatetimems":1785339600000},
    {"type":"GPX","name":"Trips/River.gpx","filesize":-1,"zipSize":-1,"clienttimems":1.5,"updatetimems":1785339600010},
    {"type":"GPX","name":"Trips/River.gpx.info","filesize":"14","zipSize":"invalid","clienttimems":"invalid","updatetimems":"1785339600003"}
]})";

QByteArray uploadedData(const CloudServer::Request &request, const QByteArray &filename)
{
    const auto boundary = request.contentType.indexOf("boundary=");
    if (!request.contentType.startsWith("multipart/form-data;") || boundary < 0)
        return {};
    auto delim = request.contentType.mid(boundary + 9);
    if (delim.startsWith('"') && delim.endsWith('"'))
        delim = delim.mid(1, delim.size() - 2);
    const auto end = request.body.indexOf("\r\n\r\n");
    const auto headers = request.body.left(end);
    const auto trailer = "\r\n--" + delim + "--\r\n";
    if (end < 0 || !headers.startsWith("--" + delim + "\r\n")
        || !headers.contains("form-data; name=\"file\"; filename=\"" + filename + ".gz\"")
        || !headers.toLower().contains("content-type: application/octet-stream")
        || !request.body.endsWith(trailer))
        return {};

    auto gzip = request.body.mid(end + 4).chopped(trailer.size());
    QByteArray plain(64 * 1024, '\0');
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef *>(gzip.data());
    stream.avail_in = static_cast<uInt>(gzip.size());
    stream.next_out = reinterpret_cast<Bytef *>(plain.data());
    stream.avail_out = static_cast<uInt>(plain.size());
    if (inflateInit2(&stream, 15 + 16) != Z_OK)
        return {};
    const auto status = inflate(&stream, Z_FINISH);
    const auto size = stream.total_out;
    const bool complete = status == Z_STREAM_END && stream.avail_in == 0;
    inflateEnd(&stream);
    return complete ? plain.left(size) : QByteArray{};
}

void prepareCloudFavoriteAutoSync(CloudBackup &cloud, const QString &email)
{
    cloud.begin(email, true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("FAVOURITES", true);
    cloud.setAutoSync(true);
}
} // namespace CloudBackupTestSupport
